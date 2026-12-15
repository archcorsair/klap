#include "desktopcapture.h"
#include "captureconfig.h"
#include "desktopcaptureframe_p.h"
#include "qwayland-zkde-screencast-unstable-v1.h"

#include <PipeWireSourceStream>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QTimer>
#include <QVideoFrameFormat>
#include <QtWaylandClient/QWaylandClientExtensionTemplate>
#include <cstring>
#include <functional>
#include <limits>

namespace {
class ScreencastManager final
    : public QWaylandClientExtensionTemplate<ScreencastManager>,
      public QtWayland::zkde_screencast_unstable_v1
{
public:
    ScreencastManager() : QWaylandClientExtensionTemplate(6) { initialize(); }
    ~ScreencastManager() override
    {
        if (isInitialized())
            destroy();
    }
};

class ScreencastStream final : public QtWayland::zkde_screencast_stream_unstable_v1
{
public:
    std::function<void(quint64)> ready;
    std::function<void(const QString &)> failed;
    ~ScreencastStream() override
    {
        if (isInitialized())
            close();
    }

private:
    quint64 m_serial = 0;
    void zkde_screencast_stream_unstable_v1_serial(uint32_t hi, uint32_t lo) override
    {
        m_serial = (quint64(hi) << 32) | lo;
    }
    void zkde_screencast_stream_unstable_v1_created(uint32_t) override
    {
        if (m_serial)
            ready(m_serial);
        else
            failed(QStringLiteral("KWin did not provide the capture stream identity."));
    }
    void zkde_screencast_stream_unstable_v1_closed() override
    {
        failed(QStringLiteral("The selected desktop capture stream closed."));
    }
    void zkde_screencast_stream_unstable_v1_failed(const QString &message) override
    {
        failed(message);
    }
};
}

QVideoFrame DesktopCaptureDetail::copyFrame(const void *data, QSize size, qint32 stride,
                                           spa_video_format format)
{
    using F = QVideoFrameFormat;
    F::PixelFormat qtFormat = F::Format_Invalid;
    int channels = 4;
    switch (format) {
    case SPA_VIDEO_FORMAT_RGBx: qtFormat = F::Format_RGBX8888; break;
    case SPA_VIDEO_FORMAT_RGBA: qtFormat = F::Format_RGBA8888; break;
    case SPA_VIDEO_FORMAT_BGRx: qtFormat = F::Format_BGRX8888; break;
    case SPA_VIDEO_FORMAT_BGRA: qtFormat = F::Format_BGRA8888; break;
    case SPA_VIDEO_FORMAT_xBGR: qtFormat = F::Format_XBGR8888; break;
    case SPA_VIDEO_FORMAT_ABGR: qtFormat = F::Format_ABGR8888; break;
    case SPA_VIDEO_FORMAT_RGB:
    case SPA_VIDEO_FORMAT_BGR: qtFormat = F::Format_RGBX8888; channels = 3; break;
    case SPA_VIDEO_FORMAT_GRAY8: qtFormat = F::Format_RGBX8888; channels = 1; break;
    default: return {};
    }
    const qint64 rowBytes = qint64(size.width()) * channels;
    if (!data || size.isEmpty() || rowBytes <= 0 || stride < rowBytes
        || qint64(size.width()) * size.height() > std::numeric_limits<int>::max() / 4)
        return {};
    F surface(size, qtFormat);
    surface.setColorRange(F::ColorRange_Full);
    QVideoFrame frame(surface);
    if (!frame.map(QVideoFrame::WriteOnly))
        return {};
    for (int y = 0; y < size.height(); ++y) {
        const auto *src = static_cast<const unsigned char *>(data) + qint64(y) * stride;
        auto *dst = frame.bits(0) + qint64(y) * frame.bytesPerLine(0);
        if (channels == 4) {
            std::memcpy(dst, src, size_t(rowBytes));
        } else {
            for (int x = 0; x < size.width(); ++x) {
                const auto *pixel = src + x * channels;
                dst[x * 4] = pixel[format == SPA_VIDEO_FORMAT_BGR ? 2 : 0];
                dst[x * 4 + 1] = pixel[channels == 1 ? 0 : 1];
                dst[x * 4 + 2] = pixel[channels == 1 ? 0 : (format == SPA_VIDEO_FORMAT_BGR ? 0 : 2)];
                dst[x * 4 + 3] = 255;
            }
        }
    }
    frame.unmap();
    return frame;
}

