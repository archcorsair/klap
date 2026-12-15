#pragma once

#include <QIcon>
#include <QMenu>
#include <QObject>
#include <QPointer>
#include <QSystemTrayIcon>
#include <QTimer>

class AppController;
class QAction;

// The desktop shell is executable-only; the recording core needs no QApplication.
class DesktopTray final : public QObject
{
    Q_OBJECT

public:
    DesktopTray(QObject *root, AppController *controller, QObject *parent = nullptr);
    ~DesktopTray() override;

private:
    void invoke(const char *method);
    void updateActions();
    void updateAvailability();

    QPointer<QObject> m_root;
    QPointer<AppController> m_controller;
    QMenu m_menu;
    QSystemTrayIcon m_tray;
    QTimer m_availabilityTimer;
    QTimer m_blinkTimer;
    QIcon m_idleIcon;
    QIcon m_recordingIcon;
    bool m_blinkOn = false;
    QAction *m_status = nullptr;
    QAction *m_new = nullptr;
    QAction *m_stop = nullptr;
    bool m_available = false;
};
