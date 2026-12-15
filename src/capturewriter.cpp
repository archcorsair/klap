#include "capturewriter.h"

#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QThread>
#include <QTransform>
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <fcntl.h>
#include <limits>
#include <mutex>
#include <optional>
#include <thread>
#include <unistd.h>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/error.h>
#include <libavutil/mem.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}

namespace {
using Clock = std::chrono::steady_clock;
constexpr int CaptureEncoderThreads = 4;

qint64 nanoseconds(Clock::time_point start)
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
}

struct Stage
{
    qint64 total = 0;
    qint64 maximum = 0;

    void record(qint64 elapsed)
    {
        total += elapsed;
        maximum = std::max(maximum, elapsed);
    }

    QJsonObject json(qint64 frames) const
    {
        return {{QStringLiteral("total_ms"), total / 1000000.0},
                {QStringLiteral("average_ms_per_frame"), frames ? total / 1000000.0 / frames : 0},
                {QStringLiteral("maximum_ms"), maximum / 1000000.0}};
    }
};

struct RgbLayout
{
    AVPixelFormat format = AV_PIX_FMT_NONE;
    int redByte = 0;
    int greenByte = 0;
    int blueByte = 0;
};

RgbLayout rgbLayout(QVideoFrameFormat::PixelFormat format)
{
    // Qt's converter defines these names as channel byte order. In particular,
    // little-endian QImage RGB32 maps to BGRX8888, not XRGB8888. Screen RGB
    // already contains the desktop composition; its alpha is never composited
    // again or used to select a different conversion path.
    switch (format) {
    case QVideoFrameFormat::Format_XRGB8888:
        return {AV_PIX_FMT_0RGB, 1, 2, 3};
    case QVideoFrameFormat::Format_XBGR8888:
        return {AV_PIX_FMT_0BGR, 3, 2, 1};
    case QVideoFrameFormat::Format_BGRX8888:
        return {AV_PIX_FMT_BGR0, 2, 1, 0};
    case QVideoFrameFormat::Format_RGBX8888:
        return {AV_PIX_FMT_RGB0, 0, 1, 2};
    case QVideoFrameFormat::Format_ARGB8888:
    case QVideoFrameFormat::Format_ARGB8888_Premultiplied:
        return {AV_PIX_FMT_ARGB, 1, 2, 3};
    case QVideoFrameFormat::Format_BGRA8888:
    case QVideoFrameFormat::Format_BGRA8888_Premultiplied:
        return {AV_PIX_FMT_BGRA, 2, 1, 0};
    case QVideoFrameFormat::Format_ABGR8888:
        return {AV_PIX_FMT_ABGR, 3, 2, 1};
    case QVideoFrameFormat::Format_RGBA8888:
        return {AV_PIX_FMT_RGBA, 0, 1, 2};
    default:
        return {};
    }
}

QImage screenRgbImage(const QVideoFrame &frame, RgbLayout layout)
{
    QImage image(frame.size(), QImage::Format_RGB32);
    if (image.isNull())
        throw QStringLiteral("Cannot allocate capture image.");
    for (int row = 0; row < frame.height(); ++row) {
        const uchar *pixels = frame.bits(0) + qint64(row) * frame.bytesPerLine(0);
        auto *output = reinterpret_cast<QRgb *>(image.scanLine(row));
        for (int column = 0; column < frame.width(); ++column) {
            output[column] = qRgb(pixels[layout.redByte], pixels[layout.greenByte], pixels[layout.blueByte]);
            pixels += 4;
        }
    }
    return image;
}

struct ReadMapping
{
    explicit ReadMapping(const QVideoFrame &input) : frame(input)
    {
        mapped = frame.map(QVideoFrame::ReadOnly);
    }
    ~ReadMapping()
    {
        if (mapped)
            frame.unmap();
    }
    QVideoFrame frame;
    bool mapped = false;
};

QString avError(const char *operation, int result)
{
    char message[AV_ERROR_MAX_STRING_SIZE];
    av_strerror(result, message, sizeof(message));
    return QStringLiteral("%1: %2").arg(QString::fromLatin1(operation), QString::fromUtf8(message));
}

void check(int result, const char *operation)
{
    if (result < 0)
        throw avError(operation, result);
}

