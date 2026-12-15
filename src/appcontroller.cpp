#include "appcontroller.h"
#include "appsettings.h"
#include "captureconfig.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QMetaEnum>
#include <QStandardPaths>
#include <QTextStream>
#include <QUuid>
#include <QVideoFrame>
#include <cmath>

namespace {
QString uniqueName()
{
    return QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd-HHmmss-"))
        + QUuid::createUuid().toString(QUuid::Id128);
}

// Exclusive end slot for a recording stopped after the given elapsed time.
qint64 endSlotAfter(qint64 elapsedNs, qint64 lastSlot)
{
    return qMax(lastSlot + 1, (elapsedNs * Klap::CaptureFps + 999999999) / 1000000000);
}
}

AppController::AppController(QObject *parent)
    : QObject(parent),
      m_storage(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)),
      m_captureRoot(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/captures")),
      m_exportJob(m_storage, m_captureRoot)
{
    m_exportFps = AppSettings::exportFps();
    m_exportQuality = static_cast<ExportQuality>(AppSettings::exportQuality());
    m_exportMaxSizeMb = AppSettings::exportMaxSizeMb();
    m_exportScale = AppSettings::exportScale();
    m_status = tr("Choose a screen or drag a region to record.");
    connect(&m_screen, &DesktopCapture::frameReady, &m_sink, &QVideoSink::setVideoFrame);
    m_captureDelay.setSingleShot(true);
    m_captureDelay.setInterval(150);
    connect(&m_regionSelection, &RegionSelection::accepted, this, [this](const QRect &region) {
        if (m_state != State::Selecting)
            return;
        const QByteArray window = m_regionSelection.mode() == RegionSelection::Mode::Window
            ? m_regionSelection.windowUuid() : QByteArray{};
        disconnect(&m_captureDelay, &QTimer::timeout, this, nullptr);
        connect(&m_captureDelay, &QTimer::timeout, this, [this, region, window] {
            if (m_state != State::Selecting)
                return;
            if (window.isEmpty()) {
                setCaptureRegion(region);
                m_screen.start(region);
                return;
            }
            // The window may have moved while the selector unmapped.
            const auto current = m_regionSelection.windowList()->window(window);
            setCaptureRegion(current && !current->geometry.isEmpty() ? current->geometry : region);
            m_captureWindowUuid = window;
            m_screen.startWindow(window);
        });
        m_captureDelay.start(); // Allow selector surfaces to unmap before streaming.
    });
    // The recording frame follows the captured window's live geometry.
    connect(m_regionSelection.windowList(), &WindowList::windowGeometryChanged, this,
            [this](const QByteArray &uuid, const QRect &geometry) {
        if (m_captureWindowUuid.isEmpty() || uuid != m_captureWindowUuid || geometry.isEmpty()
            || (m_state != State::Selecting && m_state != State::Recording))
            return;
        setCaptureRegion(geometry);
    });
    connect(&m_regionSelection, &RegionSelection::cancelled, this, [this] {
        if (m_state == State::Selecting)
            stopCapture();
    });
    m_frameTimer.setTimerType(Qt::PreciseTimer);
    m_frameTimer.setInterval(5);
    connect(&m_frameTimer, &QTimer::timeout, this, &AppController::feedRecorder);
    m_displayTimer.setInterval(250);
    connect(&m_displayTimer, &QTimer::timeout, this, &AppController::elapsedChanged);
    m_selectionTimeout.setSingleShot(true);
    m_selectionTimeout.setInterval(120000);
    connect(&m_selectionTimeout, &QTimer::timeout, this, [this] {
        if (m_state != State::Selecting)
            return;
        stopCapture();
        setState(restingState(), tr("Selection timed out. Your previous recording is kept."));
    });
    connect(&m_screen, &DesktopCapture::error, this,
            [this](const QString &message) {
        note(QStringLiteral("CAPTURE_ERROR ") + message);
        m_selectionTimeout.stop();
        if (m_state == State::Recording) {
            // KWin ends a window stream when the window closes; keep the clip.
            m_windowStreamEnded = !m_captureWindowUuid.isEmpty();
            stopCapture();
        } else if (m_state == State::Selecting) {
            stopCapture();
            setState(restingState(), tr("Capture could not start: %1").arg(message));
        }
    });
    connect(&m_writer, &CaptureWriter::failed, this, [this](const QString &message) {
        note(QStringLiteral("RECORDER_ERROR ") + message);
        m_selectionTimeout.stop();
        m_frameTimer.stop();
        m_testTimer.stop();
        m_displayTimer.stop();
        m_screen.stop();
        m_latestFrame = {};
        setCaptureRegion({});
        removeOwnedFile(m_capturePath);
        setState(restingState(), tr("Recording failed: %1").arg(message));
    });
    connect(&m_writer, &CaptureWriter::performance, this, [this](const QString &summary) {
        note(QStringLiteral("CAPTURE_PERFORMANCE ") + summary);
    });
    connect(&m_sink, &QVideoSink::videoFrameChanged, this, [this](const QVideoFrame &frame) {
        if (!frame.isValid() || (m_state != State::Selecting && m_state != State::Recording))
            return;
        ++m_frames;
        // Retain only the newest frame; incoming display FPS must not set movie speed.
        m_latestFrame = frame;
        m_lastPts = frame.startTime();
        if (m_frames == 1) {
            m_firstPts = frame.startTime();
            note(QStringLiteral("FIRST_FRAME size=%1x%2 pts_us=%3 pixel_format=%4")
                     .arg(frame.width()).arg(frame.height()).arg(m_firstPts)
                     .arg(int(frame.pixelFormat())));
            m_selectionTimeout.stop();
            m_lastSlot = -1;
            m_stopElapsedMs = 0;
            m_elapsed.start();
            if (!m_writer.start(m_capturePath, frame.size(), Klap::CaptureFps)) {
                m_screen.stop();
                setCaptureRegion({});
                setState(restingState(), tr("Could not start the capture encoder; previous clip retained."));
                return;
            }
            m_writer.submit(frame, 0);
            m_lastSlot = 0;
            setState(State::Recording, tr("Recording %1 × %2. Stop when you are finished.")
                     .arg(frame.width()).arg(frame.height()));
            m_frameTimer.start();
            m_displayTimer.start();
            emit elapsedChanged();
            feedRecorder();
        }
    });
    connect(&m_writer, &CaptureWriter::finished, this,
            [this](const QString &path, qint64 encodedFrames, qint64 durationMs) {
            m_frameTimer.stop();
            m_testTimer.stop();
            m_displayTimer.stop();
            m_screen.stop();
            setCaptureRegion({});
            note(QStringLiteral("CAPTURE_STOP wall_ms=%1 recorder_ms=%2 frames=%3 first_pts_us=%4 last_pts_us=%5 encoded_frames=%6 path=%7")
                     .arg(m_stopElapsedMs ? m_stopElapsedMs : m_elapsed.elapsed())
                     .arg(durationMs).arg(m_frames)
                     .arg(m_firstPts).arg(m_lastPts).arg(encodedFrames).arg(path));
            m_latestFrame = {};
            if (encodedFrames > 0 && QFileInfo(path).size() > 0) {
                assignSource(path, true);
                setState(State::Ready, m_windowStreamEnded
                    ? tr("The window closed or its stream ended, so recording stopped. Preview, trim, and export your recording.")
                    : tr("Preview, trim, and export your recording."));
                m_windowStreamEnded = false;
                emit captureFinished(path);
            } else {
                removeOwnedFile(path);
                m_windowStreamEnded = false;
                setState(restingState(), tr("Capture produced no usable file."));
            }
    });
    connect(&m_exportJob, &ExportJob::diagnostic, this, &AppController::note);
    connect(&m_exportJob, &ExportJob::progress, this, [this](double fraction) {
        if (m_state != State::Exporting || qFuzzyCompare(fraction, m_exportProgress))
            return;
        m_exportProgress = fraction;
        emit exportProgressChanged();
    });
    connect(&m_exportJob, &ExportJob::finished, this,
            [this](bool success, const QString &path, const QString &status, qint64 bytes) {
        QString resultStatus = status;
        setLastExportBytes(success ? bytes : 0);
        if (success) {
            setUnsaved(false);
            const bool fpsSaved = AppSettings::saveExportFps(m_exportFps);
            const bool folderSaved = !m_fileExport || AppSettings::saveExportFolder(
                QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
            if (!fpsSaved || !folderSaved)
                resultStatus += tr(" Export succeeded, but preferences could not be saved.");
            if (m_fileExport)
                emit exportFolderChanged();
        }
        setState(restingState(), resultStatus);
        emit exportFinished(success, path);
    });
}

AppController::~AppController()
{
    const qint64 endSlot = m_elapsed.isValid() ? endSlotAfter(m_elapsed.nsecsElapsed(), m_lastSlot) : 0;
    disconnect(&m_exportJob, nullptr, this, nullptr);
    m_frameTimer.stop();
    m_testTimer.stop();
    m_captureDelay.stop();
    m_screen.stop();
    if (m_writer.active())
        m_writer.finish(endSlot); // An unfinished scratch file is purged on next launch.
    if (m_ownsSource)
        removeOwnedFile(m_source.toLocalFile());
}

int AppController::purgeStaleCaptures()
{
    const QDir root(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/captures"));
    int removed = 0;
    for (const QFileInfo &file : root.entryInfoList({QStringLiteral("*.mp4")}, QDir::Files | QDir::Hidden))
        removed += QFile::remove(file.absoluteFilePath());
    return removed;
}

QString AppController::stateName() const
{
    return QString::fromLatin1(QMetaEnum::fromType<State>().valueToKey(int(m_state)));
}

bool AppController::busy() const
{
    return m_state == State::Selecting || m_state == State::Recording
        || m_state == State::Finalizing || m_state == State::Exporting;
}

AppController::State AppController::restingState() const
{
    return m_source.isEmpty() ? State::Idle : State::Ready;
}

QUrl AppController::exportFolder() const
{
    return AppSettings::exportFolder();
}

void AppController::setState(State state, const QString &status)
{
    const bool stateChange = m_state != state;
    m_state = state;
    if (stateChange)
        emit stateChanged();
    setStatus(status);
    note(QStringLiteral("STATE %1 %2").arg(stateName(), status));
}

void AppController::setStatus(const QString &status)
{
    if (m_status == status)
        return;
    m_status = status;
    emit statusChanged();
}

void AppController::setUnsaved(bool unsaved)
{
    if (m_unsaved == unsaved)
        return;
    m_unsaved = unsaved;
    emit unsavedChanged();
}

void AppController::setCaptureRegion(const QRect &region)
{
    if (region.isEmpty())
        m_captureWindowUuid.clear(); // Window captures end with their region.
    if (m_captureRegion == region)
        return;
    m_captureRegion = region;
    emit captureRegionChanged();
}

void AppController::note(const QString &message)
{
    const auto line = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs) + u' ' + message;
    m_diagnostics = (m_diagnostics + line + u'\n').right(12000);
    QTextStream(stderr) << line << '\n';
    emit diagnosticsChanged();
}

bool AppController::configureCaptureFormat()
{
    if (!CaptureWriter::available()) {
        setState(restingState(), tr("The H.264 encoder is unavailable."));
        return false;
    }
    note(QStringLiteral("CAPTURE_FORMAT H264/MP4 supported; libx264 fragmented MP4, 8-bit yuv420p"));
    return true;
}

bool AppController::prepareCapture(const QString &prefix)
{
    if (busy())
        return false;
    if (!QDir().mkpath(m_captureRoot)) {
        setState(restingState(), tr("Cannot create capture directory: %1").arg(m_captureRoot));
        return false;
    }
    m_capturePath = m_captureRoot + u'/' + prefix + uniqueName() + QStringLiteral(".mp4");
    if (!configureCaptureFormat())
        return false;
    m_frames = 0;
    m_firstPts = m_lastPts = -1;
    return true;
}

void AppController::startCapture()
{
    if (!prepareCapture())
        return;
    m_windowStreamEnded = false;
    setState(State::Selecting, tr("Drag a region, or choose Window or Screen to pick what to record."));
    m_selectionTimeout.start();
    m_regionSelection.begin();
}

bool AppController::recordSyntheticClip()
{
    if (!prepareCapture(QStringLiteral("synthetic-")))
        return false;
    disconnect(&m_testTimer, &QTimer::timeout, this, nullptr);
    connect(&m_testTimer, &QTimer::timeout, this, [this] {
        if (m_elapsed.elapsed() >= 3000) {
            m_testTimer.stop();
            stopCapture();
            return;
        }
        if (m_elapsed.elapsed() < 2000) {
            QImage image(320, 240, QImage::Format_RGB32);
            image.fill(m_elapsed.elapsed() < 1000 ? Qt::red : Qt::green);
            QVideoFrame frame(image);
            m_sink.setVideoFrame(frame);
        }
    });
    setState(State::Selecting, tr("Encoding synthetic frames for the recorder check."));
    QImage first(320, 240, QImage::Format_RGB32);
    first.fill(Qt::red);
    m_sink.setVideoFrame(QVideoFrame(first));
    m_testTimer.setTimerType(Qt::PreciseTimer);
    m_testTimer.start(5);
    return true;
}

void AppController::feedRecorder()
{
    if (m_state != State::Recording || !m_latestFrame.isValid())
        return;
    const qint64 slot = m_elapsed.nsecsElapsed() * Klap::CaptureFps / 1000000000;
    if (slot <= m_lastSlot)
        return;
    // A full encoder retries with the latest clock slot, never queues stale frames.
    // Repeating the latest image also preserves elapsed time on a static desktop.
    if (m_writer.submit(m_latestFrame, slot)) {
        m_lastSlot = slot;
    }
}

void AppController::stopCapture()
{
    m_selectionTimeout.stop();
    m_captureDelay.stop();
    if (m_state == State::Selecting) {
        setState(restingState(), tr("Selection stopped."));
        m_regionSelection.cancel();
        m_screen.stop();
        setCaptureRegion({});
    } else if (m_state == State::Recording) {
        const qint64 stopNs = m_elapsed.nsecsElapsed();
        m_stopElapsedMs = stopNs / 1000000;
        const qint64 endSlot = endSlotAfter(stopNs, m_lastSlot);
        m_frameTimer.stop();
        m_testTimer.stop();
        m_displayTimer.stop();
        m_screen.stop();
        setCaptureRegion({});
        setState(State::Finalizing, tr("Finishing the recording…"));
        m_writer.finish(endSlot);
    }
}

void AppController::load(const QUrl &url)
{
    if (busy())
        return;
    const QFileInfo file(url.toLocalFile());
    if (!url.isLocalFile() || !file.isFile() || !file.isReadable()) {
        setState(restingState(), tr("Cannot open the selected local file."));
        return;
    }
    assignSource(file.canonicalFilePath(), false);
    setState(State::Ready, tr("Source loaded; it will not be modified."));
}

void AppController::discard()
{
    if (busy() || m_source.isEmpty())
        return;
    if (m_ownsSource)
        removeOwnedFile(m_source.toLocalFile());
    m_source = QUrl{};
    m_ownsSource = false;
    m_duration = 0;
    m_trimStart = 0;
    m_trimEnd = -1;
    m_exportFps = AppSettings::exportFps();
    setUnsaved(false);
    emit sourceChanged();
    emit selectionChanged();
    setState(State::Idle, tr("Choose a screen or drag a region to record."));
}

void AppController::assignSource(const QString &path, bool owned)
{
    const QUrl url = QUrl::fromLocalFile(path);
    if (url == m_source) {
        m_ownsSource = m_ownsSource || owned;
        return;
    }
    // The replaced clip was either exported or confirmed for discarding by the UI.
    if (m_ownsSource)
        removeOwnedFile(m_source.toLocalFile());
    m_source = url;
    m_ownsSource = owned;
    m_duration = 0;
    m_trimStart = 0;
    m_trimEnd = -1;
    m_exportFps = AppSettings::exportFps();
    setUnsaved(true);
    emit sourceChanged();
    emit selectionChanged();
}

void AppController::removeOwnedFile(const QString &path)
{
    // Only scratch captures directly inside the capture root are ever deleted.
    if (path.isEmpty() || QFileInfo(path).absolutePath() != QDir(m_captureRoot).absolutePath())
        return;
    if (QFile::exists(path) && !QFile::remove(path))
        note(QStringLiteral("CAPTURE_DISCARD_ERROR ") + path);
}

void AppController::setDuration(double milliseconds)
{
    if (!std::isfinite(milliseconds) || milliseconds <= 0 || m_source.isEmpty())
        return;
    m_duration = milliseconds;
    if (m_trimEnd < 0 || m_trimEnd > m_duration)
        m_trimEnd = m_duration;
    if (m_trimStart >= m_trimEnd)
        m_trimStart = 0;
    emit selectionChanged();
}

void AppController::setTrim(double startMs, double endMs)
{
    if (busy() || !std::isfinite(startMs) || !std::isfinite(endMs) || startMs < 0
        || endMs <= startMs || endMs > m_duration) {
        emit selectionChanged();
        return;
    }
    if (m_trimStart == startMs && m_trimEnd == endMs)
        return;
    m_trimStart = startMs;
    m_trimEnd = endMs;
    setUnsaved(true);
    emit selectionChanged();
}

void AppController::setExportFps(int fps)
{
    if (busy() || fps < 1 || fps > 120 || fps == m_exportFps)
        return;
    m_exportFps = fps;
    if (!AppSettings::saveExportFps(fps))
        setStatus(tr("FPS changed for this recording, but its default could not be saved."));
    setUnsaved(true);
    emit selectionChanged();
}

void AppController::setExportQuality(ExportQuality quality)
{
    const int value = static_cast<int>(quality);
    if (busy() || value < 0 || value > 2 || quality == m_exportQuality)
        return;
    m_exportQuality = quality;
    if (!AppSettings::saveExportQuality(value))
        setStatus(tr("Export quality changed, but its default could not be saved."));
    emit exportSettingsChanged();
}

void AppController::setExportMaxSizeMb(int megabytes)
{
    if (busy() || megabytes < 0 || megabytes > 1000 || megabytes == m_exportMaxSizeMb)
        return;
    m_exportMaxSizeMb = megabytes;
    if (!AppSettings::saveExportMaxSizeMb(megabytes))
        setStatus(tr("Maximum size changed, but its default could not be saved."));
    emit exportSettingsChanged();
}

void AppController::setExportScale(int percent)
{
    if (busy() || (percent != 100 && percent != 75 && percent != 50) || percent == m_exportScale)
        return;
    m_exportScale = percent;
    if (!AppSettings::saveExportScale(percent))
        setStatus(tr("Export scale changed, but its default could not be saved."));
    emit exportSettingsChanged();
}

void AppController::setLastExportBytes(qint64 bytes)
{
    if (m_lastExportBytes == bytes)
        return;
    m_lastExportBytes = bytes;
    emit lastExportBytesChanged();
}

void AppController::exportClip(const QUrl &destination, double startMs, double endMs, int fps, bool clipboard)
{
    if (busy())
        return;
    if (m_source.isEmpty() || !std::isfinite(startMs) || !std::isfinite(endMs)
        || startMs < 0 || endMs <= startMs || fps < 1 || fps > 120) {
        setState(restingState(), tr("Choose a source, a non-empty trim interval, and FPS between 1 and 120."));
        setLastExportBytes(0);
        emit exportFinished(false, {});
        return;
    }
    m_trimStart = startMs;
    m_trimEnd = endMs;
    m_exportFps = fps;
    setUnsaved(true);
    emit selectionChanged();
    m_exportProgress = 0;
    emit exportProgressChanged();
    setState(State::Exporting, tr("Exporting selected interval at %1 FPS…").arg(fps));
    m_fileExport = !clipboard;
    m_exportJob.start(m_source.toLocalFile(), destination, startMs, endMs, fps,
                      clipboard ? ExportJob::Destination::Clipboard : ExportJob::Destination::File,
                      {m_exportMaxSizeMb > 0 ? ExportJob::Quality::FitSize : static_cast<ExportJob::Quality>(m_exportQuality),
                       m_exportMaxSizeMb > 0 ? m_exportMaxSizeMb : 10, m_exportScale});
}

void AppController::cancelExport()
{
    if (m_state == State::Exporting)
        m_exportJob.cancel();
}
