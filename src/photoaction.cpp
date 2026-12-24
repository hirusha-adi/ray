#include "photoaction.h"

#include <QBitArray>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QTemporaryFile>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>
#include <vector>

namespace
{
constexpr int tolerance = 15;
constexpr int maxPixels = 16'000'000;

bool supportedSize(QSize size)
{
    return size.width() >= 3 && size.height() >= 3 && size.width() <= 16384 && size.height() <= 16384 &&
           qint64(size.width()) * size.height() <= maxPixels;
}

bool similar(QRgb pixel, QRgb backdrop)
{
    return std::abs(qRed(pixel) - qRed(backdrop)) <= tolerance &&
           std::abs(qGreen(pixel) - qGreen(backdrop)) <= tolerance &&
           std::abs(qBlue(pixel) - qBlue(backdrop)) <= tolerance;
}

// Per-channel medians tolerate a subject touching part of the frame.
// Reject mixed borders unless at least two thirds of opaque samples agree.
QRgb background(const QRgb *pixels, int width, int height)
{
    using Histogram = std::array<int, 256>;
    Histogram red{}, green{}, blue{};
    int count = 0;
    const auto visitBorder = [&](auto visit) {
        for (int x = 0; x < width; ++x) {
            visit(pixels[x]);
            visit(pixels[(height - 1) * width + x]);
        }
        for (int y = 1; y + 1 < height; ++y) {
            visit(pixels[y * width]);
            visit(pixels[y * width + width - 1]);
        }
    };
    visitBorder([&](QRgb pixel) {
        if (qAlpha(pixel) >= 240) {
            ++red[qRed(pixel)];
            ++green[qGreen(pixel)];
            ++blue[qBlue(pixel)];
            ++count;
        }
    });
    if (count < (width + height - 2) / 2)
        return 0;
    const auto median = [count](const Histogram &bins) {
        int remaining = count / 2;
        for (int i = 0; i < 256; ++i)
            if ((remaining -= bins[i]) < 0)
                return i;
        return 255;
    };
    const auto color = qRgb(median(red), median(green), median(blue));
    int matching = 0;
    visitBorder([&](QRgb pixel) { matching += qAlpha(pixel) >= 240 && similar(pixel, color); });
    return matching * 3 >= count * 2 ? color : 0;
}

// An antialiased edge is a mix of the backdrop and its interior neighbour.
// Solve for the coverage only if all channels fit the same mixture. Preserving
// a mismatched colour is safer than making an unrelated detail translucent.
QRgb unmixed(QRgb edge, QRgb inside, QRgb backdrop)
{
    const int r = qRed(inside) - qRed(backdrop);
    const int g = qGreen(inside) - qGreen(backdrop);
    const int b = qBlue(inside) - qBlue(backdrop);
    const int length = r * r + g * g + b * b;
    if (length < 32 * 32)
        return edge;
    const int dr = qRed(edge) - qRed(backdrop);
    const int dg = qGreen(edge) - qGreen(backdrop);
    const int db = qBlue(edge) - qBlue(backdrop);
    const double coverage = double(dr * r + dg * g + db * b) / length;
    if (coverage < 0.04 || coverage > 0.98 || std::abs(dr - coverage * r) > 8 || std::abs(dg - coverage * g) > 8 ||
        std::abs(db - coverage * b) > 8)
        return edge;
    return qRgba(qRed(inside), qGreen(inside), qBlue(inside), qRound(qAlpha(edge) * coverage));
}

QString cutout(QImage &image)
{
    const int width = image.width(), height = image.height(), count = width * height;
    auto *pixels = reinterpret_cast<QRgb *>(image.bits());
    const QRgb backdrop = background(pixels, width, height);
    if (!backdrop)
        return "Use an image with a solid background around the edges.";

    // Visit each pixel at most once. The mask also identifies the first row
    // of retained edge pixels. Unvisited pixels, including enclosed islands
    // of the background colour, stay untouched.
    QBitArray visited(count);
    std::vector<int> queue;
    queue.reserve(count);
    const auto visit = [&](int i) {
        if (visited.testBit(i))
            return;
        visited.setBit(i);
        if (!qAlpha(pixels[i]) || similar(pixels[i], backdrop)) {
            pixels[i] = 0;
            queue.push_back(i);
        }
    };
    for (int x = 0; x < width; ++x) {
        visit(x);
        visit(count - width + x);
    }
    for (int y = 1; y + 1 < height; ++y) {
        visit(y * width);
        visit(y * width + width - 1);
    }
    for (size_t next = 0; next < queue.size(); ++next) {
        const int i = queue[next];
        if (i % width > 0)
            visit(i - 1);
        if (i % width + 1 < width)
            visit(i + 1);
        if (i >= width)
            visit(i - width);
        if (i < count - width)
            visit(i + width);
    }
    if (queue.size() == size_t(count))
        return "No distinct foreground was found.";

    for (int y = 1; y + 1 < height; ++y) {
        for (int x = 1; x + 1 < width; ++x) {
            const int i = y * width + x;
            if (!visited.testBit(i) || !qAlpha(pixels[i]))
                continue;
            for (int step : {-1, 1, -width, width}) {
                if (qAlpha(pixels[i - step]) || visited.testBit(i + step) || qAlpha(pixels[i + step]) < 240)
                    continue;
                auto edge = unmixed(pixels[i], pixels[i + step], backdrop);
                if (edge != pixels[i]) {
                    pixels[i] = edge;
                    break;
                }
            }
        }
    }
    return {};
}
} // namespace

