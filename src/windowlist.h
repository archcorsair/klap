#pragma once

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QPoint>
#include <QRect>
#include <QString>
#include <memory>
#include <optional>

struct WindowInfo
{
    QByteArray uuid;  // KWin window uuid, as expected by zkde_screencast stream_window
    QRect geometry;   // global logical coordinates
    QString title;
    QString appId;
    bool operator==(const WindowInfo &) const = default;
};

// Enumerates the user's pickable top-level windows through KDE's
// org_kde_plasma_window_management protocol. Only functional on the Wayland
// platform in a KWin session that authorizes the interface (see the desktop
// entry's X-KDE-Wayland-Interfaces); elsewhere available() stays false.
class WindowList : public QObject
{
    Q_OBJECT
public:
    explicit WindowList(QObject *parent = nullptr);
    ~WindowList() override;

    // Window management is bound (or test windows are set).
    bool available() const;
    // Pickable windows, topmost first.
    QList<WindowInfo> windows() const;
    // Topmost pickable window containing the point.
    std::optional<WindowInfo> windowAt(const QPoint &globalLogical) const;
    // Any tracked window by uuid, pickable or not.
    std::optional<WindowInfo> window(const QByteArray &uuid) const;
    // Offscreen tests: replaces live data and makes available() true.
    void setTestWindows(const QList<WindowInfo> &windowsTopmostFirst);

signals:
    void availabilityChanged();
    void windowsChanged();
    void windowGeometryChanged(const QByteArray &uuid, const QRect &geometry);
    void windowRemoved(const QByteArray &uuid);

private:
    struct Private;
    std::unique_ptr<Private> d;
};
