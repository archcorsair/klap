#include "previewframes.h"

#include <QFileInfo>
#include <cmath>

namespace {
constexpr int FrameCount = 8;
constexpr int FrameTimeoutMs = 5000;
constexpr int TotalTimeoutMs = 20000;
}

PreviewFrames::PreviewFrames(QObject *parent) : QObject(parent)
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(50);
    m_frameTimeout.setSingleShot(true);
    m_frameTimeout.setInterval(FrameTimeoutMs);
    m_totalTimeout.setSingleShot(true);
    m_totalTimeout.setInterval(TotalTimeoutMs);
    // Thumbnails never need encoder diagnostics; do not buffer unlimited output.
    m_process.setStandardOutputFile(QProcess::nullDevice());
    m_process.setStandardErrorFile(QProcess::nullDevice());
    connect(&m_debounce, &QTimer::timeout, this, &PreviewFrames::begin);
    connect(&m_frameTimeout, &QTimer::timeout, this, &PreviewFrames::timeout);
    connect(&m_totalTimeout, &QTimer::timeout, this, &PreviewFrames::timeout);
    connect(&m_process, &QProcess::finished, this, &PreviewFrames::finished);
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finished(-1, QProcess::CrashExit);
    });
}

PreviewFrames::~PreviewFrames()
{
    m_process.disconnect(this);
    if (m_process.state() != QProcess::NotRunning) {
        m_process.kill();
        m_process.waitForFinished(1000);
    }
}

void PreviewFrames::setSource(const QUrl &source)
{
    if (source == m_source)
        return;
    m_source = source;
    refresh();
    emit sourceChanged();
}

void PreviewFrames::setDurationMs(double durationMs)
{
    if (!std::isfinite(durationMs) || durationMs < 0)
        durationMs = 0;
    if (durationMs == m_durationMs)
        return;
    m_durationMs = durationMs;
    refresh();
    emit durationMsChanged();
}

void PreviewFrames::setActive(bool active)
{
    if (active == m_active)
        return;
    m_active = active;
    refresh();
    emit activeChanged();
}

void PreviewFrames::refresh()
{
    ++m_generation;
    m_debounce.stop();
    m_frameTimeout.stop();
    m_totalTimeout.stop();
    if (!m_frames.isEmpty()) {
        m_frames.clear();
        emit framesChanged();
    }
    if (m_process.state() != QProcess::NotRunning) {
        // Retain the private output directory until the old writer has stopped.
        m_process.kill();
    } else {
        discard();
        m_debounce.start();
    }
}

void PreviewFrames::discard()
{
    m_frameTimeout.stop();
    m_totalTimeout.stop();
    m_pendingFrames.clear();
    m_cache.reset();
    m_failed = false;
}

void PreviewFrames::begin()
{
    if (m_process.state() != QProcess::NotRunning || !m_active || m_durationMs <= 0
        || !m_source.isLocalFile())
        return;
    const QFileInfo source(m_source.toLocalFile());
    if (!source.isFile() || !source.isReadable())
        return;
    m_cache = std::make_unique<QTemporaryDir>();
    if (!m_cache->isValid()) {
        discard();
        return;
    }
    m_jobGeneration = m_generation;
    m_frame = 0;
    m_totalTimeout.start();
    startFrame();
}

void PreviewFrames::startFrame()
{
    const double seconds = m_durationMs * (m_frame + 0.5) / FrameCount / 1000.0;
    const QString output = m_cache->filePath(QString::number(m_frame) + QStringLiteral(".png"));
    m_frameTimeout.start();
    m_process.start(QStringLiteral("ffmpeg"), {
        QStringLiteral("-nostdin"), QStringLiteral("-hide_banner"), QStringLiteral("-loglevel"), QStringLiteral("error"),
        QStringLiteral("-filter_threads"), QStringLiteral("1"),
        QStringLiteral("-ss"), QString::number(seconds, 'f', 6),
        QStringLiteral("-threads"), QStringLiteral("1"), QStringLiteral("-i"), m_source.toLocalFile(),
        QStringLiteral("-frames:v"), QStringLiteral("1"), QStringLiteral("-an"),
        QStringLiteral("-vf"), QStringLiteral("scale=160:90:force_original_aspect_ratio=decrease"),
        QStringLiteral("-threads"), QStringLiteral("1"), output
    });
}

void PreviewFrames::finished(int exitCode, QProcess::ExitStatus status)
{
    m_frameTimeout.stop();
    if (m_jobGeneration != m_generation) {
        discard();
        m_debounce.start();
        return;
    }
    const QString output = m_cache ? m_cache->filePath(QString::number(m_frame) + QStringLiteral(".png")) : QString{};
    if (m_failed || status != QProcess::NormalExit || exitCode != 0 || QFileInfo(output).size() <= 0) {
        discard();
        return;
    }
    m_pendingFrames.append(QUrl::fromLocalFile(output));
    if (++m_frame == FrameCount) {
        m_totalTimeout.stop();
        m_frames = m_pendingFrames;
        m_pendingFrames.clear();
        emit framesChanged();
    } else {
        startFrame();
    }
}

void PreviewFrames::timeout()
{
    m_failed = true;
    if (m_process.state() != QProcess::NotRunning)
        m_process.kill();
    else
        discard();
}
