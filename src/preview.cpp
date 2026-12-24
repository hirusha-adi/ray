#include "preview.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QLabel>
#include <QMimeDatabase>
#include <QPdfDocument>
#include <QPlainTextEdit>
#include <QProcess>
#include <QTimer>
#include <QVBoxLayout>
#include <sys/resource.h>

int renderPreview(const QString &path)
{
    const struct rlimit limit{3, 4};
    setrlimit(RLIMIT_CPU, &limit);
    const QFileInfo info(path);
    if (!info.isFile() || !info.isReadable())
        return 1;
    QFile output;
    if (!output.open(stdout, QIODevice::WriteOnly))
        return 1;
    const QString mime = QMimeDatabase().mimeTypeForFile(info, QMimeDatabase::MatchExtension).name();
    const QSize bounds(1280, 720);
    QImage image;
    if (mime == "application/pdf" && info.size() < 200 * 1024 * 1024) {
        QPdfDocument doc;
        if (doc.load(path) != QPdfDocument::Error::None || doc.pageCount() < 1)
            return 1;
        const QSize size = doc.pagePointSize(0).scaled(bounds, Qt::KeepAspectRatio).toSize();
        if (size.isEmpty() || size.width() > 1280 || size.height() > 720)
            return 1;
        image = doc.render(0, size);
    } else if (mime.startsWith("image/") && info.size() < 100 * 1024 * 1024) {
        QImageReader::setAllocationLimit(128);
        QImageReader reader(path);
        reader.setAutoTransform(true);
        const auto size = reader.size();
        if (size.isEmpty())
            return 1;
        if (size.width() > bounds.width() || size.height() > bounds.height())
            reader.setScaledSize(size.scaled(bounds, Qt::KeepAspectRatio));
        image = reader.read();
    } else {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return 1;
        auto bytes = file.read(32 * 1024);
        if (bytes.contains('\0') || bytes.isEmpty() || !bytes.isValidUtf8())
            return 1;
        output.write("text\n");
        output.write(bytes);
        return 0;
    }
    if (image.isNull())
        return 1;
    return image.save(&output, "PNG") ? 0 : 1;
}

Preview::Preview(QWidget *parent) : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 6, 12, 8);
    name = new QLabel;
    name->setTextFormat(Qt::PlainText);
    name->setStyleSheet("font-size:16px;font-weight:600;color:#f5f7ff");
    details = new QLabel;
    details->setTextFormat(Qt::PlainText);
    details->setStyleSheet("font-size:13px;color:#bdc6d8");
    picture = new QLabel;
    picture->setAlignment(Qt::AlignCenter);
    picture->setTextFormat(Qt::PlainText);
    picture->setStyleSheet("color:#bec6d9;font-size:14px");
    body = new QPlainTextEdit;
    body->setReadOnly(true);
    body->setFocusPolicy(Qt::NoFocus);
    body->setStyleSheet(
        "QPlainTextEdit "
        "{background:rgba(8,11,20,95);border:0;border-radius:10px;color:#eef1fa;padding:8px;font-size:14px}");
    layout->addWidget(name);
    layout->addWidget(details);
    layout->addWidget(body, 1);
    layout->addWidget(picture, 1);
}

Preview::~Preview()
{
    // QWidget destroys the labels before its later-created process children.
    // QProcess can emit finished synchronously while being destroyed.
    for (auto *task : findChildren<QProcess *>(Qt::FindDirectChildrenOnly)) {
        task->disconnect(this);
        if (task->state() != QProcess::NotRunning) {
            task->kill();
            task->waitForFinished(1000);
        }
    }
}

void Preview::reset()
{
    if (decoder) {
        decoder->disconnect(this);
        // kill() is asynchronous. Reap the helper before deleting its
        // QProcess so rapid preview changes never wait on the GUI thread.
        if (decoder->state() == QProcess::NotRunning)
            decoder->deleteLater();
        else {
            connect(decoder, &QProcess::stateChanged, decoder, [task = decoder](QProcess::ProcessState state) {
                if (state == QProcess::NotRunning)
                    task->deleteLater();
            });
            decoder->kill();
        }
        decoder = nullptr;
    }
    body->clear();
    picture->clear();
    name->clear();
    details->clear();
}

void Preview::display(const Result &item)
{
    reset();
    name->setText(name->fontMetrics().elidedText(item.title, Qt::ElideRight, width() - 26));
    details->setText(details->fontMetrics().elidedText(item.category == "Files" ? item.payload : item.subtitle,
                                                       Qt::ElideMiddle, width() - 26));
    body->hide();
    picture->show();
    auto showText = [this](const QString &text) {
        picture->hide();
        body->show();
        body->setPlainText(text);
    };
    if (item.category != "Files") {
        showText(item.category == "Applications" || item.category == "Actions" ? item.subtitle
                                                                               : item.payload.left(32768));
        return;
    }
    const QFileInfo info(item.payload);
    if (!info.isFile()) {
        picture->setPixmap(QIcon::fromTheme("folder").pixmap(96));
        return;
    }
    picture->setText("Loading preview…");
    const QString mime = QMimeDatabase().mimeTypeForFile(info, QMimeDatabase::MatchExtension).name();
    const bool video = mime.startsWith("video/");
    decoder = new QProcess(this);
    auto *p = decoder;
    p->setStandardErrorFile(QProcess::nullDevice());
    connect(p, &QProcess::finished, this, [=, this](int code, QProcess::ExitStatus status) {
        decoder = nullptr;
        p->deleteLater();
        const auto bytes = p->readAllStandardOutput();
        if (status == QProcess::NormalExit && code == 0 && !bytes.isEmpty()) {
            if (bytes.startsWith("text\n"))
                return showText(QString::fromUtf8(bytes.mid(5)));
            QPixmap pix;
            if (pix.loadFromData(bytes, "PNG")) {
                pix = pix.scaled(picture->size() * devicePixelRatioF(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
                pix.setDevicePixelRatio(devicePixelRatioF());
                picture->setPixmap(pix);
                return;
            }
        }
        picture->setText(mime + "   ·   " + QLocale().formattedDataSize(info.size()) + "   ·   " +
                         info.lastModified().toString("d MMM yyyy"));
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError err) {
        if (err == QProcess::FailedToStart) {
            decoder = nullptr;
            p->deleteLater();
            picture->setText("Preview unavailable");
        }
    });
    QTimer::singleShot(3500, p, [p] {
        if (p->state() != QProcess::NotRunning)
            p->kill();
    });
    if (video) {
        p->start("ffmpeg",
                 {"-nostdin", "-v", "error", "-protocol_whitelist", "file,pipe", "-threads", "2", "-i",
                  info.absoluteFilePath(), "-an", "-frames:v", "1", "-vf",
                  "scale=1024:576:force_original_aspect_ratio=decrease", "-f", "image2pipe", "-c:v", "png", "pipe:1"});
    } else {
        p->start(QCoreApplication::applicationDirPath() + "/ray", {"--render-preview", info.absoluteFilePath()});
    }
}
