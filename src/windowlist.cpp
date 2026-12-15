#include "windowlist.h"

#include <KWayland/Client/connection_thread.h>
#include <KWayland/Client/plasmavirtualdesktop.h>
#include <KWayland/Client/plasmawindowmanagement.h>
#include <KWayland/Client/registry.h>
#include <QGuiApplication>
#include <QHash>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <algorithm>

using namespace KWayland::Client;

struct WindowList::Private
{
    explicit Private(WindowList *owner) : q(owner) {}

    WindowList *const q;
    QPointer<ConnectionThread> connection;
    Registry *registry = nullptr;
    PlasmaWindowManagement *management = nullptr;
    PlasmaVirtualDesktopManagement *desktopManagement = nullptr;
    QHash<QByteArray, QPointer<PlasmaWindow>> tracked;
    QSet<QString> activeDesktops;
    QList<WindowInfo> testWindows;
    bool testMode = false;
    bool changePending = false;
    bool wasAvailable = false;
    bool closing = false;

    bool available() const { return testMode || management; }

    void init()
    {
        if (QGuiApplication::platformName() != QLatin1String("wayland"))
            return;
        connection = ConnectionThread::fromApplication(q);
        if (!connection)
            return;
        registry = new Registry(q);
        registry->create(connection);
        QObject::connect(registry, &Registry::plasmaWindowManagementAnnounced, q,
                         [this](quint32 name, quint32 version) { bindManagement(name, version); });
        QObject::connect(registry, &Registry::plasmaVirtualDesktopManagementAnnounced, q,
                         [this](quint32 name, quint32 version) { bindDesktops(name, version); });
        registry->setup();
    }

    void bindManagement(quint32 name, quint32 version)
    {
        if (management)
            return;
        management = registry->createPlasmaWindowManagement(name, version, q);
        QObject::connect(management, &PlasmaWindowManagement::windowCreated, q,
                         [this](PlasmaWindow *window) { track(window); });
        QObject::connect(management, &PlasmaWindowManagement::stackingOrderUuidsChanged, q,
                         [this] { scheduleChange(); });
        QObject::connect(management, &PlasmaWindowManagement::interfaceAboutToBeReleased, q,
                         [this] { releaseManagement(); });
        QObject::connect(management, &PlasmaWindowManagement::interfaceAboutToBeDestroyed, q,
                         [this] { releaseManagement(); });
        for (auto *window : management->windows())
            track(window);
        scheduleChange();
        updateAvailability();
    }

    void releaseManagement()
    {
        if (!management)
            return;
        management = nullptr;
        tracked.clear();
        scheduleChange();
        updateAvailability();
    }

    void bindDesktops(quint32 name, quint32 version)
    {
        if (desktopManagement)
            return;
        desktopManagement = registry->createPlasmaVirtualDesktopManagement(name, version, q);
        QObject::connect(desktopManagement, &PlasmaVirtualDesktopManagement::desktopCreated, q,
                         [this](const QString &id, quint32) { trackDesktop(id); });
        QObject::connect(desktopManagement, &PlasmaVirtualDesktopManagement::desktopRemoved, q,
                         [this](const QString &id) {
                             activeDesktops.remove(id);
                             scheduleChange();
                         });
        QObject::connect(desktopManagement, &PlasmaVirtualDesktopManagement::done, q,
                         [this] { scheduleChange(); });
        QObject::connect(desktopManagement, &PlasmaVirtualDesktopManagement::removed, q, [this] {
            desktopManagement = nullptr;
            activeDesktops.clear();
            scheduleChange();
        });
        for (auto *desktop : desktopManagement->desktops())
            trackDesktop(desktop->id());
    }

    void trackDesktop(const QString &id)
    {
        auto *desktop = desktopManagement->getVirtualDesktop(id);
        if (!desktop)
            return;
        if (desktop->isActive())
            activeDesktops.insert(id);
        QObject::connect(desktop, &PlasmaVirtualDesktop::activated, q, [this, id] {
            activeDesktops.insert(id);
            scheduleChange();
        });
        QObject::connect(desktop, &PlasmaVirtualDesktop::deactivated, q, [this, id] {
            activeDesktops.remove(id);
            scheduleChange();
        });
        scheduleChange();
    }

    void track(PlasmaWindow *window)
    {
        const QByteArray uuid = window->uuid();
        if (uuid.isEmpty() || tracked.value(uuid) == window)
            return;
        tracked.insert(uuid, window);
        const auto changed = [this] { scheduleChange(); };
        QObject::connect(window, &PlasmaWindow::titleChanged, q, changed);
        QObject::connect(window, &PlasmaWindow::appIdChanged, q, changed);
        QObject::connect(window, &PlasmaWindow::minimizedChanged, q, changed);
        QObject::connect(window, &PlasmaWindow::skipTaskbarChanged, q, changed);
        QObject::connect(window, &PlasmaWindow::onAllDesktopsChanged, q, changed);
        QObject::connect(window, &PlasmaWindow::plasmaVirtualDesktopEntered, q, changed);
        QObject::connect(window, &PlasmaWindow::plasmaVirtualDesktopLeft, q, changed);
        QObject::connect(window, &PlasmaWindow::geometryChanged, q, [this, window, uuid] {
            emit q->windowGeometryChanged(uuid, window->geometry());
            scheduleChange();
        });
        QObject::connect(window, &PlasmaWindow::unmapped, q, [this, uuid] { remove(uuid); });
        QObject::connect(window, &QObject::destroyed, q, [this, uuid] { remove(uuid); });
        scheduleChange();
    }

