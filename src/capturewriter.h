#pragma once

#include "captureconfig.h"

#include <QObject>
#include <QSize>
#include <QVideoFrame>
#include <memory>

// Bounded writer for already-composited screen RGB; discard residual alpha.
// All public calls belong to its QObject thread.
class CaptureWriter : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(CaptureWriter)

public:
    explicit CaptureWriter(QObject *parent = nullptr);
    ~CaptureWriter() override;

    static bool available();
    bool start(const QString &path, QSize size, int fps = Klap::CaptureFps);
    bool submit(const QVideoFrame &frame, qint64 slot);
    // Exclusive end slot; frames retain their elapsed-clock timestamps.
    void finish(qint64 endSlot);
    bool active() const { return m_active; }

signals:
    // One compact JSON record per completed/failed operation; no per-frame logs.
    void performance(const QString &summary);
    void finished(const QString &path, qint64 frames, qint64 durationMs);
    void failed(const QString &message);

private:
    struct State;
    void run(State *state);
    std::unique_ptr<State> m_state;
    bool m_active = false;
};
