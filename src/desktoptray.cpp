#include "desktoptray.h"
#include "appcontroller.h"

#include <QAction>
#include <QApplication>
#include <QIcon>
#include <QMetaObject>
#include <QPainter>
#include <QPixmap>
#include <QVariant>

namespace {
// Klap's mark: a rounded yellow square with a centre dot (matches the window logo and app icon).
QIcon klapIcon(const QColor &dot)
{
    QIcon icon;
    for (const int size : {16, 22, 24, 32, 48, 64, 128}) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        const qreal unit = size / 128.0;
        painter.setBrush(QColor(QStringLiteral("#ecd789")));
        painter.drawRoundedRect(QRectF(8 * unit, 8 * unit, 112 * unit, 112 * unit), 32 * unit, 32 * unit);
        painter.setBrush(dot);
        painter.drawEllipse(QPointF(64 * unit, 64 * unit), 24 * unit, 24 * unit);
        icon.addPixmap(pixmap);
    }
    return icon;
}
}

DesktopTray::DesktopTray(QObject *root, AppController *controller, QObject *parent)
    : QObject(parent), m_root(root), m_controller(controller)
{
    m_status = m_menu.addAction(tr("Klap"));
    m_status->setEnabled(false);
    m_menu.addSeparator();
    auto *controls = m_menu.addAction(tr("Show capture controls"));
    connect(controls, &QAction::triggered, this, [this] { invoke("showCapture"); });
    m_new = m_menu.addAction(tr("New recording…"));
    connect(m_new, &QAction::triggered, this, [this] { invoke("requestNewRecording"); });
    m_stop = m_menu.addAction(tr("Stop recording"));
    connect(m_stop, &QAction::triggered, this, [this] { invoke("stopRecording"); });
    m_menu.addSeparator();
    auto *quit = m_menu.addAction(tr("Quit Klap"));
    connect(quit, &QAction::triggered, this, [this] { invoke("requestQuit"); });

    m_idleIcon = klapIcon(QColor(QStringLiteral("#302a17")));
    m_recordingIcon = klapIcon(QColor(QStringLiteral("#e5484d")));
    // While recording, the centre dot blinks between red and its idle colour.
    m_blinkTimer.setInterval(600);
    connect(&m_blinkTimer, &QTimer::timeout, this, [this] {
        m_blinkOn = !m_blinkOn;
        m_tray.setIcon(m_blinkOn ? m_recordingIcon : m_idleIcon);
    });
    m_tray.setContextMenu(&m_menu);
    connect(&m_tray, &QSystemTrayIcon::activated, this, [this](auto reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
            invoke("showCapture");
    });
    connect(qApp, &QCoreApplication::aboutToQuit, &m_tray, &QSystemTrayIcon::hide);
    if (m_controller) {
        connect(m_controller, &AppController::stateChanged, this, &DesktopTray::updateActions);
        connect(m_controller, &AppController::elapsedChanged, this, &DesktopTray::updateActions);
    }
    connect(&m_menu, &QMenu::aboutToShow, this, &DesktopTray::updateActions);
    connect(&m_availabilityTimer, &QTimer::timeout, this, &DesktopTray::updateAvailability);
    m_availabilityTimer.start(2000);
    updateActions();
    updateAvailability();
}

DesktopTray::~DesktopTray()
{
    m_tray.hide();
    m_tray.setContextMenu(nullptr);
}

void DesktopTray::invoke(const char *method)
{
    if (m_root)
        QMetaObject::invokeMethod(m_root, method);
}

void DesktopTray::updateActions()
{
    using State = AppController::State;
    const auto state = m_controller ? m_controller->state() : State::Idle;
    const bool selecting = state == State::Selecting;
    const bool recording = state == State::Recording;
    if (recording && !m_blinkTimer.isActive()) {
        m_blinkOn = true;
        m_tray.setIcon(m_recordingIcon);
        m_blinkTimer.start();
    } else if (!recording && (m_blinkTimer.isActive() || m_tray.icon().isNull())) {
        m_blinkTimer.stop();
        m_blinkOn = false;
        m_tray.setIcon(m_idleIcon);
    }
    m_new->setEnabled(m_controller && !m_controller->busy());
    m_stop->setEnabled(selecting || recording);
    m_stop->setText(selecting ? tr("Cancel selection") : tr("Stop recording"));
    QString status = tr("Ready to record");
    if (recording) {
        const auto seconds = m_controller->elapsedMs() / 1000;
        status = tr("Recording · %1:%2")
                     .arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0'));
    } else if (selecting) {
        status = tr("Selecting screen or region…");
    } else if (state == State::Finalizing) {
        status = tr("Finishing recording…");
    } else if (state == State::Exporting) {
        status = tr("Exporting…");
    }
    m_status->setText(status);
    m_tray.setToolTip(status);
}

void DesktopTray::updateAvailability()
{
    const bool available = QSystemTrayIcon::isSystemTrayAvailable();
    const bool lostTray = m_available && !available;
    m_available = available;
    if (m_root)
        m_root->setProperty("trayAvailable", available);
    qApp->setQuitOnLastWindowClosed(!available);
    m_tray.setVisible(available);
    if (lostTray)
        invoke("showCapture");
}
