#pragma once

#include <QObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <memory>

// Extracts a bounded, disposable filmstrip without decoding the whole recording.
class PreviewFrames : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QUrl source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(double durationMs READ durationMs WRITE setDurationMs NOTIFY durationMsChanged)
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(QVariantList frames READ frames NOTIFY framesChanged)

public:
    explicit PreviewFrames(QObject *parent = nullptr);
    ~PreviewFrames() override;
    QUrl source() const { return m_source; }
    double durationMs() const { return m_durationMs; }
    bool active() const { return m_active; }
    QVariantList frames() const { return m_frames; }
    void setSource(const QUrl &source);
    void setDurationMs(double durationMs);
    void setActive(bool active);

signals:
    void sourceChanged();
    void durationMsChanged();
    void activeChanged();
    void framesChanged();

private:
    void refresh();
    void begin();
    void startFrame();
    void finished(int exitCode, QProcess::ExitStatus status);
    void timeout();
    void discard();

    QUrl m_source;
    double m_durationMs = 0;
    bool m_active = false;
    QVariantList m_frames;
    QVariantList m_pendingFrames;
    QProcess m_process;
    QTimer m_debounce;
    QTimer m_frameTimeout;
    QTimer m_totalTimeout;
    std::unique_ptr<QTemporaryDir> m_cache;
    quint64 m_generation = 0;
    quint64 m_jobGeneration = 0;
    int m_frame = 0;
    bool m_failed = false;
};