int writeBytes(void *opaque, const uint8_t *bytes, int length)
{
    const int fd = *static_cast<int *>(opaque);
    int written = 0;
    while (written < length) {
        const ssize_t result = ::write(fd, bytes + written, length - written);
        if (result < 0) {
            if (errno == EINTR)
                continue;
            return AVERROR(errno);
        }
        if (result == 0)
            return AVERROR(EIO);
        written += int(result);
    }
    return written;
}

int64_t seekBytes(void *opaque, int64_t offset, int whence)
{
    const int fd = *static_cast<int *>(opaque);
    if (whence == AVSEEK_SIZE) {
        const off_t previous = ::lseek(fd, 0, SEEK_CUR);
        if (previous < 0)
            return AVERROR(errno);
        const off_t end = ::lseek(fd, 0, SEEK_END);
        const int savedError = errno;
        if (::lseek(fd, previous, SEEK_SET) < 0)
            return AVERROR(errno);
        return end < 0 ? AVERROR(savedError) : end;
    }
    const off_t result = ::lseek(fd, offset, whence & ~AVSEEK_FORCE);
    return result < 0 ? AVERROR(errno) : result;
}

// Resources stay entirely on the encoder thread, including custom file I/O.
struct Encoder
{
    AVFormatContext *format = nullptr;
    AVCodecContext *codec = nullptr;
    AVIOContext *io = nullptr;
    AVStream *stream = nullptr;
    AVFrame *frame = nullptr;
    AVPacket *packet = nullptr;
    SwsContext *scale = nullptr;
    int fd = -1;
    qint64 frames = 0;
    qint64 nextKeySlot = 0;
    Stage imageTime;
    Stage scaleTime;
    Stage encoderTime;
    Stage muxTime;
    AVPixelFormat scaleInputFormat = AV_PIX_FMT_NONE;
    qint64 directFrames = 0;
    qint64 imageFrames = 0;
    qint64 resizedFrames = 0;

    ~Encoder()
    {
        sws_freeContext(scale);
        av_packet_free(&packet);
        av_frame_free(&frame);
        avcodec_free_context(&codec);
        avformat_free_context(format);
        if (io) {
            av_freep(&io->buffer);
            avio_context_free(&io);
        }
        if (fd >= 0)
            ::close(fd);
    }

    void initialize(QSize size, int fps)
    {
        const AVCodec *encoder = avcodec_find_encoder_by_name("libx264");
        if (!encoder)
            throw QStringLiteral("The installed FFmpeg has no libx264 encoder.");
        check(avformat_alloc_output_context2(&format, nullptr, "mp4", nullptr), "Create MP4 muxer");
        codec = avcodec_alloc_context3(encoder);
        frame = av_frame_alloc();
        packet = av_packet_alloc();
        stream = avformat_new_stream(format, nullptr);
        if (!codec || !frame || !packet || !stream)
            throw QStringLiteral("Cannot allocate capture encoder resources.");
        codec->width = size.width() + (size.width() & 1);
        codec->height = size.height() + (size.height() & 1);
        codec->pix_fmt = AV_PIX_FMT_YUV420P;
        codec->time_base = AVRational{1, fps};
        codec->framerate = AVRational{fps, 1};
        codec->gop_size = fps;
        codec->max_b_frames = 0;
        // A small fixed thread count bounds encoder concurrency and buffering.
        codec->thread_count = CaptureEncoderThreads;
        codec->flags |= AV_CODEC_FLAG_FRAME_DURATION;
        if (format->oformat->flags & AVFMT_GLOBALHEADER)
            codec->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        codec->color_range = AVCOL_RANGE_MPEG;
        codec->colorspace = AVCOL_SPC_BT709;
        codec->color_primaries = AVCOL_PRI_BT709;
        codec->color_trc = AVCOL_TRC_BT709;
        check(av_opt_set(codec->priv_data, "preset", "veryfast", 0), "Set H.264 preset");
        check(av_opt_set(codec->priv_data, "crf", "20", 0), "Set H.264 quality");
        check(av_opt_set(codec->priv_data, "tune", "zerolatency", 0), "Disable encoder lookahead");
        check(av_opt_set(codec->priv_data, "x264-params", "scenecut=0:open-gop=0", 0), "Set closed GOPs");
        check(avcodec_open2(codec, encoder, nullptr), "Open H.264 encoder");
        stream->time_base = codec->time_base;
        stream->avg_frame_rate = codec->framerate;
        check(avcodec_parameters_from_context(stream->codecpar, codec), "Set stream parameters");

        constexpr int bufferSize = 32 * 1024;
        auto *buffer = static_cast<unsigned char *>(av_malloc(bufferSize));
        if (!buffer)
            throw QStringLiteral("Cannot allocate capture I/O buffer.");
        io = avio_alloc_context(buffer, bufferSize, 1, &fd, nullptr, writeBytes, seekBytes);
        if (!io) {
            av_free(buffer);
            throw QStringLiteral("Cannot create capture I/O context.");
        }
        format->pb = io;
        format->flags |= AVFMT_FLAG_CUSTOM_IO;
        AVDictionary *options = nullptr;
        av_dict_set(&options, "movflags", "frag_keyframe+empty_moov+default_base_moof", 0);
        const int headerResult = avformat_write_header(format, &options);
        av_dict_free(&options);
        check(headerResult, "Write fragmented MP4 header");
        avio_flush(io);
        check(io->error, "Flush MP4 header");

        frame->format = codec->pix_fmt;
        frame->width = codec->width;
        frame->height = codec->height;
        frame->color_range = codec->color_range;
        frame->colorspace = codec->colorspace;
        frame->color_primaries = codec->color_primaries;
        frame->color_trc = codec->color_trc;
        check(av_frame_get_buffer(frame, 32), "Allocate YUV capture frame");
    }

