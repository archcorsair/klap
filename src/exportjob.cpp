#include "exportjob.h"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMimeData>
#include <QTemporaryFile>
#include <QUuid>
#include <algorithm>
#include <cmath>

ExportJob::ExportJob(const QString &storageRoot, const QString &captureRoot, QObject *parent)
    : QObject(parent), m_storageRoot(storageRoot), m_captureRoot(captureRoot)
{
    connect(&m_process, &QProcess::readyReadStandardError, this, [this] {
        m_error = (m_error + QString::fromUtf8(m_process.readAllStandardError())).right(16384);
    });
    connect(&m_process, &QProcess::readyReadStandardOutput, this, [this] {
        // ffmpeg -progress writes key=value lines; out_time_us tracks output time.
        m_progressBuffer += m_process.readAllStandardOutput();
        qsizetype end;
        while ((end = m_progressBuffer.indexOf('\n')) >= 0) {
            const QByteArray line = m_progressBuffer.left(end).trimmed();
            m_progressBuffer.remove(0, end + 1);
            if (!line.startsWith("out_time_us=") || m_durationUs <= 0)
                continue;
            bool ok = false;
            const double outUs = line.mid(12).toDouble(&ok);
            if (ok && outUs >= 0)
                emit progress(m_progressBase + m_progressSpan * std::clamp(outUs / m_durationUs, 0.0, 1.0));
        }
    });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finish(false, tr("Cannot start FFmpeg: %1").arg(m_process.errorString()));
    });
    connect(&m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        if (!m_active)
            return;
        m_error = (m_error + QString::fromUtf8(m_process.readAllStandardError())).right(16384);
        if (m_cancelled || code != 0 || status != QProcess::NormalExit) {
            finish(false, m_cancelled ? tr("Export cancelled; source retained.")
                                     : tr("Export failed; source retained. %1").arg(m_error.right(2000)));
            return;
        }
        if (m_pass == 1) {
            m_pass = 2;
            launch();
            return;
        }
        if (QFileInfo(m_partial).size() <= 0 || !QFile::rename(m_partial, m_destination)) {
            finish(false, tr("Could not publish export. Destination may already exist; source retained."));
            return;
        }
        m_partial.clear();
        if (m_kind == Destination::Clipboard)
            publishClipboard();
        const qint64 bytes = QFileInfo(m_destination).size();
        emit diagnostic(QStringLiteral("EXPORT_OK fps_encoded path=%1 clipboard=%2 bytes=%3")
                            .arg(m_destination).arg(m_kind == Destination::Clipboard).arg(bytes));
        QString message = m_kind == Destination::Clipboard
            ? tr("MP4 copied to the clipboard. It remains available after Klap closes.")
            : tr("Export saved: %1").arg(m_destination);
        if (m_settings.quality == Quality::FitSize && bytes > qint64(m_settings.targetMb) * 1000000)
            message += tr(" The file is slightly larger than the target.");
        finish(true, message, bytes);
    });
}

ExportJob::~ExportJob()
{
    disconnect(&m_process, nullptr, this, nullptr);
    if (m_process.state() != QProcess::NotRunning) {
        m_process.kill();
        m_process.waitForFinished(3000);
    }
    cleanup();
}

