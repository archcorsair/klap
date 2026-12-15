#pragma once

#include <QSize>
#include <QVideoFrame>
#include <spa/param/video/raw.h>

namespace DesktopCaptureDetail {
// The source is borrowed until the PipeWire callback returns. The result owns
// its bytes, excludes row padding, and preserves already-composited RGB.
QVideoFrame copyFrame(const void *data, QSize size, qint32 stride, spa_video_format format);
}