    void convert(const QVideoFrame &input, QSize size)
    {
        const auto imageStart = Clock::now();
        const auto surface = input.surfaceFormat();
        const RgbLayout layout = rgbLayout(input.pixelFormat());
        QImage image;
        if (layout.format != AV_PIX_FMT_NONE && input.handleType() == QVideoFrame::NoHandle) {
            // Read-only mappings can coexist across shared QVideoFrame copies;
            // Qt serializes the map count and buffer access with mapMutex.
            // We never change producer metadata or pixels and unmap on errors.
            ReadMapping mapping(input);
            if (!mapping.mapped)
                throw QStringLiteral("Cannot map the captured RGB frame for reading.");
            const int stride = mapping.frame.bytesPerLine(0);
            if (mapping.frame.planeCount() != 1 || stride < qint64(input.width()) * 4
                || mapping.frame.mappedBytes(0) < qint64(stride) * input.height())
                throw QStringLiteral("Captured RGB frame has an invalid memory layout.");
            const QVideoFrame &mapped = mapping.frame;
            if (input.size() == size && size == QSize(codec->width, codec->height)
                && input.rotation() == QtVideo::Rotation::None && !input.mirrored()
                && surface.rotation() == QtVideo::Rotation::None && !surface.isMirrored()
                && surface.scanLineDirection() == QVideoFrameFormat::TopToBottom) {
                imageTime.record(nanoseconds(imageStart));
                convertPixels(mapped.bits(0), stride, layout.format);
                ++directFrames;
                return;
            }
            // Padding/transforms use the same captured RGB bytes as the direct
            // path, including formats whose labels describe premultiplication.
            image = screenRgbImage(mapped, layout);
            if (surface.scanLineDirection() == QVideoFrameFormat::BottomToTop)
                image = image.flipped(Qt::Vertical);
            if (surface.rotation() != QtVideo::Rotation::None)
                image = image.transformed(QTransform().rotate(int(surface.rotation())));
            if (surface.isMirrored())
                image = image.flipped(Qt::Horizontal);
        } else {
            // Qt maps other buffers through its const API. Keep its returned
            // RGB channels opaque before padding, without unpremultiplication.
            image = input.toImage();
            if (image.isNull())
                throw QStringLiteral("Cannot read the captured video frame on the encoder thread.");
            if (image.hasAlphaChannel()) {
                image = image.copy();
                const bool byteOrdered = image.format() == QImage::Format_RGBA8888
                    || image.format() == QImage::Format_RGBA8888_Premultiplied;
                if (!image.reinterpretAsFormat(byteOrdered ? QImage::Format_RGBX8888 : QImage::Format_RGB32))
                    throw QStringLiteral("Cannot discard capture image alpha.");
            }
        }
        if (input.rotation() != QtVideo::Rotation::None)
            image = image.transformed(QTransform().rotate(int(input.rotation())));
        if (input.mirrored())
            image = image.transformed(QTransform().scale(-1, 1));
        // KWin renegotiates the stream size when the window resizes or a popup
        // opens. Fit such frames into the first frame's size, keeping aspect
        // ratio, centred on black, so recording continues at constant size.
        QPoint origin(0, 0);
        const bool resized = image.size() != size;
        if (resized) {
            image = image.scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            if (image.isNull())
                throw QStringLiteral("Cannot fit the resized capture frame.");
            origin = QPoint((size.width() - image.width()) / 2, (size.height() - image.height()) / 2);
        }
        QImage padded(codec->width, codec->height, QImage::Format_RGBA8888);
        if (padded.isNull())
            throw QStringLiteral("Cannot allocate capture image.");
        padded.fill(Qt::black);
        {
            QPainter painter(&padded);
            painter.drawImage(origin, image);
        }
        imageTime.record(nanoseconds(imageStart));
        convertPixels(padded.constBits(), int(padded.bytesPerLine()), AV_PIX_FMT_RGBA);
        ++imageFrames;
        if (resized)
            ++resizedFrames;
    }

