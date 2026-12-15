#include "regionselection.h"

#include <QGuiApplication>
#include <QScreen>
#include <LayerShellQt/Window>
#include <algorithm>
#include <cmath>

namespace {
// Window titles come from other applications: show them on one line and bounded, so a
// hostile or buggy title can't make the selector lay out megabytes of text.
QString displayTitle(const QString &title)
{
    constexpr int MaximumLength = 200;
    QString line = title.left(MaximumLength * 4).simplified();
    if (line.size() > MaximumLength)
        line = line.left(MaximumLength).trimmed() + QChar(0x2026);
    return line;
}
}

RegionSelection::RegionSelection(QObject *parent) : QObject(parent)
{
    if (auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        connect(app, &QGuiApplication::screenAdded, this, &RegionSelection::cancel);
        connect(app, &QGuiApplication::screenRemoved, this, &RegionSelection::cancel);
    }
    connect(&m_windows, &WindowList::windowsChanged, this, &RegionSelection::changed);
    connect(&m_windows, &WindowList::availabilityChanged, this, [this] {
        if (m_mode == Mode::Window && !m_windows.available())
            setMode(Mode::Region);
        else
            emit changed();
    });
    connect(&m_windows, &WindowList::windowGeometryChanged, this,
            [this](const QByteArray &uuid, const QRect &geometry) {
        if (m_mode != Mode::Window || m_windowUuid.isEmpty() || uuid != m_windowUuid
            || m_selection == geometry)
            return;
        m_selection = geometry;
        emit changed();
    });
    connect(&m_windows, &WindowList::windowRemoved, this, [this](const QByteArray &uuid) {
        if (m_mode != Mode::Window || m_windowUuid.isEmpty() || uuid != m_windowUuid)
            return;
        clearWindow();
        m_selection = {};
        emit changed();
    });
}

void RegionSelection::clearWindow()
{
    m_committed = false;
    m_windowUuid.clear();
    m_windowTitle.clear();
}

std::optional<WindowInfo> RegionSelection::pickWindowAt(const QPoint &point) const
{
    static const QString klapAppId = QStringLiteral("com.archcorsair.klap");
    for (const auto &window : m_windows.windows()) {
        if (window.appId != klapAppId && window.geometry.contains(point))
            return window;
    }
    return std::nullopt;
}

void RegionSelection::prepareWindow(QWindow *window)
{
    if (!window || QGuiApplication::platformName() != QStringLiteral("wayland"))
        return;
    auto *layer = LayerShellQt::Window::get(window);
    layer->setScope(QStringLiteral("klap-selector"));
    layer->setScreen(window->screen());
    layer->setLayer(LayerShellQt::Window::LayerOverlay);
    layer->setAnchors(LayerShellQt::Window::Anchors{LayerShellQt::Window::AnchorTop} | LayerShellQt::Window::AnchorBottom
                      | LayerShellQt::Window::AnchorLeft | LayerShellQt::Window::AnchorRight);
    layer->setExclusiveZone(-1);
    layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityExclusive);
}

void RegionSelection::prepareIndicatorWindow(QWindow *window)
{
    if (!window)
        return;
    window->setFlag(Qt::WindowTransparentForInput);
    if (QGuiApplication::platformName() != QStringLiteral("wayland"))
        return;
    auto *layer = LayerShellQt::Window::get(window);
    layer->setScope(QStringLiteral("klap-recording-frame"));
    layer->setScreen(window->screen());
    layer->setLayer(LayerShellQt::Window::LayerOverlay);
    layer->setAnchors(LayerShellQt::Window::Anchors{LayerShellQt::Window::AnchorTop} | LayerShellQt::Window::AnchorBottom
                      | LayerShellQt::Window::AnchorLeft | LayerShellQt::Window::AnchorRight);
    layer->setExclusiveZone(-1);
    layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
}

void RegionSelection::prepareBadgeWindow(QWindow *window, const QPoint &position)
{
    if (!window || QGuiApplication::platformName() != QStringLiteral("wayland"))
        return;
    auto *layer = LayerShellQt::Window::get(window);
    layer->setScope(QStringLiteral("klap-recording-badge"));
    layer->setScreen(window->screen());
    layer->setLayer(LayerShellQt::Window::LayerOverlay);
    layer->setAnchors(LayerShellQt::Window::Anchors{LayerShellQt::Window::AnchorTop} | LayerShellQt::Window::AnchorLeft);
    // Ignore panels so the margins are measured from the screen edge, like the frame.
    layer->setExclusiveZone(-1);
    layer->setMargins(QMargins(position.x(), position.y(), 0, 0));
    layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
}

void RegionSelection::moveBadgeWindow(QWindow *window, const QPoint &position)
{
    if (!window || QGuiApplication::platformName() != QStringLiteral("wayland"))
        return;
    LayerShellQt::Window::get(window)->setMargins(QMargins(position.x(), position.y(), 0, 0));
}

