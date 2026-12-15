#include "capturewriter.h"

#include <QGuiApplication>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QFile>
#include <QPainter>
#include <QTextStream>
#include <QTimer>
#include <cstring>

int alternatingFrames(QGuiApplication &app, const QString &mode, const QString &path)
{
    // Native screen RGB is already composited by the desktop. Alternate only
    // border alpha while keeping its visible RGB identical, without prewarming
    // the submitted frame's image cache.
    constexpr int count = 10;
    const bool odd = mode.endsWith(QStringLiteral("odd"));
    const bool rotated = mode.endsWith(QStringLiteral("rotated"));
    const bool premultiplied = mode.endsWith(QStringLiteral("premultiplied"));
    const QSize size(odd ? 321 : 320, odd ? 241 : 240);
    const int alphas[count] = {255, 0, 255, 1, 255, 127, 255, 128, 255, 254};
    CaptureWriter writer;
    QJsonArray references;
    QList<QVideoFrame> sources;
    QList<QByteArray> originalPixels;
    qint64 directFrames = -1;
    qint64 imageFrames = -1;
    int submitted = 0;
    QObject::connect(&writer, &CaptureWriter::performance, &app, [&](const QString &record) {
        const auto paths = QJsonDocument::fromJson(record.toUtf8()).object()
                               .value(QStringLiteral("conversion_paths")).toObject();
        directFrames = paths.value(QStringLiteral("direct_cpu_rgb_frames")).toInteger();
        imageFrames = paths.value(QStringLiteral("qt_image_frames")).toInteger();
    });
    QObject::connect(&writer, &CaptureWriter::failed, &app, [&](const QString &message) {
        QTextStream(stderr) << message << '\n';
        app.exit(1);
    });
    QObject::connect(&writer, &CaptureWriter::finished, &app, [&](const QString &, qint64 frames, qint64 duration) {
        QFile referenceFile(path + QStringLiteral(".reference.json"));
        const QJsonObject result{{QStringLiteral("frames"), references},
                                 {QStringLiteral("width"), (size.width() + 1) & ~1},
                                 {QStringLiteral("height"), (size.height() + 1) & ~1}};
        const bool saved = referenceFile.open(QIODevice::WriteOnly)
            && referenceFile.write(QJsonDocument(result).toJson()) > 0;
        bool untouched = true;
        for (int index = 0; index < sources.size(); ++index) {
            QVideoFrame &source = sources[index];
            untouched &= source.startTime() == 1234 && source.endTime() == 5678
                && !source.isMapped() && source.map(QVideoFrame::ReadOnly);
            if (!source.isMapped())
                continue;
            for (int row = 0; row < size.height(); ++row)
                untouched &= std::memcmp(source.bits(0) + row * source.bytesPerLine(0),
                                         originalPixels[index].constData() + row * size.width() * 4,
                                         size.width() * 4) == 0;
            source.unmap();
        }
        app.exit(saved && untouched && directFrames + imageFrames == count
                 && frames == count && duration == count * 100 ? 0 : 1);
    });
    if (!writer.start(path, size))
        return 1;
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &app, [&] {
        if (submitted == count) {
            timer.stop();
            writer.finish(count * 3);
            return;
        }
        QImage image(size, premultiplied ? QImage::Format_ARGB32_Premultiplied : QImage::Format_ARGB32);
        image.fill(QColor(112, 160, 208, alphas[submitted]));
        {
            QPainter painter(&image);
            painter.fillRect(32, 32, 192, 120, QColor(48, 80, 112));
        }
        QVideoFrame input(QVideoFrameFormat(image.size(), QVideoFrameFormat::pixelFormatFromImageFormat(image.format())));
        if (!input.map(QVideoFrame::WriteOnly)) {
            app.exit(1);
            return;
        }
        QByteArray original;
        for (int row = 0; row < image.height(); ++row) {
            std::memcpy(input.bits(0) + row * input.bytesPerLine(0), image.constScanLine(row), image.width() * 4);
            original.append(reinterpret_cast<const char *>(image.constScanLine(row)), image.width() * 4);
        }
        input.unmap();
        // A fresh buffer keeps reference conversion independent from the
        // worker. Drop screen alpha rather than painting RGB over black again.
        QImage opaque = image.copy();
        if (!opaque.reinterpretAsFormat(QImage::Format_RGB32)) {
            app.exit(1);
            return;
        }
        if (rotated) {
            input.setRotation(QtVideo::Rotation::Clockwise180);
            opaque = opaque.transformed(QTransform().rotate(180));
        }
        const QImage reference = QVideoFrame(opaque).toImage();
        QJsonArray colors;
        for (const QPoint point : {QPoint(60, 16), QPoint(60, 60), QPoint(160, 120)}) {
            const QColor color = reference.pixelColor(point);
            colors.append(QJsonArray{color.red(), color.green(), color.blue()});
        }
        references.append(colors);
        input.setStartTime(1234);
        input.setEndTime(5678);
        sources.append(input);
        originalPixels.append(original);
        if (!writer.submit(input, submitted * 3)) {
            app.exit(1);
            return;
        }
        ++submitted;
    });
    timer.start(100);
    QTimer::singleShot(10000, &app, [&] { app.exit(1); });
    return app.exec();
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    if (argc != 3)
        return 2;
    const QString mode = QString::fromLocal8Bit(argv[1]);
    if (mode.startsWith(QStringLiteral("alternating-bgra")))
        return alternatingFrames(app, mode, QString::fromLocal8Bit(argv[2]));
    QVideoFrameFormat::PixelFormat format;
    if (mode == QStringLiteral("xrgb"))
        format = QVideoFrameFormat::Format_XRGB8888;
    else if (mode == QStringLiteral("xbgr"))
        format = QVideoFrameFormat::Format_XBGR8888;
    else if (mode == QStringLiteral("bgrx"))
        format = QVideoFrameFormat::Format_BGRX8888;
    else if (mode == QStringLiteral("rgbx"))
        format = QVideoFrameFormat::Format_RGBX8888;
    else if (mode == QStringLiteral("bgra"))
        format = QVideoFrameFormat::Format_BGRA8888;
    else if (mode == QStringLiteral("qimage-rgb32"))
        format = QVideoFrameFormat::pixelFormatFromImageFormat(QImage::Format_RGB32);
    else if (mode == QStringLiteral("rgba") || mode.startsWith(QStringLiteral("alpha")))
        format = QVideoFrameFormat::Format_RGBA8888;
    else
        return 2;
    QVideoFrame input(QVideoFrameFormat(QSize(320, 240), format));
    if (!input.map(QVideoFrame::WriteOnly))
        return 1;
    for (int row = 0; row < 240; ++row) {
        for (int column = 0; column < 320; ++column) {
            const unsigned red = row < 120 ? (column < 160 ? 255 : 0) : (column < 160 ? 0 : 255);
            const unsigned green = column >= 160 ? 255 : 0;
            const unsigned blue = row >= 120 ? 255 : 0;
            uchar *pixel = input.bits(0) + row * input.bytesPerLine(0) + column * 4;
            if (format == QVideoFrameFormat::Format_RGBX8888 || format == QVideoFrameFormat::Format_RGBA8888) {
                pixel[0] = uchar(red);
                pixel[1] = uchar(green);
                pixel[2] = uchar(blue);
                pixel[3] = mode == QStringLiteral("alpha")
                    || (mode == QStringLiteral("alpha-tail") && row == 239 && column == 319) ? 128 : 255;
            } else if (format == QVideoFrameFormat::Format_XRGB8888) {
                pixel[0] = 255;
                pixel[1] = uchar(red);
                pixel[2] = uchar(green);
                pixel[3] = uchar(blue);
            } else if (format == QVideoFrameFormat::Format_XBGR8888) {
                pixel[0] = 255;
                pixel[1] = uchar(blue);
                pixel[2] = uchar(green);
                pixel[3] = uchar(red);
            } else {
                pixel[0] = uchar(blue);
                pixel[1] = uchar(green);
                pixel[2] = uchar(red);
                pixel[3] = 255;
            }
        }
    }
    input.unmap();
    if (mode == QStringLiteral("qimage-rgb32")) {
        QImage image(320, 240, QImage::Format_RGB32);
        for (int row = 0; row < 240; ++row)
            for (int column = 0; column < 320; ++column)
                image.setPixelColor(column, row, row < 120 ? (column < 160 ? Qt::red : Qt::green)
                                                          : (column < 160 ? Qt::blue : Qt::white));
        input = QVideoFrame(image);
    }
    // Verify the fixture through Qt's conversion independently of the writer's
    // byte-layout table; a copied layout assumption must not pass this test.
    const QImage reference = input.toImage();
    if (reference.isNull())
        return 1;
    if (!mode.startsWith(QStringLiteral("alpha"))) {
        const QColor expected[] = {Qt::red, Qt::green, Qt::blue, Qt::white};
        const QPoint centers[] = {{80, 60}, {240, 60}, {80, 180}, {240, 180}};
        for (int index = 0; index < 4; ++index) {
            if (reference.pixelColor(centers[index]).rgb() != expected[index].rgb()) {
                QTextStream(stderr) << "Fixture does not match Qt's pixel conversion: " << mode << '\n';
                return 1;
            }
        }
    }
    input.setStartTime(1234);
    input.setEndTime(5678);
    // Exercise shared concurrent read mappings instead of image-backed frames.
    if (!input.map(QVideoFrame::ReadOnly))
        return 1;
    CaptureWriter writer;
    qint64 directFrames = -1;
    QObject::connect(&writer, &CaptureWriter::performance, &app, [&](const QString &record) {
        directFrames = QJsonDocument::fromJson(record.toUtf8()).object()
                           .value(QStringLiteral("conversion_paths")).toObject()
                           .value(QStringLiteral("direct_cpu_rgb_frames")).toInteger();
    });
    QObject::connect(&writer, &CaptureWriter::failed, &app, [&](const QString &message) {
        QTextStream(stderr) << message << '\n';
        app.exit(1);
    });
    QObject::connect(&writer, &CaptureWriter::finished, &app, [&](const QString &, qint64 count, qint64 duration) {
        const bool expectedPath = directFrames == 1;
        const bool untouched = input.isMapped() && input.mapMode() == QVideoFrame::ReadOnly
            && input.startTime() == 1234 && input.endTime() == 5678;
        input.unmap();
        app.exit(expectedPath && untouched && count == 1 && duration == 1000 ? 0 : 1);
    });
    if (!writer.start(QString::fromLocal8Bit(argv[2]), input.size()) || !writer.submit(input, 0))
        return 1;
    writer.finish(30);
    QTimer::singleShot(10000, &app, [&] { app.exit(1); });
    return app.exec();
}
