#include "windowlist.h"

#include <QGuiApplication>
#include <iostream>

namespace {
int failures = 0;
void check(bool condition, const char *name)
{
    if (!condition) {
        std::cerr << "FAIL " << name << '\n';
        ++failures;
    }
}
}

int main(int argc, char **argv)
{
    // Every invocation is headless, including direct execution outside CTest.
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);

    WindowList list;
    int availability = 0;
    int changes = 0;
    QObject::connect(&list, &WindowList::availabilityChanged, &app, [&] { ++availability; });
    QObject::connect(&list, &WindowList::windowsChanged, &app, [&] { ++changes; });
    app.processEvents();
    check(!list.available(), "unavailable offscreen before test windows");
    check(list.windows().isEmpty(), "no windows offscreen");
    check(!list.windowAt({10, 10}).has_value(), "no window hit offscreen");

    const WindowInfo top{"top", QRect(100, 100, 200, 200), QStringLiteral("Top"), QStringLiteral("app.top")};
    const WindowInfo low{"low", QRect(0, 0, 250, 250), QStringLiteral("Low"), QStringLiteral("app.low")};
    list.setTestWindows({top, low});
    check(list.available(), "available after test windows");
    check(availability == 1, "availabilityChanged emitted once");
    check(changes == 1, "windowsChanged emitted");
    list.setTestWindows({top, low});
    check(availability == 1, "availabilityChanged not repeated");
    check(changes == 2, "windowsChanged emitted per replacement");

    const auto windows = list.windows();
    check(windows.size() == 2 && windows.at(0) == top && windows.at(1) == low, "windows topmost first");

    const auto overlap = list.windowAt({150, 150});
    check(overlap && overlap->uuid == "top", "topmost wins where windows overlap");
    const auto lowerOnly = list.windowAt({10, 10});
    check(lowerOnly && lowerOnly->uuid == "low", "lower window where only it covers");
    check(!list.windowAt({400, 400}).has_value(), "nothing outside all windows");
    check(!list.windowAt({300, 300}).has_value(), "right/bottom edges are exclusive");

    const auto found = list.window("low");
    check(found && *found == low, "lookup by uuid");
    check(!list.window("missing").has_value(), "unknown uuid not found");

    list.setTestWindows({});
    check(list.available(), "still available with an empty test list");
    check(list.windows().isEmpty() && !list.windowAt({150, 150}).has_value(), "empty replacement clears windows");
    return failures ? 1 : 0;
}