    void convertPixels(const uint8_t *pixels, int stride, AVPixelFormat sourceFormat)
    {
        const auto scaleStart = Clock::now();
        if (sourceFormat != scaleInputFormat) {
            scale = sws_getCachedContext(scale, codec->width, codec->height, sourceFormat,
                                        codec->width, codec->height, codec->pix_fmt,
                                        SWS_BILINEAR, nullptr, nullptr, nullptr);
            if (!scale)
                throw QStringLiteral("Cannot create capture color converter.");
            const int *coefficients = sws_getCoefficients(SWS_CS_ITU709);
            check(sws_setColorspaceDetails(scale, coefficients, 1, coefficients, 0,
                                          0, 1 << 16, 1 << 16), "Set capture color conversion");
            scaleInputFormat = sourceFormat;
        }
        check(av_frame_make_writable(frame), "Prepare YUV capture frame");
        const uint8_t *planes[4] = {pixels, nullptr, nullptr, nullptr};
        const int strides[4] = {stride, 0, 0, 0};
        const int rows = sws_scale(scale, planes, strides, 0, codec->height,
                                   frame->data, frame->linesize);
        if (rows != codec->height)
            throw QStringLiteral("Capture color conversion returned an incomplete frame.");
        scaleTime.record(nanoseconds(scaleStart));
    }

    void drain()
    {
        for (;;) {
            const int result = avcodec_receive_packet(codec, packet);
            if (result == AVERROR(EAGAIN) || result == AVERROR_EOF)
                return;
            check(result, "Receive H.264 packet");
            if (packet->duration <= 0)
                throw QStringLiteral("H.264 encoder returned an invalid frame duration.");
            av_packet_rescale_ts(packet, codec->time_base, stream->time_base);
            packet->stream_index = stream->index;
            const auto muxStart = Clock::now();
            const int writeResult = av_write_frame(format, packet);
            av_packet_unref(packet);
            check(writeResult, "Write capture packet");
            // Keyframes make the muxer complete the preceding fragment. Flush
            // its bytes now so process interruption preserves completed GOPs.
            avio_flush(io);
            check(io->error, "Flush capture fragment");
            muxTime.record(nanoseconds(muxStart));
        }
    }

    void encode(qint64 slot, qint64 duration)
    {
        const auto encoderStart = Clock::now();
        const qint64 previousMux = muxTime.total;
        frame->pts = slot;
        frame->duration = duration;
        frame->pict_type = slot >= nextKeySlot ? AV_PICTURE_TYPE_I : AV_PICTURE_TYPE_NONE;
        if (slot >= nextKeySlot)
            nextKeySlot = (slot / codec->framerate.num + 1) * codec->framerate.num;
        check(avcodec_send_frame(codec, frame), "Encode capture frame");
        ++frames;
        drain();
        encoderTime.record(nanoseconds(encoderStart) - (muxTime.total - previousMux));
    }

