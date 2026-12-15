#include "desktopcapture.h"
#include "desktopcaptureframe_p.h"

#include <QGuiApplication>
#include <QTimer>
#include <QVideoFrameFormat>
#include <array>
#include <cstring>
#include <iostream>
#include <limits>

namespace {
int failures = 0;
void check(bool condition, const char *name)
{
    if (!condition) {
        std::cerr << "FAIL " << name << '\n';
        ++failures;
    }
}
void checkBytes(QVideoFrame frame, const unsigned char *expected, int count, const char *name)
{
    if (!frame.map(QVideoFrame::ReadOnly)) {
        check(false, name);
        return;
    }
    check(std::memcmp(frame.bits(0), expected, size_t(count)) == 0, name);
    frame.unmap();
}
}

int main(int argc, char **argv)
{
    // Every invocation is headless, including direct execution outside CTest.
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    using F = QVideoFrameFormat;
    const std::array<std::pair<spa_video_format, F::PixelFormat>, 6> formats{{
        {SPA_VIDEO_FORMAT_RGBx, F::Format_RGBX8888},
        {SPA_VIDEO_FORMAT_RGBA, F::Format_RGBA8888},
        {SPA_VIDEO_FORMAT_BGRx, F::Format_BGRX8888},
        {SPA_VIDEO_FORMAT_BGRA, F::Format_BGRA8888},
        {SPA_VIDEO_FORMAT_xBGR, F::Format_XBGR8888},
        {SPA_VIDEO_FORMAT_ABGR, F::Format_ABGR8888},
    }};
    for (const auto &[spaFormat, qtFormat] : formats) {
        // Distinct channel values and alpha zero expose swaps/premultiplication.
        unsigned char borrowed[]{17, 93, 201, 0, 9, 8, 7, 6,
                                 33, 44, 55, 12, 1, 2, 3, 4};
        const unsigned char row0[]{17, 93, 201, 0};
        const unsigned char row1[]{33, 44, 55, 12};
        auto frame = DesktopCaptureDetail::copyFrame(borrowed, {1, 2}, 8, spaFormat);
        check(frame.isValid() && frame.pixelFormat() == qtFormat, "SPA byte format mapping");
        std::memset(borrowed, 255, sizeof borrowed);
        checkBytes(frame, row0, 4, "frame owns bytes and preserves residual alpha");
        if (frame.map(QVideoFrame::ReadOnly)) {
            check(std::memcmp(frame.bits(0) + frame.bytesPerLine(0), row1, 4) == 0,
                  "source stride excludes padding and retains second row");
            frame.unmap();
        } else {
            check(false, "map stride frame");
        }
    }
    const unsigned char rgb[]{17, 93, 201, 99};
    const unsigned char rgbExpected[]{17, 93, 201, 255};
    const unsigned char bgrExpected[]{201, 93, 17, 255};
    const unsigned char grayExpected[]{17, 17, 17, 255};
    checkBytes(DesktopCaptureDetail::copyFrame(rgb, {1, 1}, 4, SPA_VIDEO_FORMAT_RGB), rgbExpected, 4, "RGB expansion");
    checkBytes(DesktopCaptureDetail::copyFrame(rgb, {1, 1}, 4, SPA_VIDEO_FORMAT_BGR), bgrExpected, 4, "BGR expansion");
    checkBytes(DesktopCaptureDetail::copyFrame(rgb, {1, 1}, 4, SPA_VIDEO_FORMAT_GRAY8), grayExpected, 4, "gray expansion");
    check(!DesktopCaptureDetail::copyFrame(nullptr, {1, 1}, 4, SPA_VIDEO_FORMAT_RGBx).isValid(), "null source");
    check(!DesktopCaptureDetail::copyFrame(rgb, {2, 1}, 4, SPA_VIDEO_FORMAT_RGBx).isValid(), "short stride");
    check(!DesktopCaptureDetail::copyFrame(rgb, {0, 1}, 4, SPA_VIDEO_FORMAT_RGBx).isValid(), "empty source");
    check(!DesktopCaptureDetail::copyFrame(rgb, {1, 1}, -4, SPA_VIDEO_FORMAT_RGBx).isValid(), "negative stride");
    check(!DesktopCaptureDetail::copyFrame(rgb, {1, 1}, 4, SPA_VIDEO_FORMAT_NV12).isValid(), "unsupported format");
    const auto largest = std::numeric_limits<int>::max();
    check(!DesktopCaptureDetail::copyFrame(rgb, {1, largest}, 4, SPA_VIDEO_FORMAT_RGBx).isValid(), "oversized frame");

    // Availability/cancellation do not start any native capture. A deferred
    // failure from a canceled request must not affect the following request.
    DesktopCapture capture;
    int errors = 0;
    QObject::connect(&capture, &DesktopCapture::error, &app, [&](const QString &) { ++errors; });
    capture.start({-100, 0, 100, 100});
    capture.stop();
    QTimer::singleShot(0, &app, [&] {
        check(capture.initialized() && !capture.available(), "asynchronous offscreen availability");
        check(errors == 0, "start canceled before initialization");
        capture.start({0, 0, 100, 100});
        capture.stop();
        capture.start({0, 0, 100, 100});
        QTimer::singleShot(0, &app, [&] {
            check(errors == 1, "canceled deferred error does not duplicate failure");
            capture.stop();
            app.quit();
        });
    });
    app.exec();
    if (failures == 0)
        std::cout << "PASS owned capture pixels, formats, stride, alpha, and cancellation\n";
    return failures ? 1 : 0;
}