void ExportJob::start(const QString &source, const QUrl &destination, double startMs,
                      double endMs, int fps, Destination kind, const Settings &settings)
{
    if (m_active)
        return;
    m_active = true;
    m_cancelled = false;
    m_kind = kind;
    m_error.clear();
    m_destination.clear();
    m_progressBuffer.clear();
    m_pass = 0;
    m_passDir.reset();
    m_settings = settings;
    m_source = source;
    m_fps = fps;
    m_startMs = startMs;
    m_endMs = endMs;
    m_durationUs = (endMs - startMs) * 1000.0;
    const bool validSettings = int(settings.quality) >= 0 && int(settings.quality) <= 3
        && settings.targetMb >= 1 && settings.targetMb <= 1000
        && (settings.scalePercent == 100 || settings.scalePercent == 75 || settings.scalePercent == 50);
    if (!validSettings) {
        finish(false, tr("Invalid export quality, maximum size or scale."));
        return;
    }
    if (source.isEmpty() || !std::isfinite(startMs) || !std::isfinite(endMs)
        || startMs < 0 || endMs <= startMs || fps < 1 || fps > 120) {
        finish(false, tr("Choose a source, a non-empty trim interval, and FPS between 1 and 120."));
        return;
    }
    if (kind == Destination::Clipboard) {
        const QString directory = m_storageRoot + QStringLiteral("/clipboard");
        if (!QDir().mkpath(directory)) {
            finish(false, tr("Cannot create retained clipboard directory."));
            return;
        }
        const QString name = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd-HHmmss-"))
            + QUuid::createUuid().toString(QUuid::Id128) + QStringLiteral(".mp4");
        m_destination = directory + QLatin1Char('/') + name;
    } else {
        m_destination = destination.toLocalFile();
        if (!destination.isLocalFile() || m_destination.isEmpty()) {
            finish(false, tr("Choose a local MP4 destination."));
            return;
        }
        const QString captureRoot = QFileInfo(m_captureRoot).canonicalFilePath();
        const QString parent = QFileInfo(m_destination).absoluteDir().canonicalPath();
        if (!captureRoot.isEmpty() && (parent == captureRoot || parent.startsWith(captureRoot + QLatin1Char('/')))) {
            finish(false, tr("Choose an export folder outside Klap's temporary recordings."));
            return;
        }
    }
    if (QFileInfo::exists(m_destination)) {
        finish(false, tr("Destination already exists. Choose a new filename; existing files are not overwritten."));
        return;
    }
    QTemporaryFile partial(QFileInfo(m_destination).absolutePath() + QStringLiteral("/.klap-XXXXXX.mp4"));
    if (!partial.open()) {
        finish(false, tr("Cannot write to the selected destination; source retained."));
        return;
    }
    partial.setAutoRemove(false);
    m_partial = partial.fileName();
    partial.close();
    const bool fit = settings.quality == Quality::FitSize;
    if (fit) {
        m_passDir = std::make_unique<QTemporaryDir>();
        if (!m_passDir->isValid()) {
            finish(false, tr("Cannot create a temporary folder for two-pass encoding; source retained."));
            return;
        }
        const double seconds = (endMs - startMs) / 1000.0;
        const double kbps = std::floor(double(settings.targetMb) * 1000000.0 * 8.0 * 0.92 / seconds / 1000.0);
        m_bitrateKbps = int(std::clamp(kbps, 50.0, 2.0e9));
    }
    static const char *const qualityNames[] = {"small", "balanced", "high", "fit"}; // "fit": a max size is set and overrides the preset
    emit diagnostic(QStringLiteral("EXPORT_START start_ms=%1 end_ms=%2 fps=%3 quality=%4 scale=%5 max_size_mb=%6 bitrate_kbps=%7 source=%8")
                        .arg(startMs).arg(endMs).arg(fps).arg(QLatin1String(qualityNames[int(settings.quality)]))
                        .arg(settings.scalePercent).arg(fit ? settings.targetMb : 0).arg(fit ? m_bitrateKbps : 0).arg(source));
    m_pass = fit ? 1 : 0;
    launch();
}