    void remove(const QByteArray &uuid)
    {
        if (closing || !tracked.remove(uuid))
            return;
        emit q->windowRemoved(uuid);
        scheduleChange();
    }

    // Coalesces bursts (a window's initial property events, stacking changes).
    void scheduleChange()
    {
        if (closing || changePending)
            return;
        changePending = true;
        QTimer::singleShot(0, q, [this] {
            changePending = false;
            if (closing)
                return;
            emit q->windowsChanged();
        });
    }

    void updateAvailability()
    {
        const bool now = available();
        if (now == wasAvailable)
            return;
        wasAvailable = now;
        emit q->availabilityChanged();
    }

    static WindowInfo infoFor(const PlasmaWindow *window)
    {
        return {window->uuid(), window->geometry(), window->title(), window->appId()};
    }

    bool onCurrentDesktop(const PlasmaWindow *window) const
    {
        // Without desktop information (no management, or no active desktop
        // announced yet) there is nothing to filter on.
        if (!desktopManagement || activeDesktops.isEmpty() || window->isOnAllDesktops())
            return true;
        const auto ids = window->plasmaVirtualDesktops();
        return std::any_of(ids.cbegin(), ids.cend(),
                           [this](const QString &id) { return activeDesktops.contains(id); });
    }

    static bool pickable(const PlasmaWindow *window)
    {
        return !window->geometry().isEmpty() && !window->isMinimized() && !window->skipTaskbar();
    }

    QList<WindowInfo> pickableWindows() const
    {
        if (testMode)
            return testWindows;
        if (!management)
            return {};
        // KWin sends Workspace::stackingOrder() verbatim, which is ordered
        // bottom to top (last entry is the topmost window; confirmed on Plasma 6.7
        // where the active window was the last entry); reverse it to get
        // topmost first. Windows missing from the list go last.
        const auto stacking = management->stackingOrderUuids();
        QHash<QByteArray, int> rank;
        for (int i = 0; i < stacking.size(); ++i)
            rank.insert(stacking.at(i), int(stacking.size()) - 1 - i);
        QList<std::pair<int, WindowInfo>> ordered;
        for (auto it = tracked.cbegin(); it != tracked.cend(); ++it) {
            const PlasmaWindow *window = it.value();
            if (!window || !pickable(window) || !onCurrentDesktop(window))
                continue;
            ordered.append({rank.value(it.key(), int(stacking.size())), infoFor(window)});
        }
        std::stable_sort(ordered.begin(), ordered.end(), [](const auto &a, const auto &b) {
            return a.first != b.first ? a.first < b.first : a.second.uuid < b.second.uuid;
        });
        QList<WindowInfo> result;
        result.reserve(ordered.size());
        for (const auto &entry : ordered)
            result.append(entry.second);
        return result;
    }
};

WindowList::WindowList(QObject *parent) : QObject(parent), d(std::make_unique<Private>(this))
{
    // Defer so the platform connection exists and construction stays cheap.
    QTimer::singleShot(0, this, [this] { d->init(); });
}

WindowList::~WindowList()
{
    // Children outlive d otherwise and would signal into a destroyed Private.
    d->closing = true;
    qDeleteAll(findChildren<QObject *>(Qt::FindDirectChildrenOnly));
}

bool WindowList::available() const { return d->available(); }

QList<WindowInfo> WindowList::windows() const { return d->pickableWindows(); }

std::optional<WindowInfo> WindowList::windowAt(const QPoint &globalLogical) const
{
    for (const auto &window : d->pickableWindows()) {
        if (window.geometry.contains(globalLogical))
            return window;
    }
    return std::nullopt;
}

std::optional<WindowInfo> WindowList::window(const QByteArray &uuid) const
{
    if (d->testMode) {
        for (const auto &window : d->testWindows) {
            if (window.uuid == uuid)
                return window;
        }
        return std::nullopt;
    }
    const auto window = d->tracked.value(uuid);
    if (!window)
        return std::nullopt;
    return Private::infoFor(window);
}

void WindowList::setTestWindows(const QList<WindowInfo> &windowsTopmostFirst)
{
    const auto previous = d->testWindows;
    d->testMode = true;
    d->testWindows = windowsTopmostFirst;
    d->updateAvailability();
    for (const auto &old : previous) {
        const bool kept = std::any_of(windowsTopmostFirst.cbegin(), windowsTopmostFirst.cend(),
                                      [&old](const WindowInfo &w) { return w.uuid == old.uuid; });
        if (!kept)
            emit windowRemoved(old.uuid);
    }
    emit windowsChanged();
}
