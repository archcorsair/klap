#include "capturewriter.h"

#include <QElapsedTimer>
#include <QGuiApplication>
#include <QImage>
#include <QTextStream>
#include <QTimer>
#include <cstdlib>

// Standalone, offscreen-only exercise; it never opens the screen picker.
int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    if (argc != 3)
        return 2;
    const QString mode = QString::fromLocal8Bit(argv[1]);
    const QString path = QString::fromLocal8Bit(argv[2]);
    CaptureWriter writer;
    QImage image(mode == QStringLiteral("resize") ? QSize(320, 240) : QSize(321, 241), QImage::Format_RGB32);
    image.fill(Qt::red);
    QVideoFrame frame(image);
    frame.setStartTime(1234);
    frame.setEndTime(5678);
    int completed = 0;
    QObject::connect(&writer, &CaptureWriter::failed, &app, [&](const QString &message) {
        QTextStream(stderr) << message << '\n';
        app.exit(1);
    });
    QObject::connect(&writer, &CaptureWriter::finished, &app,
                     [&](const QString &, qint64 count, qint64 duration) {
        if (frame.startTime() != 1234 || frame.endTime() != 5678
            || duration != 3000 || count < 1 || writer.active()) {
            app.exit(1);
            return;
        }
        QTextStream(stdout) << "frames=" << count << " duration_ms=" << duration << '\n';
        if (mode == QStringLiteral("restart") && ++completed == 1) {
            if (!writer.start(path + QStringLiteral(".second.mp4"), image.size())
                || !writer.submit(frame, 0)) {
                app.exit(1);
                return;
            }
            writer.finish(90);
            return;
        }
        app.exit(0);
    });
    if (!CaptureWriter::available() || !writer.start(path, image.size()))
        return 1;
    if (!writer.submit(frame, 0) || writer.submit(frame, 0))
        return 1;
    if (mode == QStringLiteral("flood") || mode == QStringLiteral("restart")) {
        for (int slot = 1; slot < 90; ++slot) {
            if (!writer.submit(frame, slot))
                return 1;
        }
        writer.finish(90);
        if (writer.submit(frame, 90))
            return 1;
    } else {
        QElapsedTimer elapsed;
        elapsed.start();
        auto *timer = new QTimer(&app);
        timer->setTimerType(Qt::PreciseTimer);
        QObject::connect(timer, &QTimer::timeout, &app, [&, timer] {
            const qint64 slot = elapsed.nsecsElapsed() * 30 / 1000000000;
            if (mode == QStringLiteral("crash") && slot >= 135)
                std::_Exit(0);
            if (mode != QStringLiteral("crash") && slot >= 90) {
                timer->stop();
                writer.finish(90);
                return;
            }
            if (mode == QStringLiteral("gaps") && slot % 30 != 0)
                return;
            if (mode == QStringLiteral("resize") && slot >= 15) {
                // Later frames of other sizes must be fitted into 320x240.
                static const QSize sizes[] = {{160, 240}, {640, 240}, {321, 179}};
                static const QColor colors[] = {Qt::green, Qt::blue, Qt::yellow};
                const int index = slot < 30 ? 0 : slot < 45 ? 1 : 2;
                QImage changed(sizes[index], QImage::Format_RGB32);
                changed.fill(colors[index]);
                writer.submit(QVideoFrame(changed), slot);
                return;
            }
            if (slot < 60) {
                QImage current(image.size(), QImage::Format_RGB32);
                current.fill(slot < 30 ? Qt::red : Qt::green);
                frame = QVideoFrame(current);
                frame.setStartTime(1234);
                frame.setEndTime(5678);
            }
            writer.submit(frame, slot);
        });
        timer->start(2);
        // The timer's references stay valid while this nested scope executes.
        QTimer::singleShot(10000, &app, [&] { app.exit(1); });
        return app.exec();
    }
    QTimer::singleShot(10000, &app, [&] { app.exit(1); });
    return app.exec();
}