struct DesktopCapture::Private
{
    explicit Private(DesktopCapture *owner) : q(owner)
    {
        timeout.setSingleShot(true);
        timeout.setInterval(15000);
        QObject::connect(&timeout, &QTimer::timeout, q, [this] {
            fail(QStringLiteral("KWin capture did not deliver a frame within 15 seconds."));
        });
    }

    DesktopCapture *const q;
    std::unique_ptr<ScreencastManager> manager;
    std::unique_ptr<ScreencastStream> stream;
    std::unique_ptr<PipeWireSourceStream> pipe;
    QTimer timeout;
    // What the next begin() asks KWin for: a logical region or one window.
    struct Request
    {
        QRect region;
        QByteArray windowUuid;
        bool isWindow() const { return !windowUuid.isEmpty(); }
        bool valid() const { return isWindow() || region.isValid(); }
    };
    Request pending;
    quint64 generation = 0;
    bool initialized = false;
    bool requested = false;
    QVideoFrame pendingFrame;
    bool deliveryQueued = false;
    bool failurePending = false;

    bool available() const
    {
        return manager && manager->isActive() && manager->QWaylandClientExtension::version() >= 6;
    }

    void clear()
    {
        ++generation;
        requested = false;
        pendingFrame = {};
        deliveryQueued = false;
        failurePending = false;
        pending = {};
        timeout.stop();
        pipe.reset();
        stream.reset();
    }

    void fail(const QString &message)
    {
        if (!requested || failurePending)
            return;
        failurePending = true;
        const auto requestGeneration = generation;
        // Do not delete a generated Wayland callback object from its callback.
        QTimer::singleShot(0, q, [this, message, requestGeneration] {
            if (requestGeneration != generation || !requested)
                return;
            clear();
            emit q->error(message);
        });
    }