void ExportJob::launch()
{
    m_error.clear();
    m_progressBuffer.clear();
    m_progressBase = m_pass == 2 ? 0.5 : 0.0;
    m_progressSpan = m_pass == 0 ? 1.0 : 0.5;
    QString filter = QStringLiteral("fps=%1").arg(m_fps);
    if (m_settings.scalePercent != 100)
        filter += QStringLiteral(",scale=trunc(iw*%1/200)*2:trunc(ih*%1/200)*2:flags=lanczos")
                      .arg(m_settings.scalePercent);
    filter += QStringLiteral(",pad=ceil(iw/2)*2:ceil(ih/2)*2");
    QStringList args = {
        QStringLiteral("-nostdin"), QStringLiteral("-hide_banner"), QStringLiteral("-loglevel"), QStringLiteral("error"),
        QStringLiteral("-nostats"), QStringLiteral("-progress"), QStringLiteral("pipe:1"),
        QStringLiteral("-stats_period"), QStringLiteral("0.1"),
        QStringLiteral("-abort_on"), QStringLiteral("empty_output"),
        QStringLiteral("-y"), QStringLiteral("-i"), m_source,
        QStringLiteral("-ss"), QString::number(m_startMs / 1000.0, 'f', 6),
        QStringLiteral("-t"), QString::number((m_endMs - m_startMs) / 1000.0, 'f', 6),
        QStringLiteral("-map"), QStringLiteral("0:v:0"), QStringLiteral("-an"),
        QStringLiteral("-vf"), filter, QStringLiteral("-c:v"), QStringLiteral("libx264")};
    switch (m_settings.quality) {
    case Quality::Small:
        args += {QStringLiteral("-preset"), QStringLiteral("slow"), QStringLiteral("-crf"), QStringLiteral("28")};
        break;
    case Quality::Balanced:
        args += {QStringLiteral("-preset"), QStringLiteral("medium"), QStringLiteral("-crf"), QStringLiteral("22")};
        break;
    case Quality::High:
        args += {QStringLiteral("-preset"), QStringLiteral("slow"), QStringLiteral("-crf"), QStringLiteral("16")};
        break;
    case Quality::FitSize:
        args += {QStringLiteral("-preset"), QStringLiteral("medium"),
                 QStringLiteral("-pass"), QString::number(m_pass),
                 QStringLiteral("-passlogfile"), m_passDir->filePath(QStringLiteral("x264")),
                 QStringLiteral("-b:v"), QStringLiteral("%1k").arg(m_bitrateKbps),
                 // A VBV cap keeps noisy footage near the target; plain two-pass ABR can
                 // overshoot it several times over.
                 QStringLiteral("-maxrate"), QStringLiteral("%1k").arg(m_bitrateKbps),
                 QStringLiteral("-bufsize"), QStringLiteral("%1k").arg(2 * m_bitrateKbps)};
        break;
    }
    args += {QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p")};
    if (m_pass == 1)
        args += {QStringLiteral("-f"), QStringLiteral("null"), QStringLiteral("/dev/null")};
    else
        args += {QStringLiteral("-movflags"), QStringLiteral("+faststart"), QStringLiteral("-f"),
                 QStringLiteral("mp4"), m_partial};
    m_process.start(QStringLiteral("ffmpeg"), args);
}

void ExportJob::cancel()
{
    if (!m_active)
        return;
    m_cancelled = true;
    m_process.kill();
}

void ExportJob::cleanup()
{
    m_passDir.reset();
    if (!m_partial.isEmpty()) {
        QFile::remove(m_partial);
        m_partial.clear();
    }
}

void ExportJob::finish(bool success, const QString &status, qint64 bytes)
{
    if (!m_active)
        return;
    cleanup();
    m_active = false;
    m_pass = 0;
    const QString path = success ? m_destination : QString{};
    emit finished(success, path, status, success ? bytes : 0);
}

void ExportJob::publishClipboard()
{
    auto *mime = new QMimeData;
    const QUrl url = QUrl::fromLocalFile(m_destination);
    mime->setUrls({url});
    mime->setData(QStringLiteral("x-special/gnome-copied-files"), QByteArray("copy\n") + url.toEncoded());
    mime->setData(QStringLiteral("application/x-kde-cutselection"), QByteArray("0"));
    QGuiApplication::clipboard()->setMimeData(mime);
    emit diagnostic(QStringLiteral("CLIPBOARD_OFFER formats=text/uri-list,x-special/gnome-copied-files,application/x-kde-cutselection path=%1")
                        .arg(m_destination));
}
