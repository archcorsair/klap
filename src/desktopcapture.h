#pragma once

#include <QByteArray>
#include <QObject>
#include <QRect>
#include <QVideoFrame>
#include <memory>

// KDE Wayland source. All methods/signals belong to this QObject's thread.
// Construction checks the protocol registry; capture begins only at start().
class DesktopCapture : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(DesktopCapture)

public:
    explicit DesktopCapture(QObject *parent = nullptr);
    ~DesktopCapture() override;

    bool available() const;
    bool initialized() const;
    void start(const QRect &logicalRegion);
    // Streams one window by its KWin uuid; the stream follows the window and
    // closes (reported through error()) when the window goes away.
    void startWindow(const QByteArray &uuid);
    void stop();

signals:
    void availabilityChanged();
    void frameReady(const QVideoFrame &frame);
    void error(const QString &message);

private:
    struct Private;
    std::unique_ptr<Private> d;
};
