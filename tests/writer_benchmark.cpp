#include "capturewriter.h"

#include <QElapsedTimer>
#include <QGuiApplication>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QTextStream>
#include <QTimer>
#include <cstring>

// Fresh CPU frames with desktop-like text/windows and a moving selection.
// This is an encoder benchmark, not a native screen-capture benchmark.
int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    if (argc != 5)
        return 2;
    const QString path = QString::fromLocal8Bit(argv[1]);
    const QSize size(QString::fromLocal8Bit(argv[2]).toInt(), QString::fromLocal8Bit(argv[3]).toInt());
    const int seconds = QString::fromLocal8Bit(argv[4]).toInt();
    if (size.isEmpty() || seconds < 1 || seconds > 60)
        return 2;
    QImage desktop(size, QImage::Format_RGB32);
    desktop.fill(QColor(35, 40, 48));
    {
        QPainter painter(&desktop);
        painter.setFont(QFont(QStringLiteral("monospace"), 13));
        for (int x = 12; x < size.width(); x += 640) {
            painter.fillRect(x, 18, 615, size.height() - 36, QColor(55, 59, 67));
            painter.setPen(QColor(220, 225, 235));
            for (int y = 50; y < size.height() - 30; y += 27)
                painter.drawText(x + 12, y, QStringLiteral("%1  Capture frame keeps its clock timestamp;").arg(y / 27, 3));
        }
    }
    {
        QPainter painter(&desktop);
        painter.fillRect(0, 0, 64, 64, Qt::red);
        painter.fillRect(size.width() - 64, 0, 64, 64, Qt::green);
        painter.fillRect(0, size.height() - 64, 64, 64, Qt::blue);
        painter.fillRect(size.width() - 64, size.height() - 64, 64, 64, Qt::white);
    }
    // Let Qt define the fixture's byte layout. On this little-endian host,
    // ARGB32 maps to the observed native BGRA8888 format (enum value 4).
    const QImage nativePixels = desktop.convertToFormat(QImage::Format_ARGB32);
    const auto nativeFormat = QVideoFrameFormat::pixelFormatFromImageFormat(nativePixels.format());
    CaptureWriter writer;
    QString performance;
    QObject::connect(&writer, &CaptureWriter::performance, &app, [&](const QString &record) {
        performance = record;
    });
    QObject::connect(&writer, &CaptureWriter::failed, &app, [&](const QString &message) {
        QTextStream(stderr) << message << '\n';
        app.exit(1);
    });
    QElapsedTimer elapsed;
    qint64 producerNs = 0;
    qint64 lastSlot = -1;
    qint64 submitted = 0;
    QTimer timer;
    timer.setTimerType(Qt::PreciseTimer);
    QObject::connect(&writer, &CaptureWriter::finished, &app, [&](const QString &, qint64 frames, qint64 durationMs) {
        QJsonObject result = QJsonDocument::fromJson(performance.toUtf8()).object();
        result.insert(QStringLiteral("width"), size.width());
        result.insert(QStringLiteral("height"), size.height());
        result.insert(QStringLiteral("source_pixel_format"), int(nativeFormat));
        result.insert(QStringLiteral("producer_average_ms"), submitted ? producerNs / 1000000.0 / submitted : 0);
        result.insert(QStringLiteral("wall_ms"), elapsed.elapsed());
        QTextStream(stdout) << QJsonDocument(result).toJson(QJsonDocument::Compact) << '\n';
        app.exit(frames > 0 && durationMs == seconds * 1000 ? 0 : 1);
    });
    const auto submit = [&](qint64 slot) {
        QElapsedTimer producer;
        producer.start();
        QVideoFrame frame(QVideoFrameFormat(size, nativeFormat));
        if (!frame.map(QVideoFrame::WriteOnly))
            return false;
        for (int row = 0; row < size.height(); ++row)
            std::memcpy(frame.bits(0) + row * frame.bytesPerLine(0),
                        nativePixels.constScanLine(row), size.width() * 4);
        {
            const int position = int(slot * 41 % qMax(1, size.width() - 180));
            const QRgb marker = qRgb(30, 130, 210);
            for (int row = 82; row < qMin(size.height(), 192); ++row)
                for (int column = position; column < qMin(size.width(), position + 160); ++column)
                    std::memcpy(frame.bits(0) + row * frame.bytesPerLine(0) + column * 4, &marker, sizeof(marker));
        }
        frame.unmap();
        producerNs += producer.nsecsElapsed();
        if (!writer.submit(frame, slot))
            return false;
        lastSlot = slot;
        ++submitted;
        return true;
    };
    if (!writer.start(path, size))
        return 1;
    elapsed.start();
    if (!submit(0))
        return 1;
    QObject::connect(&timer, &QTimer::timeout, &app, [&] {
        const qint64 slot = elapsed.nsecsElapsed() * 30 / 1000000000;
        if (slot >= seconds * 30) {
            timer.stop();
            writer.finish(seconds * 30);
        } else if (slot > lastSlot && !submit(slot)) {
            app.exit(1);
        }
    });
    timer.start(2);
    QTimer::singleShot((seconds + 10) * 1000, &app, [&] { app.exit(1); });
    return app.exec();
}
