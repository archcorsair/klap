#pragma once

#include "capturewriter.h"
#include "exportjob.h"
#include "desktopcapture.h"
#include "regionselection.h"
#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QRect>
#include <QTimer>
#include <QUrl>
#include <QVideoSink>
#include <QVideoFrame>
#include <QtQml/qqmlregistration.h>

// Coordinates UI state and selection with capture and export services.
// Captures are session scratch files: Klap owns and deletes them once they are
// replaced, discarded, or the application exits. Loaded files are never deleted.
class AppController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(QUrl source READ source NOTIFY sourceChanged)
    Q_PROPERTY(bool unsaved READ unsaved NOTIFY unsavedChanged)
    Q_PROPERTY(QString diagnostics READ diagnostics NOTIFY diagnosticsChanged)
    Q_PROPERTY(QUrl exportFolder READ exportFolder NOTIFY exportFolderChanged)
    Q_PROPERTY(double exportProgress READ exportProgress NOTIFY exportProgressChanged)
    Q_PROPERTY(double trimStart READ trimStart NOTIFY selectionChanged)
    Q_PROPERTY(double trimEnd READ trimEnd NOTIFY selectionChanged)
    Q_PROPERTY(int exportFps READ exportFps WRITE setExportFps NOTIFY selectionChanged)
    Q_PROPERTY(ExportQuality exportQuality READ exportQuality WRITE setExportQuality NOTIFY exportSettingsChanged)
    Q_PROPERTY(int exportMaxSizeMb READ exportMaxSizeMb WRITE setExportMaxSizeMb NOTIFY exportSettingsChanged)
    Q_PROPERTY(int exportScale READ exportScale WRITE setExportScale NOTIFY exportSettingsChanged)
    Q_PROPERTY(qint64 lastExportBytes READ lastExportBytes NOTIFY lastExportBytesChanged)
    Q_PROPERTY(qint64 elapsedMs READ elapsedMs NOTIFY elapsedChanged)
    Q_PROPERTY(QRect captureRegion READ captureRegion NOTIFY captureRegionChanged)
    Q_PROPERTY(RegionSelection *regionSelection READ regionSelection CONSTANT)

public:
    enum class State { Idle, Ready, Selecting, Recording, Finalizing, Exporting };
    Q_ENUM(State)
    // Values are persisted as integers; keep them in step with ExportJob::Quality.
    enum class ExportQuality { Small, Balanced, High };
    Q_ENUM(ExportQuality)

    explicit AppController(QObject *parent = nullptr);
    ~AppController() override;

    State state() const { return m_state; }
    QString stateName() const;
    QString status() const { return m_status; }
    QUrl source() const { return m_source; }
    QString captureRoot() const { return m_captureRoot; }
    bool unsaved() const { return m_unsaved; }
    bool busy() const;
    QString diagnostics() const { return m_diagnostics; }
    QUrl exportFolder() const;
    double exportProgress() const { return m_exportProgress; }
    double trimStart() const { return m_trimStart; }
    double trimEnd() const { return m_trimEnd; }
    int exportFps() const { return m_exportFps; }
    ExportQuality exportQuality() const { return m_exportQuality; }
    // Maximum output size in megabytes (1 MB = 1,000,000 bytes): 0 = no limit, else 1-1000.
    // While set, export uses a two-pass fit-to-size encode and ignores the quality preset.
    int exportMaxSizeMb() const { return m_exportMaxSizeMb; }
    // Output scale in percent: 100, 75 or 50.
    int exportScale() const { return m_exportScale; }
    // Size of the file published by the latest successful export; 0 after a failure.
    qint64 lastExportBytes() const { return m_lastExportBytes; }
    qint64 elapsedMs() const { return m_elapsed.isValid() ? m_elapsed.elapsed() : 0; }
    // Logical desktop rectangle being recorded; empty unless selecting has been accepted.
    QRect captureRegion() const { return m_captureRegion; }
    RegionSelection *regionSelection() { return &m_regionSelection; }
    bool configureCaptureFormat();
    bool recordSyntheticClip();
    // Deletes scratch captures left by an earlier process. Call only while
    // holding the single-instance lock; returns the number of files removed.
    static int purgeStaleCaptures();

    Q_INVOKABLE void startCapture();
    Q_INVOKABLE void stopCapture();
    Q_INVOKABLE void load(const QUrl &url);
    // Drops the current clip, deleting it when it is a Klap capture.
    Q_INVOKABLE void discard();
    Q_INVOKABLE void setDuration(double milliseconds);
    Q_INVOKABLE void setTrim(double startMs, double endMs);
    Q_INVOKABLE void setExportFps(int fps);
    // Global preferences, persisted at once; ignored while busy or for invalid values.
    void setExportQuality(ExportQuality quality);
    void setExportMaxSizeMb(int megabytes);
    void setExportScale(int percent);
    Q_INVOKABLE void exportClip(const QUrl &destination, double startMs,
                               double endMs, int fps, bool clipboard);
    Q_INVOKABLE void cancelExport();

signals:
    void stateChanged();
    void statusChanged();
    void sourceChanged();
    void unsavedChanged();
    void diagnosticsChanged();
    void exportFolderChanged();
    void exportProgressChanged();
    void elapsedChanged();
    void captureRegionChanged();
    void selectionChanged();
    void exportSettingsChanged();
    void lastExportBytesChanged();
    void exportFinished(bool success, const QString &path);
    void captureFinished(const QString &path);

private:
    void setState(State state, const QString &status);
    void setStatus(const QString &status);
    void setUnsaved(bool unsaved);
    void setLastExportBytes(qint64 bytes);
    void setCaptureRegion(const QRect &region);
    void note(const QString &message);
    void feedRecorder();
    bool prepareCapture(const QString &prefix = {});
    void assignSource(const QString &path, bool owned);
    void removeOwnedFile(const QString &path);
    State restingState() const;

    QString m_storage;
    QString m_captureRoot;
    ExportJob m_exportJob;
    DesktopCapture m_screen;
    RegionSelection m_regionSelection;
    CaptureWriter m_writer;
    QVideoSink m_sink;
    QVideoFrame m_latestFrame;
    QTimer m_selectionTimeout;
    QTimer m_captureDelay;
    QTimer m_testTimer;
    QTimer m_frameTimer;
    QTimer m_displayTimer;
    QElapsedTimer m_elapsed;
    QUrl m_source;
    QRect m_captureRegion;
    // Non-empty while a window (not a region) is being captured.
    QByteArray m_captureWindowUuid;
    bool m_windowStreamEnded = false;
    State m_state = State::Idle;
    QString m_status;
    QString m_diagnostics;
    QString m_capturePath;
    bool m_ownsSource = false;
    bool m_fileExport = false;
    bool m_unsaved = false;
    double m_exportProgress = 0;
    double m_duration = 0;
    double m_trimStart = 0;
    double m_trimEnd = -1;
    int m_exportFps = 30;
    ExportQuality m_exportQuality = ExportQuality::Balanced;
    int m_exportMaxSizeMb = 0;
    int m_exportScale = 100;
    qint64 m_lastExportBytes = 0;
    qint64 m_frames = 0;
    qint64 m_firstPts = -1;
    qint64 m_lastPts = -1;
    qint64 m_lastSlot = -1;
    qint64 m_stopElapsedMs = 0;
};
