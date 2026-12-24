#include "scripts.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>

QString Scripts::key(const QString &input)
{
    static const QRegularExpression valid(R"(\A@[A-Za-z0-9][A-Za-z0-9_.-]{0,63}\z)");
    return valid.match(input).hasMatch() ? input.toLower() : QString();
}

QString Scripts::path(const QString &value)
{
    if (value.contains(QChar::Null) || value.contains('\n') || value.contains('\r'))
        return {};
    if (value.startsWith("~/"))
        return QDir::homePath() + value.mid(1);
    return value.startsWith('/') ? value : QString();
}

QString Scripts::validateFile(const QString &value)
{
    const auto file = path(value);
    if (file.isEmpty())
        return "Use a script path starting with / or ~/";
    const QFileInfo info(file);
    if (!info.isFile() || !info.isReadable())
        return "Choose a readable Bash script file";
    return {};
}

QString Scripts::run(const QString &value, QObject *parent, std::function<void(QString)> failed)
{
    const auto file = path(value);
    if (const auto error = validateFile(file); !error.isEmpty())
        return error;
    if (!parent)
        return "Script launcher unavailable";
    constexpr int maxRunning = 16;
    if (parent->findChildren<QProcess *>("rayScript", Qt::FindDirectChildrenOnly).size() >= maxRunning)
        return "Too many scripts running. Try again later.";

    auto *task = new QProcess(parent);
    task->setObjectName("rayScript");
    task->setWorkingDirectory(QFileInfo(file).absolutePath());
    auto env = QProcessEnvironment::systemEnvironment();
    env.remove("BASH_ENV");
    env.remove("ENV");
    task->setProcessEnvironment(env);
    task->setStandardInputFile(QProcess::nullDevice());
    task->setStandardOutputFile(QProcess::nullDevice());
    task->setStandardErrorFile(QProcess::nullDevice());
    QObject::connect(task, &QProcess::errorOccurred, parent, [task, failed](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            task->deleteLater();
            if (failed)
                failed("Could not start Bash");
        }
    });
    QObject::connect(task, &QProcess::finished, parent, [task, failed](int code, QProcess::ExitStatus status) {
        task->deleteLater();
        if (!failed)
            return;
        if (status == QProcess::CrashExit)
            failed("Script stopped unexpectedly");
        else if (code != 0)
            failed(QString("Script exited with code %1").arg(code));
    });
    // Only a configured filename reaches Bash, as a single argument.
    task->start("/usr/bin/bash", {"--noprofile", "--norc", "--", file});
    return {};
}
