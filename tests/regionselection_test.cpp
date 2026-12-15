#include "regionselection.h"
#include <QGuiApplication>
#include <QScreen>
#include <QTextStream>
#include <limits>

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    const QRect screen = app.primaryScreen()->geometry();
    const QPoint origin = screen.topLeft();
    RegionSelection selection;
    int accepted = 0;
    int cancelled = 0;
    QRect result;
    QObject::connect(&selection, &RegionSelection::accepted, &app, [&](const QRect &area) {
        ++accepted;
        result = area;
    });
    QObject::connect(&selection, &RegionSelection::cancelled, &app, [&] { ++cancelled; });
    const auto check = [](bool condition, const char *message) {
        if (!condition)
            QTextStream(stderr) << "FAIL: " << message << '\n';
        return condition;
    };
    {
        RegionSelection bare;
        bare.setMode(RegionSelection::Mode::Window);
        if (!check(!bare.windowsAvailable() && bare.mode() == RegionSelection::Mode::Region,
                   "window mode is ignored without window management")) return 1;
    }
    selection.begin();
    selection.press(origin.x() + 200, origin.y() + 200);
    selection.move(origin.x() + 50, origin.y() + 50);
    selection.confirm();
    if (!check(accepted == 0 && selection.active(), "dragging cannot commit capture")) return 1;
    selection.release();
    selection.confirm();
    if (!check(accepted == 1 && !selection.active() && result == QRect(origin + QPoint(50, 50), QSize(150, 150)),
               "reverse drag commits exact global logical rectangle")) return 1;
    selection.begin();
    selection.press(origin.x() + 20, origin.y() + 20);
    selection.move(origin.x() + 25, origin.y() + 25);
    selection.release();
    selection.confirm();
    if (!check(!selection.valid() && accepted == 1 && selection.active(), "tiny selection cannot commit")) return 1;
    selection.press(origin.x() + 20, origin.y() + 20);
    selection.move(origin.x() + 100, origin.y() + 100);
    selection.cancel();
    if (!check(cancelled == 1 && !selection.active() && !selection.valid() && accepted == 1,
               "cancel clears pending region without capture")) return 1;
    selection.begin();
    selection.press(std::numeric_limits<double>::infinity(), 0);
    if (!check(!selection.dragging(), "invalid input cannot start selection")) return 1;
    selection.press(origin.x() + 20, origin.y() + 20);
    selection.move(screen.right() + 1000, screen.bottom() + 1000);
    selection.release();
    if (!check(screen.contains(selection.selection()) && selection.selection().bottomRight() == screen.bottomRight(),
               "drag is constrained to desktop bounds")) return 1;
    selection.setMode(RegionSelection::Mode::Screen);
    if (!check(!selection.valid(), "switching mode clears old region")) return 1;
    // Screen mode previews the monitor under the pointer; only a click arms Record.
    selection.hover(screen.center().x(), screen.center().y());
    if (!check(selection.selection() == screen && !selection.valid(),
               "screen hover previews the monitor without enabling Record")) return 1;
    selection.hover(screen.right() + 5000, screen.center().y());
    if (!check(selection.selection().isEmpty(), "screen hover off every monitor clears the preview")) return 1;
    selection.press(screen.center().x(), screen.center().y());
    if (!check(selection.selection() == screen && selection.valid(), "clicking a screen commits it")) return 1;
    selection.hover(screen.right() + 5000, screen.center().y());
    if (!check(selection.selection() == screen && selection.valid(), "hover leaves a clicked screen alone")) return 1;
    selection.release();
    selection.confirm();
    if (!check(accepted == 2 && result == screen && !selection.active(), "screen mode commits complete monitor")) return 1;
    // Window mode over fake windows: a Klap window on top of two overlapping ones.
    if (!check(screen.width() >= 800 && screen.height() >= 600, "offscreen screen is large enough")) return 1;
    const WindowInfo klap{"klap", QRect(origin + QPoint(100, 100), QSize(500, 400)), "Klap", "com.archcorsair.klap"};
    const WindowInfo top{"top", QRect(origin + QPoint(200, 150), QSize(300, 200)), "Top window", "app.top"};
    const WindowInfo under{"under", QRect(origin + QPoint(50, 50), QSize(400, 400)), "Under window", "app.under"};
    const QPoint inTop = origin + QPoint(300, 200);     // top, under and klap overlap here
    const QPoint inUnder = origin + QPoint(60, 60);     // only under
    const QPoint inKlap = origin + QPoint(550, 450);    // only the Klap window
    const QPoint nowhere = origin + QPoint(700, 560);
    const auto hover = [&](QPoint p) { selection.hover(p.x(), p.y()); };
    const auto press = [&](QPoint p) { selection.press(p.x(), p.y()); };
    selection.windowList()->setTestWindows({klap, top, under});
    if (!check(selection.windowsAvailable(), "test windows make window mode available")) return 1;
    selection.setMode(RegionSelection::Mode::Window);
    if (!check(selection.mode() == RegionSelection::Mode::Window, "window mode is accepted")) return 1;
    selection.begin();
    hover(inTop);
    if (!check(selection.selection() == top.geometry && selection.windowUuid() == "top"
                   && selection.windowTitle() == "Top window" && !selection.valid() && !selection.dragging(),
               "hover highlights the topmost window and skips Klap's own")) return 1;
    hover(inUnder);
    if (!check(selection.selection() == under.geometry && selection.windowUuid() == "under",
               "hover follows the pointer to a lower window")) return 1;
    hover(inKlap);
    if (!check(selection.selection().isEmpty() && selection.windowUuid().isEmpty(),
               "Klap's own window is never highlighted")) return 1;
    hover(nowhere);
    if (!check(selection.selection().isEmpty() && selection.windowUuid().isEmpty() && !selection.valid(),
               "hover over nothing is empty")) return 1;
    selection.confirm();
    if (!check(accepted == 2 && selection.active(), "an uncommitted hover cannot be confirmed")) return 1;
    press(inTop);
    if (!check(selection.valid() && selection.selection() == top.geometry && selection.windowUuid() == "top"
                   && !selection.dragging(),
               "press commits the window under the pointer")) return 1;
    hover(inUnder);
    selection.move(inUnder.x(), inUnder.y());
    selection.release();
    if (!check(selection.valid() && selection.selection() == top.geometry && selection.windowUuid() == "top",
               "hover, move and release leave a committed window alone")) return 1;
    press(inKlap);
    if (!check(!selection.valid() && selection.selection().isEmpty() && selection.windowUuid().isEmpty(),
               "pressing where no window is clears the commit")) return 1;
    hover(inUnder);
    if (!check(selection.selection() == under.geometry && !selection.valid(), "hover resumes after the commit clears")) return 1;
    press(inUnder);
    press(inTop);
    if (!check(selection.valid() && selection.windowUuid() == "top", "a later press commits a different window")) return 1;
    selection.confirm();
    if (!check(accepted == 3 && result == top.geometry && selection.windowUuid() == "top" && !selection.active(),
               "confirm accepts the window geometry and reports its uuid")) return 1;
    selection.begin();
    press(inUnder);
    selection.windowList()->setTestWindows({klap, top});
    if (!check(!selection.valid() && selection.selection().isEmpty() && selection.windowUuid().isEmpty()
                   && selection.active(),
               "closing the committed window clears the selection")) return 1;
    press(inTop);
    selection.setMode(RegionSelection::Mode::Region);
    if (!check(!selection.valid() && selection.windowUuid().isEmpty() && selection.selection().isEmpty(),
               "leaving window mode clears the window selection")) return 1;
    // Titles from other apps are flattened to one line and bounded in length.
    selection.begin();
    selection.setMode(RegionSelection::Mode::Window);
    const QString hostile = QStringLiteral("Line one\nline\ttwo   ") + QString(50000, QChar(u'x'));
    selection.windowList()->setTestWindows({{"hostile", top.geometry, hostile, QStringLiteral("app.hostile")}});
    selection.hover(inTop.x(), inTop.y());
    const QString shown = selection.windowTitle();
    if (!check(shown.startsWith(QStringLiteral("Line one line two x")) && shown.size() <= 201
                   && !shown.contains(u'\n') && !shown.contains(u'\t') && shown.endsWith(QChar(0x2026)),
               "window titles are single-line and capped at 200 characters")) return 1;
    selection.cancel();
    QTextStream(stdout) << "PASS: region drag, window and screen selection, bounds, invalid input, confirmation and cancellation\n";
    return 0;
}