    void finish()
    {
        const auto encoderStart = Clock::now();
        const qint64 previousMux = muxTime.total;
        check(avcodec_send_frame(codec, nullptr), "Flush H.264 encoder");
        drain();
        encoderTime.record(nanoseconds(encoderStart) - (muxTime.total - previousMux));
        const auto muxStart = Clock::now();
        check(av_write_trailer(format), "Finish capture MP4");
        avio_flush(io);
        check(io->error, "Flush final capture fragment");
        // Explicit close reports delayed file-system errors before success.
        const int result = ::close(fd);
        fd = -1;
        if (result < 0)
            throw avError("Close capture file", AVERROR(errno));
        muxTime.record(nanoseconds(muxStart));
    }
};
} // namespace

struct CaptureWriter::State
{
    QString path;
    QSize size;
    int fps = 30;
    int fd = -1;
    std::mutex mutex;
    std::condition_variable wake;
    struct Pending {
        QVideoFrame frame;
        qint64 slot;
    };
    std::optional<Pending> pending;
    qint64 lastSubmitted = -1;
    qint64 submitted = 0;
    qint64 replaced = 0;
    qint64 endSlot = 0;
    bool stopping = false;
    std::thread worker;
};

CaptureWriter::CaptureWriter(QObject *parent) : QObject(parent) {}

CaptureWriter::~CaptureWriter()
{
    if (!m_state)
        return;
    {
        std::lock_guard lock(m_state->mutex);
        m_state->stopping = true;
        m_state->endSlot = std::max(m_state->endSlot, m_state->lastSubmitted + 1);
    }
    m_state->wake.notify_one();
    if (m_state->worker.joinable())
        m_state->worker.join();
}

bool CaptureWriter::available()
{
    return avcodec_find_encoder_by_name("libx264") && av_guess_format("mp4", nullptr, nullptr);
}

bool CaptureWriter::start(const QString &path, QSize size, int fps)
{
    Q_ASSERT(QThread::currentThread() == thread());
    if (m_active)
        return false;
    if (path.isEmpty() || path.contains(QChar::Null) || size.isEmpty()
        || size.width() >= std::numeric_limits<int>::max()
        || size.height() >= std::numeric_limits<int>::max() || fps < 1 || fps > 120) {
        emit failed(QStringLiteral("Invalid capture path, dimensions, or frame rate."));
        return false;
    }
    auto state = std::make_unique<State>();
    state->path = path;
    state->size = size;
    state->fps = fps;
    const QByteArray encodedPath = QFile::encodeName(path);
    const int fd = ::open(encodedPath.constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) {
        emit failed(avError("Create capture file (existing files are not overwritten)", AVERROR(errno)));
        return false;
    }
    state->fd = fd;
    m_state = std::move(state);
    m_active = true;
    try {
        m_state->worker = std::thread([this, state = m_state.get()] { run(state); });
    } catch (const std::exception &error) {
        ::close(fd);
        m_state.reset();
        m_active = false;
        emit failed(QStringLiteral("Cannot start capture encoder: %1").arg(QString::fromUtf8(error.what())));
        return false;
    }
    return true;
}

bool CaptureWriter::submit(const QVideoFrame &frame, qint64 slot)
{
    Q_ASSERT(QThread::currentThread() == thread());
    if (!m_active || !frame.isValid() || slot < 0
        || slot > std::numeric_limits<qint64>::max() / 1000)
        return false;
    {
        std::lock_guard lock(m_state->mutex);
        if (m_state->stopping || slot <= m_state->lastSubmitted)
            return false;
        // One replaceable mailbox, rather than one queued Qt event per frame.
        ++m_state->submitted;
        if (m_state->pending)
            ++m_state->replaced;
        m_state->pending = State::Pending{frame, slot};
        m_state->lastSubmitted = slot;
    }
    m_state->wake.notify_one();
    return true;
}