    void begin()
    {
        if (!requested || !initialized || stream)
            return;
        if (!available()) {
            fail(QStringLiteral("KDE desktop capture is unavailable. Launch the installed Klap executable with its authorized desktop entry."));
            return;
        }
        if (!pending.valid()) {
            fail(QStringLiteral("Choose a non-empty screen, region or window."));
            return;
        }
        const auto requestGeneration = generation;
        stream = std::make_unique<ScreencastStream>();
        stream->ready = [this, requestGeneration](quint64 serial) {
            if (!requested || generation != requestGeneration || failurePending)
                return;
            pipe = std::make_unique<PipeWireSourceStream>();
            pipe->setUsageHint(PipeWireSourceStream::UsageHint::EncodeSoftware);
            pipe->setAllowDmaBuf(false);
            pipe->setMaxFramerate({Klap::CaptureFps, 1});
            QObject::connect(pipe.get(), &PipeWireSourceStream::frameReceived, q,
                             [this, requestGeneration](const PipeWireFrame &source) {
                if (!requested || generation != requestGeneration || failurePending)
                    return;
                if (!source.dataFrame) {
                    if (source.dmabuf)
                        fail(QStringLiteral("The capture source supplied an unsupported GPU buffer."));
                    return; // Cursor/damage-only notification may contain no pixels.
                }
                const auto &pixels = *source.dataFrame;
                auto frame = DesktopCaptureDetail::copyFrame(pixels.data, pixels.size, pixels.stride, pixels.format);
                if (!frame.isValid()) {
                    fail(QStringLiteral("The capture source supplied an unsupported pixel format or invalid frame."));
                    return;
                }
                if (source.presentationTimestamp)
                    frame.setStartTime(std::chrono::duration_cast<std::chrono::microseconds>(*source.presentationTimestamp).count());
                timeout.stop();
                pendingFrame = frame;
                if (!deliveryQueued) {
                    deliveryQueued = true;
                    // Deliver after PipeWire has requeued its borrowed buffer.
                    // Consumers may synchronously stop/delete the source.
                    QTimer::singleShot(0, q, [this, requestGeneration] {
                        if (!requested || generation != requestGeneration || failurePending)
                            return;
                        deliveryQueued = false;
                        const auto owned = pendingFrame;
                        pendingFrame = {};
                        emit q->frameReady(owned);
                    });
                }
            }, Qt::DirectConnection);
            QObject::connect(pipe.get(), &PipeWireSourceStream::stateChanged, q,
                             [this, requestGeneration](pw_stream_state state, pw_stream_state) {
                if (!requested || generation != requestGeneration || failurePending)
                    return;
                if (state == PW_STREAM_STATE_ERROR)
                    fail(pipe->error().isEmpty() ? QStringLiteral("PipeWire capture failed.") : pipe->error());
                else if (state == PW_STREAM_STATE_UNCONNECTED)
                    fail(QStringLiteral("PipeWire disconnected the capture stream."));
            });
            QObject::connect(pipe.get(), &PipeWireSourceStream::stopStreaming, q,
                             [this, requestGeneration] {
                if (requested && generation == requestGeneration)
                    fail(pipe->error().isEmpty() ? QStringLiteral("PipeWire stopped the capture stream.") : pipe->error());
            });
            if (!pipe->createStream(serial, -1))
                fail(pipe->error().isEmpty() ? QStringLiteral("Could not connect to the PipeWire capture stream.") : pipe->error());
        };
        stream->failed = [this, requestGeneration](const QString &message) {
            if (requested && generation == requestGeneration)
                fail(message);
        };
        // Embedded cursor (mode 2) preserves the visible-cursor default. Region
        // coordinates are global logical; scale 0 selects the highest intersecting
        // output scale.
        if (pending.isWindow()) {
            stream->init(manager->stream_window(QString::fromUtf8(pending.windowUuid), 2));
        } else {
            stream->init(manager->stream_region(pending.region.x(), pending.region.y(),
                                               uint(pending.region.width()), uint(pending.region.height()),
                                               wl_fixed_from_double(0.0), 2));
        }
        pending = {};
        timeout.start();
    }
};

DesktopCapture::DesktopCapture(QObject *parent) : QObject(parent), d(std::make_unique<Private>(this))
{
    QTimer::singleShot(0, this, [this] {
        if (qobject_cast<QGuiApplication *>(QCoreApplication::instance())
            && QGuiApplication::platformName() == QStringLiteral("wayland")) {
            d->manager = std::make_unique<ScreencastManager>();
            connect(d->manager.get(), &QWaylandClientExtension::activeChanged, this, [this] {
                emit availabilityChanged();
                if (!d->available())
                    d->fail(QStringLiteral("The KDE capture interface disappeared."));
            });
        }
        d->initialized = true;
        emit availabilityChanged();
        d->begin();
    });
}

DesktopCapture::~DesktopCapture() { d->clear(); }
bool DesktopCapture::available() const { return d->available(); }
bool DesktopCapture::initialized() const { return d->initialized; }

void DesktopCapture::start(const QRect &logicalRegion)
{
    d->clear();
    d->requested = true;
    d->pending = {logicalRegion, {}};
    d->begin();
}

void DesktopCapture::startWindow(const QByteArray &uuid)
{
    d->clear();
    d->requested = true;
    d->pending = {{}, uuid};
    d->begin();
}

void DesktopCapture::stop() { d->clear(); }
