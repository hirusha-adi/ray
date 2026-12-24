#include "fileclient.h"
#include "filesearch.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QSocketNotifier>
#include <unistd.h>
#include <utility>

namespace
{
// Newline-delimited JSON escapes embedded newlines and keeps typed text out
// of process arguments. Each reply is a complete, generation-tagged snapshot.
QByteArray encode(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n';
}
} // namespace

FileClient::FileClient(QObject *parent) : QObject(parent)
{
    timeout.setSingleShot(true);
    idle.setSingleShot(true);
    connect(&idle, &QTimer::timeout, this, &FileClient::stop);
    connect(&timeout, &QTimer::timeout, this, [this] {
        stop();
        Q_EMIT error("File search timed out. Try a more specific query.");
    });
}

FileClient::~FileClient()
{
    stop();
}

void FileClient::stop()
{
    // A dead or failed child cannot consume a cancellation message.
    active = false;
    current = 0;
    timeout.stop();
    idle.stop();
    auto *child = std::exchange(process, nullptr);
    if (!child)
        return;
    child->disconnect(this);
    if (child->state() == QProcess::NotRunning) {
        child->deleteLater();
        return;
    }
    connect(child, &QProcess::finished, child, &QObject::deleteLater);
    // An in-flight start can fail without emitting finished().
    connect(child, &QProcess::errorOccurred, child, [child](auto code) {
        if (code == QProcess::FailedToStart)
            child->deleteLater();
    });
    child->kill();
}

void FileClient::setExclusions(const QStringList &paths)
{
    if (paths == exclusions)
        return;
    stop();
    exclusions = paths;
}

void FileClient::cancel()
{
    if (process && active)
        process->write("{}\n");
    if (process && !idle.isActive())
        idle.start(20000);
    active = false;
    timeout.stop();
    current = 0;
}

void FileClient::search(const QString &text, quint64 generation, const QString &app)
{
    current = generation;
    active = true;
    idle.stop();
    timeout.start(3000);
    if (!process) {
        process = new QProcess(this);
        auto *child = process;
        // Avoid accumulating unconsumed diagnostics in a long-lived worker.
        child->setProcessChannelMode(QProcess::ForwardedErrorChannel);
        connect(child, &QProcess::readyReadStandardOutput, this, [this, child] {
            while (child == process && child->canReadLine()) {
                const auto object = QJsonDocument::fromJson(child->readLine()).object();
                if (!active || object.value("id").toString() != QString::number(current))
                    continue;
                if (object.contains("done")) {
                    active = false;
                    timeout.stop();
                    idle.start(20000);
                    continue;
                }
                QList<Result> rows;
                for (const auto &row : object.value("rows").toArray()) {
                    auto a = row.toArray();
                    if (a.size() != 5)
                        continue;
                    const auto path = a.at(0).toString();
                    rows << Result{"file:" + path, a.at(1).toString(), a.at(2).toString(), a.at(3).toString(), "Files",
                                   path,           a.at(4).toDouble()};
                }
                Q_EMIT ready(current, rows);
            }
        });
        auto failure = [this, child] {
            if (child != process)
                return;
            const bool report = active;
            stop();
            if (report)
                Q_EMIT error("File search stopped. Type to retry.");
        };
        connect(child, &QProcess::finished, this, failure);
        connect(child, &QProcess::errorOccurred, this, [failure](auto code) {
            if (code == QProcess::FailedToStart)
                failure();
        });
        // Failure to allocate a pipe can emit FailedToStart inside start().
        // Its error handler can discard the client or immediately retry.
        const QPointer<FileClient> guard(this);
        child->start(QCoreApplication::applicationDirPath() + "/ray", {"--file-worker"});
        if (!guard || child != process)
            return;
    }
    process->write(encode({{"id", QString::number(current)},
                           {"text", text},
                           {"app", app},
                           {"exclude", QJsonArray::fromStringList(exclusions)}}));
}

int fileWorker()
{
    FileSearch files;
    QFile out;
    if (!out.open(stdout, QIODevice::WriteOnly))
        return 1;
    QObject::connect(&files, &FileSearch::ready, &out, [&](quint64 generation, const QList<Result> &rows) {
        QJsonArray values;
        for (const auto &row : rows)
            values.append(QJsonArray{row.payload, row.title, row.subtitle, row.icon, row.score});
        out.write(encode({{"id", QString::number(generation)}, {"rows", values}}));
        out.flush();
    });
    QObject::connect(&files, &FileSearch::finished, &out, [&](quint64 generation) {
        out.write(encode({{"id", QString::number(generation)}, {"done", true}}));
        out.flush();
    });
    QSocketNotifier notifier(STDIN_FILENO, QSocketNotifier::Read);
    QByteArray buffer;
    QObject::connect(&notifier, &QSocketNotifier::activated, &files, [&] {
        char bytes[16384];
        const auto len = ::read(STDIN_FILENO, bytes, sizeof(bytes));
        if (len <= 0) {
            QCoreApplication::quit();
            return;
        }
        buffer.append(bytes, len);
        if (buffer.size() > 1024 * 1024) {
            QCoreApplication::exit(1);
            return;
        }
        while (true) {
            const auto end = buffer.indexOf('\n');
            if (end < 0)
                break;
            const auto object = QJsonDocument::fromJson(buffer.left(end)).object();
            buffer.remove(0, end + 1);
            if (!object.contains("id")) {
                files.cancel();
                continue;
            }
            files.setExclusions(object.value("exclude").toVariant().toStringList());
            files.search(object.value("text").toString(), object.value("id").toString().toULongLong(),
                         object.value("app").toString());
        }
    });
    return QCoreApplication::exec();
}
