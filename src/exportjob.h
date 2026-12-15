#pragma once

#include <QObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QUrl>
#include <memory>

// One export at a time. Owns only its temporary output and published export;
// never changes the source. Every accepted start emits one finished signal.
class ExportJob final : public QObject
{
    Q_OBJECT
public:
    enum class Destination { File, Clipboard };
    // Values match AppController::ExportQuality and the persisted integers.
    enum class Quality { Small = 0, Balanced = 1, High = 2, FitSize = 3 };
    struct Settings {
        Quality quality = Quality::Balanced;
        int targetMb = 10;      // FitSize only (the controller maps a max size to it); 1 MB = 1,000,000 bytes.
        int scalePercent = 100; // 100, 75 or 50.
    };

    // Clipboard copies persist under storageRoot; exports never target captureRoot.
    ExportJob(const QString &storageRoot, const QString &captureRoot, QObject *parent = nullptr);
    ~ExportJob() override;
    void start(const QString &source, const QUrl &destination, double startMs,
               double endMs, int fps, Destination kind, const Settings &settings);
    void cancel();
    bool active() const { return m_active; }

signals:
    // bytes is the size of the published file; 0 on failure.
    void finished(bool success, const QString &path, const QString &status, qint64 bytes);
    void diagnostic(const QString &message);
    // Fraction of the selected interval encoded so far, 0–1.
    void progress(double fraction);

private:
    void finish(bool success, const QString &status, qint64 bytes = 0);
    void launch();
    void cleanup();
    void publishClipboard();

    QString m_storageRoot;
    QString m_captureRoot;
    QByteArray m_progressBuffer;
    double m_durationUs = 0;
    QProcess m_process;
    QString m_destination;
    QString m_partial;
    QString m_error;
    Settings m_settings;
    // Fit-to-size runs two sequential passes in m_process; 0 means single pass.
    std::unique_ptr<QTemporaryDir> m_passDir;
    int m_pass = 0;
    int m_bitrateKbps = 0;
    double m_progressBase = 0;
    double m_progressSpan = 1;
    int m_fps = 30;
    double m_startMs = 0;
    double m_endMs = 0;
    QString m_source;
    Destination m_kind = Destination::File;
    bool m_active = false;
    bool m_cancelled = false;
};
