#pragma once

#include "windowlist.h"

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QRect>
#include <QPoint>
#include <QPointF>
#include <QList>
#include <QWindow>
#include <QtQml/qqmlregistration.h>

// Selection uses one logical desktop coordinate space, including negative origins.
class RegionSelection : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by the recorder")
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(Mode mode READ mode WRITE setMode NOTIFY changed)
    Q_PROPERTY(bool windowsAvailable READ windowsAvailable NOTIFY changed)
    Q_PROPERTY(QString windowTitle READ windowTitle NOTIFY changed)
    Q_PROPERTY(QRect selection READ selection NOTIFY changed)
    Q_PROPERTY(bool valid READ valid NOTIFY changed)
    Q_PROPERTY(bool dragging READ dragging NOTIFY changed)
public:
    enum class Mode { Region, Window, Screen };
    Q_ENUM(Mode)

    explicit RegionSelection(QObject *parent = nullptr);
    bool active() const { return m_active; }
    Mode mode() const { return m_mode; }
    QRect selection() const { return m_selection; }
    // Window and Screen modes need a clicked (committed) pick, not just a hover preview;
    // Region mode needs a region of at least 16 px.
    bool valid() const
    {
        if (m_mode == Mode::Window)
            return m_committed && !m_selection.isEmpty();
        if (m_mode == Mode::Screen)
            return m_committed && m_selection.width() >= 16 && m_selection.height() >= 16;
        return m_selection.width() >= 16 && m_selection.height() >= 16;
    }
    bool dragging() const { return m_dragging; }
    // Window mode is ignored while window management is unavailable.
    void setMode(Mode mode);
    bool windowsAvailable() const { return m_windows.available(); }
    WindowList *windowList() { return &m_windows; }
    // KWin uuid of the hovered or committed window (Window mode); empty otherwise.
    QByteArray windowUuid() const { return m_windowUuid; }
    QString windowTitle() const { return m_windowTitle; }
    Q_INVOKABLE void begin();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void press(double globalX, double globalY);
    Q_INVOKABLE void move(double globalX, double globalY);
    Q_INVOKABLE void release();
    // Window mode: highlights the topmost window under the point until one is clicked.
    Q_INVOKABLE void hover(double globalX, double globalY);
    Q_INVOKABLE void confirm();
    Q_INVOKABLE void prepareWindow(QWindow *window);
    // Click-through overlay surface for the recording-area indicator.
    Q_INVOKABLE void prepareIndicatorWindow(QWindow *window);
    // Small clickable overlay at a screen-local position (the recording badge).
    Q_INVOKABLE void prepareBadgeWindow(QWindow *window, const QPoint &position);
    // Re-anchors an existing badge window when the recorded area moves.
    Q_INVOKABLE void moveBadgeWindow(QWindow *window, const QPoint &position);
signals:
    void changed();
    void accepted(const QRect &region);
    void cancelled();
private:
    QList<QRect> m_screens;
    QRect m_bounds;
    QRect m_selection;
    QPointF m_anchor;
    bool m_active = false;
    Mode m_mode = Mode::Region;
    bool m_dragging = false;
    bool m_committed = false;
    QByteArray m_windowUuid;
    QString m_windowTitle;
    WindowList m_windows;
    void clearWindow();
    std::optional<WindowInfo> pickWindowAt(const QPoint &point) const;
};