void CaptureWriter::finish(qint64 endSlot)
{
    Q_ASSERT(QThread::currentThread() == thread());
    if (!m_active)
        return;
    {
        std::lock_guard lock(m_state->mutex);
        if (m_state->stopping)
            return;
        m_state->endSlot = std::max(endSlot, m_state->lastSubmitted + 1);
        m_state->stopping = true;
    }
    m_state->wake.notify_one();
}

void CaptureWriter::run(State *state)
{
    QString error;
    qint64 frames = 0;
    qint64 durationMs = 0;
    QJsonObject stages;
    qint64 startupNs = 0;
    QJsonObject conversionPaths;
    {
        Encoder encoder;
        encoder.fd = state->fd;
        try {
            const auto startupStart = Clock::now();
            encoder.initialize(state->size, state->fps);
            startupNs = nanoseconds(startupStart);
            qint64 heldSlot = -1;
            for (;;) {
                std::optional<State::Pending> pending;
                qint64 endSlot = 0;
                bool stopping = false;
                {
                    std::unique_lock lock(state->mutex);
                    state->wake.wait(lock, [state] { return state->pending || state->stopping; });
                    pending = std::move(state->pending);
                    state->pending.reset();
                    stopping = state->stopping;
                    endSlot = state->endSlot;
                }
                if (pending) {
                    if (heldSlot >= 0)
                        encoder.encode(heldSlot, pending->slot - heldSlot);
                    encoder.convert(pending->frame, state->size);
                    // The first image also covers any startup time while the
                    // bounded mailbox was replaced during encoder setup.
                    heldSlot = heldSlot < 0 ? 0 : pending->slot;
                }
                if (stopping) {
                    if (heldSlot < 0)
                        throw QStringLiteral("No video frames were received.");
                    encoder.encode(heldSlot, endSlot - heldSlot);
                    encoder.finish();
                    frames = encoder.frames;
                    durationMs = av_rescale_q(endSlot, AVRational{1, state->fps}, AVRational{1, 1000});
                    break;
                }
            }
        } catch (const QString &message) {
            error = message;
        } catch (const std::exception &exception) {
            error = QString::fromUtf8(exception.what());
        }
        frames = encoder.frames;
        stages = {{QStringLiteral("image"), encoder.imageTime.json(frames)},
                  {QStringLiteral("scale"), encoder.scaleTime.json(frames)},
                  {QStringLiteral("encoder"), encoder.encoderTime.json(frames)},
                  {QStringLiteral("mux_io"), encoder.muxTime.json(frames)}};
        conversionPaths = {{QStringLiteral("direct_cpu_rgb_frames"), encoder.directFrames},
                           {QStringLiteral("qt_image_frames"), encoder.imageFrames},
                           {QStringLiteral("resized_frames"), encoder.resizedFrames}};
    }
    {
        std::lock_guard lock(state->mutex);
        state->stopping = true;
        state->pending.reset();
    }
    QMetaObject::invokeMethod(this, [this, state, error, frames, durationMs, stages, startupNs, conversionPaths] {
        if (state->worker.joinable())
            state->worker.join();
        const QString path = state->path;
        const QJsonObject diagnostic{
            {QStringLiteral("event"), QStringLiteral("capture_performance")},
            {QStringLiteral("source_width"), state->size.width()},
            {QStringLiteral("source_height"), state->size.height()},
            {QStringLiteral("target_fps"), state->fps},
            {QStringLiteral("encoder_threads"), CaptureEncoderThreads},
            {QStringLiteral("submitted_frames"), state->submitted},
            {QStringLiteral("replaced_frames"), state->replaced},
            {QStringLiteral("encoded_frames"), frames},
            {QStringLiteral("duration_ms"), durationMs},
            {QStringLiteral("effective_fps"), durationMs ? frames * 1000.0 / durationMs : 0},
            {QStringLiteral("startup_ms"), startupNs / 1000000.0},
            {QStringLiteral("success"), error.isEmpty()},
            {QStringLiteral("stages"), stages},
            {QStringLiteral("conversion_paths"), conversionPaths},
        };
        m_state.reset();
        m_active = false;
        emit performance(QString::fromUtf8(QJsonDocument(diagnostic).toJson(QJsonDocument::Compact)));
        if (error.isEmpty())
            emit finished(path, frames, durationMs);
        else
            emit failed(error);
    }, Qt::QueuedConnection);
}