QString removeBackground(const QString &source, QString *error)
{
    if (error)
        error->clear();
    const auto fail = [error](const QString &message) {
        if (error)
            *error = message;
        return QString{};
    };

    const QFileInfo input(source);
    QFile file(source);
    if (!input.isFile() || input.isSymLink() || !file.open(QIODevice::ReadOnly))
        return fail("Choose a readable local image file.");
    if (file.size() > 64 * 1024 * 1024)
        return fail("Choose an image no larger than 64 MiB.");
    const auto format = QImageReader::imageFormat(&file);
    if (format != "png" && format != "jpeg" && format != "bmp" && format != "webp")
        return fail("Choose a PNG, JPEG, BMP or WebP image.");

    QImageReader reader(&file, format);
    reader.setAutoDetectImageFormat(false);
    reader.setAutoTransform(true);
    if (!supportedSize(reader.size()))
        return fail("Use a valid image up to 16 megapixels with sides of 3 to 16,384 pixels.");
    if (reader.supportsAnimation() && reader.imageCount() != 1)
        return fail("Choose a still image.");
    auto image = reader.read().convertToFormat(QImage::Format_ARGB32);
    if (image.isNull() || !supportedSize(image.size()) || image.bytesPerLine() != image.width() * 4)
        return fail("Could not decode the image.");
    if (const auto problem = cutout(image); !problem.isEmpty())
        return fail(problem);

    // Encode fully before publishing the result beside the original.
    QTemporaryFile output(input.absoluteDir().filePath(".ray-XXXXXX.png"));
    if (!output.open())
        return fail("Cannot write in this folder.");
    QImageWriter writer(&output, "png");
    if (!writer.write(image) || !output.flush())
        return fail("Could not save the PNG.");
    // Materialise Linux's anonymous temporary file so a name collision leaves
    // a source path for the following rename attempt.
    const auto tempPath = QFile::encodeName(output.fileName());
    if (tempPath.isEmpty())
        return fail("Could not prepare the PNG in this folder.");
    const auto base = QString::fromUtf8(input.completeBaseName().toUtf8().left(200)) + " - no background";
    for (int n = 1; n <= 1000; ++n) {
        const QString suffix = n == 1 ? QString() : " (" + QString::number(n) + ')';
        const QString path = input.absoluteDir().filePath(base + suffix + ".png");
        // A check followed by rename can overwrite a concurrent export.
        // Claim the destination in one filesystem operation instead.
        const auto destination = QFile::encodeName(path);
        if (::renameat2(AT_FDCWD, tempPath.constData(), AT_FDCWD, destination.constData(), RENAME_NOREPLACE) == 0) {
            output.setAutoRemove(false);
            return path;
        }
        if (errno == EINVAL || errno == ENOSYS || errno == EOPNOTSUPP) {
            // On filesystems without rename flags, link atomically and let
            // QTemporaryFile remove the original temporary name.
            if (::link(tempPath.constData(), destination.constData()) == 0)
                return path;
        }
        if (errno != EEXIST && errno != ENOTEMPTY)
            break;
    }
    return fail("Could not save a new PNG in this folder.");
}