void RegionSelection::begin()
{
    if (m_active)
        return;
    m_screens.clear();
    m_bounds = {};
    for (auto *screen : QGuiApplication::screens()) {
        connect(screen, &QScreen::geometryChanged, this, &RegionSelection::cancel, Qt::UniqueConnection);
        m_screens.append(screen->geometry());
        m_bounds = m_bounds.united(screen->geometry());
    }
    m_selection = {};
    m_dragging = false;
    clearWindow();
    m_active = !m_screens.isEmpty();
    emit changed();
    if (!m_active)
        emit cancelled();
}

void RegionSelection::setMode(Mode mode)
{
    if (m_mode == mode || (mode == Mode::Window && !m_windows.available()))
        return;
    m_mode = mode;
    m_selection = {};
    m_dragging = false;
    clearWindow();
    emit changed();
}

void RegionSelection::hover(double globalX, double globalY)
{
    if (!m_active || m_mode == Mode::Region || m_committed
        || !std::isfinite(globalX) || !std::isfinite(globalY))
        return;
    const QPoint point(int(std::floor(globalX)), int(std::floor(globalY)));
    if (m_mode == Mode::Screen) {
        // Preview the monitor under the pointer; a click commits it.
        const auto screen = std::find_if(m_screens.cbegin(), m_screens.cend(),
                                        [&point](const QRect &area) { return area.contains(point); });
        const QRect area = screen == m_screens.cend() ? QRect{} : *screen;
        if (area == m_selection)
            return;
        m_selection = area;
        emit changed();
        return;
    }
    const auto window = pickWindowAt(point);
    const QRect geometry = window ? window->geometry : QRect{};
    const QByteArray uuid = window ? window->uuid : QByteArray{};
    const QString title = window ? displayTitle(window->title) : QString{};
    if (geometry == m_selection && uuid == m_windowUuid && title == m_windowTitle)
        return;
    m_selection = geometry;
    m_windowUuid = uuid;
    m_windowTitle = title;
    emit changed();
}

void RegionSelection::press(double globalX, double globalY)
{
    if (!m_active || !std::isfinite(globalX) || !std::isfinite(globalY))
        return;
    if (globalX < m_bounds.x() || globalY < m_bounds.y()
        || globalX >= double(m_bounds.x()) + m_bounds.width()
        || globalY >= double(m_bounds.y()) + m_bounds.height())
        return;
    const QPoint point(int(std::floor(globalX)), int(std::floor(globalY)));
    const auto screen = std::find_if(m_screens.cbegin(), m_screens.cend(),
                                    [&point](const QRect &area) { return area.contains(point); });
    if (screen == m_screens.cend())
        return;
    if (m_mode == Mode::Window) {
        const auto window = pickWindowAt(point);
        m_dragging = false;
        m_committed = window.has_value();
        m_selection = window ? window->geometry : QRect{};
        m_windowUuid = window ? window->uuid : QByteArray{};
        m_windowTitle = window ? displayTitle(window->title) : QString{};
        emit changed();
        return;
    }
    m_anchor = QPointF(globalX, globalY);
    m_dragging = m_mode == Mode::Region;
    m_committed = m_mode == Mode::Screen;
    m_selection = m_mode == Mode::Screen ? *screen : QRect{};
    emit changed();
}

void RegionSelection::move(double globalX, double globalY)
{
    if (!m_active || !m_dragging || !std::isfinite(globalX) || !std::isfinite(globalY))
        return;
    const double x = std::clamp(globalX, double(m_bounds.x()), double(m_bounds.x() + m_bounds.width()));
    const double y = std::clamp(globalY, double(m_bounds.y()), double(m_bounds.y() + m_bounds.height()));
    const QRectF area = QRectF(m_anchor, QPointF(x, y)).normalized();
    const int left = int(std::ceil(area.left()));
    const int top = int(std::ceil(area.top()));
    const int right = int(std::floor(area.right()));
    const int bottom = int(std::floor(area.bottom()));
    m_selection = right > left && bottom > top
        ? QRect(left, top, right - left, bottom - top).intersected(m_bounds) : QRect{};
    emit changed();
}

void RegionSelection::release()
{
    if (!m_active || !m_dragging)
        return;
    m_dragging = false;
    if (!valid())
        m_selection = {};
    emit changed();
}

void RegionSelection::cancel()
{
    if (!m_active)
        return;
    m_active = false;
    m_dragging = false;
    m_selection = {};
    clearWindow();
    emit changed();
    emit cancelled();
}

void RegionSelection::confirm()
{
    if (!m_active || m_dragging || !valid())
        return;
    const auto region = m_selection;
    m_active = false;
    emit changed(); // Unmap the selector before the controller starts capture.
    emit accepted(region);
}
