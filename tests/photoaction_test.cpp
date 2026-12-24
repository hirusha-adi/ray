#include "photoaction.h"

#include <QBuffer>
#include <QDir>
#include <QImage>
#include <QImageWriter>
#include <QTemporaryDir>
#include <QtTest>
#include <array>
#include <future>

class PhotoActionTest : public QObject
{
    Q_OBJECT

    static QImage fixture()
    {
        QImage image(40, 32, QImage::Format_ARGB32);
        image.fill(Qt::white);
        for (int y = 6; y < 26; ++y) {
            for (int x = 8; x < 32; ++x)
                image.setPixel(x, y, qRgb(0, 0, 0));
            image.setPixel(7, y, qRgb(128, 128, 128));
        }
        image.setPixel(15, 12, qRgb(255, 255, 255));
        image.setPixel(22, 15, qRgba(20, 80, 120, 100));
        return image;
    }

private slots:
    void cutout()
    {
        QTemporaryDir dir;
        const QString source = dir.filePath("test.v1.png");
        const auto original = fixture();
        QVERIFY(original.save(source));
        QString error = "stale";
        const auto path = removeBackground(source, &error);
        QVERIFY2(!path.isEmpty(), qPrintable(error));
        QVERIFY(error.isEmpty());
        QCOMPARE(path, dir.filePath("test.v1 - no background.png"));
        const QImage output(path);
        QCOMPARE(output.size(), original.size());
        QCOMPARE(qAlpha(output.pixel(0, 0)), 0);
        QCOMPARE(output.pixel(8, 14), qRgb(0, 0, 0));
        QCOMPARE(output.pixel(7, 14), qRgba(0, 0, 0, 127));
        QCOMPARE(output.pixel(15, 12), qRgb(255, 255, 255));
        QCOMPARE(output.pixel(22, 15), original.pixel(22, 15));
        QCOMPARE(QImage(source), original);
    }

    void neverOverwrite()
    {
        QTemporaryDir dir;
        const QString source = dir.filePath("picture.png");
        QVERIFY(fixture().save(source));
        QFile existing(dir.filePath("picture - no background.png"));
        QVERIFY(existing.open(QIODevice::WriteOnly));
        QCOMPARE(existing.write("untouched"), 9);
        existing.close();
        QString error;
        const auto path = removeBackground(source, &error);
        QVERIFY2(!path.isEmpty(), qPrintable(error));
        QCOMPARE(path, dir.filePath("picture - no background (2).png"));
        QVERIFY(existing.open(QIODevice::ReadOnly));
        QCOMPARE(existing.readAll(), "untouched");
    }

    void simultaneousExports()
    {
        QTemporaryDir dir;
        const QString source = dir.filePath("image.png");
        QVERIFY(fixture().save(source));
        std::array<std::future<QString>, 8> exports;
        for (auto &job : exports)
            job = std::async(std::launch::async, removeBackground, source, nullptr);
        QSet<QString> paths;
        for (auto &job : exports) {
            const auto path = job.get();
            QVERIFY(!path.isEmpty());
            QVERIFY(!QImage(path).isNull());
            paths.insert(path);
        }
        QCOMPARE(paths.size(), exports.size());
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden).size(), exports.size() + 1);
    }

    void otherFormats()
    {
        QTemporaryDir dir;
        for (const QByteArray &codec : {QByteArray("bmp"), QByteArray("webp")}) {
            if (!QImageWriter::supportedImageFormats().contains(codec))
                continue;
            const QString path = dir.filePath("image." + codec);
            QVERIFY(fixture().save(path, codec.constData(), 100));
            QString error;
            const auto output = removeBackground(path, &error);
            QVERIFY2(!output.isEmpty(), qPrintable(error));
            QCOMPARE(qAlpha(QImage(output).pixel(0, 0)), 0);
        }
    }

    void rotatedJpeg()
    {
        QTemporaryDir dir;
        QByteArray jpeg;
        QBuffer encoder(&jpeg);
        QVERIFY(encoder.open(QIODevice::WriteOnly));
        QVERIFY(fixture().save(&encoder, "jpeg", 100));
        // Synthetic EXIF orientation 6, rotate 90 degrees clockwise on display.
        jpeg.insert(2, QByteArray::fromHex("ffe1002245786966000049492a0008000000010012010300010000000600000000000000"));
        QFile file(dir.filePath("portrait.jpg"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(jpeg), jpeg.size());
        file.close();
        QString error;
        QImage rotated(removeBackground(file.fileName(), &error));
        QVERIFY2(!rotated.isNull(), qPrintable(error));
        QCOMPARE(rotated.size(), fixture().size().transposed());
        QCOMPARE(qAlpha(rotated.pixel(0, 0)), 0);
        QCOMPARE(qAlpha(rotated.pixel(16, 18)), 255);
    }

    void refuseInvalidOrAmbiguousInputs()
    {
        QTemporaryDir dir;
        const QString source = dir.filePath("input.png");
        QString error;
        QVERIFY(removeBackground(source, &error).isEmpty());
        QVERIFY(!error.isEmpty());
        QImage blank(16, 12, QImage::Format_ARGB32);
        blank.fill(Qt::yellow);
        QVERIFY(blank.save(source));
        QVERIFY(removeBackground(source, &error).isEmpty());
        QVERIFY(!error.isEmpty());
        for (int y = 0; y < blank.height(); ++y)
            for (int x = 0; x < blank.width() / 2; ++x)
                blank.setPixel(x, y, qRgb(0, 0, 255));
        QVERIFY(blank.save(source));
        QVERIFY(removeBackground(source, &error).isEmpty());
        QImage narrow(16385, 3, QImage::Format_RGB32);
        narrow.fill(Qt::red);
        QVERIFY(narrow.save(source));
        QVERIFY(removeBackground(source, &error).isEmpty());
        QFile file(source);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("not an image");
        file.close();
        QVERIFY(removeBackground(source, nullptr).isEmpty());
        QVERIFY(file.resize(65 * 1024 * 1024));
        QVERIFY(removeBackground(source, &error).isEmpty());
        QVERIFY(error.contains("64 MiB"));
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden), QStringList{"input.png"});
    }
};

QTEST_GUILESS_MAIN(PhotoActionTest)
#include "photoaction_test.moc"
