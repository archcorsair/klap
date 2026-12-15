#include "appcontroller.h"
#include "windowlist.h"

#include <QCommandLineParser>
#include <QDateTime>
#include <QGuiApplication>
#include <QHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJSValue>
#include <QKeyEvent>
#include <QMediaMetaData>
#include <QMouseEvent>
#include <QJsonDocument>
#include <QLockFile>
#include <QStandardPaths>
#include <QQmlApplicationEngine>
#include <QQmlProperty>
#include <QQuickWindow>
#include <QQuickItem>
#include <QTest>
#include <QTextStream>
#include <QTimer>
#include <cmath>
#include <utility>

namespace {
void sendPointer(QQuickWindow *window, QEvent::Type type, const QPointF &point)
{
    const auto button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
    const auto buttons = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
    QMouseEvent event(type, point, QPointF(window->mapToGlobal(point.toPoint())), button, buttons, Qt::NoModifier);
    QCoreApplication::sendEvent(window, &event);
}

bool checkTimelinePointer(QObject *root, QObject *trim, AppController *controller,
                          QObject *player, double restoreStart, double restoreEnd)
{
    auto *window = qobject_cast<QQuickWindow *>(root);
    auto *timeline = qobject_cast<QQuickItem *>(trim);
    auto *first = qobject_cast<QQuickItem *>(QQmlProperty(trim, QStringLiteral("first.handle")).read().value<QObject *>());
    auto *second = qobject_cast<QQuickItem *>(QQmlProperty(trim, QStringLiteral("second.handle")).read().value<QObject *>());
    auto *seek = timeline ? timeline->findChild<QQuickItem *>(QStringLiteral("previewPosition")) : nullptr;
    if (!window || !timeline || !first || !second || !seek || !controller)
        return false;
    const double duration = player->property("duration").toDouble();
    controller->setTrim(0, duration);
    const double padding = trim->property("leftPadding").toDouble();
    const double width = trim->property("availableWidth").toDouble();
    const auto drag = [&](QQuickItem *handle, double fraction) {
        const QPointF start = handle->mapToScene(QPointF(handle->width() / 2, handle->height() / 2));
        const QPointF end = timeline->mapToScene(QPointF(padding + handle->width() / 2
            + fraction * (width - handle->width()), timeline->height() / 2));
        sendPointer(window, QEvent::MouseButtonPress, start);
        for (int step = 1; step <= 5; ++step)
            sendPointer(window, QEvent::MouseMove, start + (end - start) * (step / 5.0));
        sendPointer(window, QEvent::MouseButtonRelease, end);
    };
    drag(first, 0.2);
    drag(second, 0.8);
    const double draggedStart = controller->trimStart();
    const double draggedEnd = controller->trimEnd();
    bool valid = std::abs(draggedStart - duration * 0.2) <= 150
        && std::abs(draggedEnd - duration * 0.8) <= 150
        && draggedStart > 0 && draggedEnd < duration;
    const QPointF center = seek->mapToScene(QPointF(seek->width() / 2, seek->height() / 2));
    sendPointer(window, QEvent::MouseButtonPress, center);
    sendPointer(window, QEvent::MouseButtonRelease, center);
    const double seekPosition = player->property("position").toDouble();
    const double soughtStart = controller->trimStart();
    const double soughtEnd = controller->trimEnd();
    valid = valid && std::abs(seekPosition - duration * 0.5) <= 150
        && qFuzzyCompare(soughtStart, draggedStart) && qFuzzyCompare(soughtEnd, draggedEnd);
    controller->setTrim(restoreStart, restoreEnd);
    player->setProperty("position", restoreStart);
    if (!valid)
        QTextStream(stderr) << "Pointer evidence: trim=" << QString::number(draggedStart, 'g', 17)
                            << ',' << QString::number(draggedEnd, 'g', 17)
                            << " after_seek_trim=" << QString::number(soughtStart, 'g', 17)
                            << ',' << QString::number(soughtEnd, 'g', 17)
                            << " seek=" << seekPosition << " duration=" << duration << '\n';
    return valid;
}

// Presses the editor's keyboard shortcuts through Qt's shortcut map and checks their effects.
// Runs nested event loops, so the caller must not be driven by a timer that would re-enter it.
bool checkEditorShortcuts(QObject *root, AppController *controller, QObject *player, QTextStream &out)
{
    QTextStream err(stderr);
    auto *window = qobject_cast<QQuickWindow *>(root);
    auto *preview = root->findChild<QObject *>(QStringLiteral("previewPanel"));
    auto *exportControls = root->findChild<QObject *>(QStringLiteral("exportControls"));
    auto *options = root->findChild<QObject *>(QStringLiteral("exportOptions"));
    auto *popup = root->findChild<QObject *>(QStringLiteral("exportOptionsPopup"));
    auto *fpsControl = root->findChild<QObject *>(QStringLiteral("exportFps"));
    if (!window || !preview || !exportControls || !options || !popup || !fpsControl) {
        err << "FAIL: shortcut test objects are missing\n";
        return false;
    }
    const auto fail = [&err](const QString &message) {
        err << "FAIL: " << message << '\n';
        return false;
    };
    const double duration = player->property("duration").toDouble();
    const auto position = [&] { return player->property("position").toDouble(); };
    const auto playing = [&] { return player->property("playbackState").toInt() == 1; };
    const auto userPaused = [&] { return preview->property("userPaused").toBool(); };
    const auto press = [&](Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        QTest::keyClick(window, key, modifiers);
        QTest::qWait(250);
    };
    const auto describe = [&] {
        return QStringLiteral("position=%1 display=%2 trim=%3..%4 playing=%5 userPaused=%6")
            .arg(position()).arg(preview->property("displayPosition").toDouble())
            .arg(controller->trimStart()).arg(controller->trimEnd()).arg(playing()).arg(userPaused());
    };
    // The earlier prompt was rejected before its window finished opening, which leaves that
    // window up and holding the focus; drop it so the editor receives the key presses.
    for (auto *leftover : QGuiApplication::allWindows()) {
        if (leftover->isVisible() && QByteArrayView(leftover->metaObject()->className()) == "QQuickPopupWindow")
            leftover->hide();
    }
    QTest::qWait(100);
    window->requestActivate();
    if (!QTest::qWaitFor([&] { return window->isActive(); }, 3000))
        return fail(QStringLiteral("the editor window never became active for shortcut presses"));
    controller->setTrim(0, duration);
    QMetaObject::invokeMethod(exportControls, "closeOptions");

    const auto metaRate = player->property("metaData").value<QMediaMetaData>().value(QMediaMetaData::VideoFrameRate).toDouble();
    const double frame = 1000.0 / (metaRate > 0 ? metaRate : 30.0);
    // Home goes to the selection start and pauses for good; Right and Left step one frame.
    press(Qt::Key_Home);
    if (playing() || !userPaused() || std::abs(position()) > 5)
        return fail(QStringLiteral("Home did not pause at the selection start: %1").arg(describe()));
    press(Qt::Key_Right);
    const double afterRight = position();
    if (std::abs(afterRight - frame) > 5 || playing() || !userPaused())
        return fail(QStringLiteral("Right did not step one frame (%1 ms): %2").arg(frame).arg(describe()));
    press(Qt::Key_Left);
    if (std::abs(position()) > 5 || playing() || !userPaused())
        return fail(QStringLiteral("Left did not step one frame back: %1").arg(describe()));
    out << "PASS: Left and Right step one frame (" << frame << " ms), pausing without resuming the loop\n";
    press(Qt::Key_Left);
    if (position() > 5)
        return fail(QStringLiteral("Left stepped before the start of the clip: %1").arg(describe()));
    press(Qt::Key_Right, Qt::ShiftModifier);
    if (std::abs(position() - 1000) > 50 || playing())
        return fail(QStringLiteral("Shift+Right did not step one second: %1").arg(describe()));
    out << "PASS: Shift+Right steps one second\n";

    // I and O mark the selection at the playhead.
    press(Qt::Key_I);
    if (std::abs(controller->trimStart() - position()) > 5 || controller->trimEnd() != duration)
        return fail(QStringLiteral("I did not set the selection start to the playhead: %1").arg(describe()));
    press(Qt::Key_Right, Qt::ShiftModifier);
    press(Qt::Key_O);
    if (std::abs(controller->trimEnd() - position()) > 5 || std::abs(controller->trimEnd() - 2000) > 50)
        return fail(QStringLiteral("O did not set the selection end to the playhead: %1").arg(describe()));
    const double markedStart = controller->trimStart();
    const double markedEnd = controller->trimEnd();
    out << "PASS: I and O set the selection start and end to the playhead\n";
    // A mark that would leave 100 ms or less is ignored.
    press(Qt::Key_Left);
    press(Qt::Key_Left);
    press(Qt::Key_I);
    if (controller->trimStart() != markedStart || controller->trimEnd() != markedEnd)
        return fail(QStringLiteral("I near the end shortened the selection below 100 ms: %1").arg(describe()));
    press(Qt::Key_Home);
    press(Qt::Key_O);
    if (controller->trimStart() != markedStart || controller->trimEnd() != markedEnd)
        return fail(QStringLiteral("O at the start shortened the selection below 100 ms: %1").arg(describe()));
    out << "PASS: I and O that would leave under 100 ms are ignored\n";
    // Home and End jump to the ends of the selection.
    if (std::abs(position() - markedStart) > 5)
        return fail(QStringLiteral("Home did not jump to the selection start: %1").arg(describe()));
    press(Qt::Key_End);
    if (std::abs(position() - markedEnd) > 5 || playing() || !userPaused())
        return fail(QStringLiteral("End did not jump to the selection end: %1").arg(describe()));
    out << "PASS: Home and End jump to the selection start and end\n";
    // Stepping may leave the selection, and I then widens it.
    press(Qt::Key_Home);
    press(Qt::Key_Left, Qt::ShiftModifier);
    if (position() >= markedStart - 500)
        return fail(QStringLiteral("Shift+Left stayed inside the selection: %1").arg(describe()));
    press(Qt::Key_I);
    if (controller->trimStart() >= markedStart - 500 || controller->trimEnd() != markedEnd)
        return fail(QStringLiteral("I outside the selection did not widen it: %1").arg(describe()));
    out << "PASS: stepping leaves the selection and I widens it\n";

    // The export options popover keeps the arrows and the FPS field keeps its text editing.
    QMetaObject::invokeMethod(options, "clicked");
    QTest::qWait(300);
    const double beforePopover = position();
    if (!popup->property("visible").toBool())
        return fail(QStringLiteral("the export options popover did not open"));
    press(Qt::Key_Right);
    if (position() != beforePopover)
        return fail(QStringLiteral("Right moved the playhead while the export options were open"));
    auto *fpsField = fpsControl->property("contentItem").value<QQuickItem *>();
    if (!fpsField)
        return fail(QStringLiteral("the FPS field is missing"));
    fpsField->forceActiveFocus();
    fpsField->setProperty("cursorPosition", fpsField->property("text").toString().size());
    const int cursorEnd = fpsField->property("cursorPosition").toInt();
    press(Qt::Key_Left);
    if (fpsField->property("cursorPosition").toInt() != cursorEnd - 1 || position() != beforePopover)
        return fail(QStringLiteral("Left did not reach the focused FPS field (cursor %1, was %2)")
                        .arg(fpsField->property("cursorPosition").toInt()).arg(cursorEnd));
    press(Qt::Key_C, Qt::ControlModifier);
    if (controller->state() == AppController::State::Exporting || !popup->property("visible").toBool())
        return fail(QStringLiteral("Ctrl+C in the FPS field exported or closed the popover instead of copying text"));
    QMetaObject::invokeMethod(exportControls, "closeOptions");
    QTest::qWait(300);
    out << "PASS: arrows, text editing and Ctrl+C belong to the export options while they are open\n";

    // The cheat sheet opens from Ctrl+/ or ?, shortcuts stand down behind it, and Esc or Close dismisses it.
    const auto dialogNamed = [&] { return root->findChild<QObject *>(QStringLiteral("shortcutsDialog")); };
    const auto closeDialog = [&](bool withEscape) {
        auto *dialog = dialogNamed();
        auto *dialogWindow = dialog ? qobject_cast<QQuickWindow *>(dialog->property("nativeWindow").value<QObject *>()) : nullptr;
        if (withEscape && dialogWindow) {
            // As in a desktop session, the dialog's window holds the focus when Esc arrives.
            dialogWindow->requestActivate();
            (void)QTest::qWaitFor([&] { return QGuiApplication::focusWindow() == dialogWindow && dialogWindow->activeFocusItem(); }, 2000);
            QTest::keyClick(dialogWindow, Qt::Key_Escape);
        } else if (dialog) {
            QMetaObject::invokeMethod(dialog, "close");
        }
        const bool closed = QTest::qWaitFor([&] { return dialogNamed() == nullptr; }, 3000);
        // A desktop returns the focus to the editor; offscreen needs to be told.
        window->requestActivate();
        (void)QTest::qWaitFor([&] { return QGuiApplication::focusWindow() == window; }, 2000);
        return closed;
    };
    press(Qt::Key_Slash, Qt::ControlModifier);
    auto *dialog = dialogNamed();
    if (!dialog || !QTest::qWaitFor([&] { return dialogNamed() && dialogNamed()->property("opened").toBool(); }, 3000))
        return fail(QStringLiteral("Ctrl+/ did not open the keyboard shortcuts dialog"));
    QTest::qWait(300);
    if (const auto shot = qEnvironmentVariable("KLAP_SHORTCUTS_SCREENSHOT"); !shot.isEmpty()) {
        if (auto *dialogWindow = qobject_cast<QQuickWindow *>(dialogNamed()->property("nativeWindow").value<QObject *>()))
            dialogWindow->grabWindow().save(shot);
    }
    const double beforeDialog = position();
    press(Qt::Key_Right);
    press(Qt::Key_I);
    if (position() != beforeDialog || controller->trimStart() >= markedStart - 500)
        return fail(QStringLiteral("shortcuts acted behind the open shortcuts dialog: %1").arg(describe()));
    if (!closeDialog(true))
        return fail(QStringLiteral("Esc did not close the keyboard shortcuts dialog"));
    press(Qt::Key_Question, Qt::ShiftModifier);
    if (!dialogNamed() || !QTest::qWaitFor([&] { return dialogNamed() && dialogNamed()->property("opened").toBool(); }, 3000))
        return fail(QStringLiteral("? did not open the keyboard shortcuts dialog"));
    if (!closeDialog(false))
        return fail(QStringLiteral("closing the keyboard shortcuts dialog failed"));
    QMetaObject::invokeMethod(root->findChild<QObject *>(QStringLiteral("editorOverflowMenu")), "open");
    QTest::qWait(200);
    auto *menuItem = root->findChild<QQuickItem *>(QStringLiteral("menuShortcuts"));
    auto *diagnosticsItem = root->findChild<QQuickItem *>(QStringLiteral("menuDiagnostics"));
    if (!menuItem || !diagnosticsItem || !menuItem->isVisible() || menuItem->y() >= diagnosticsItem->y())
        return fail(QStringLiteral("the menu does not list Keyboard shortcuts above Diagnostics"));
    QMetaObject::invokeMethod(menuItem, "triggered");
    if (!QTest::qWaitFor([&] { return dialogNamed() && dialogNamed()->property("opened").toBool(); }, 3000))
        return fail(QStringLiteral("the menu item did not open the keyboard shortcuts dialog"));
    QMetaObject::invokeMethod(root->findChild<QObject *>(QStringLiteral("editorOverflowMenu")), "close");
    if (!closeDialog(true))
        return fail(QStringLiteral("Esc did not close the dialog opened from the menu"));
    out << "PASS: Ctrl+/ and ? open the shortcuts cheat sheet (also from the menu); shortcuts stand down behind it; Esc closes it\n";

    // Ctrl+C exports to the clipboard and Ctrl+S asks for a file, whatever "To" says.
    int finished = 0;
    bool exportOk = false;
    QString exportPath;
    QMetaObject::Connection connection = QObject::connect(controller, &AppController::exportFinished,
        controller, [&](bool ok, const QString &path) { ++finished; exportOk = ok; exportPath = path; });
    controller->setTrim(0, duration);
    // Exports finish within milliseconds here, so the keys go in without waiting between them.
    QTest::keyClick(window, Qt::Key_C, Qt::ControlModifier);
    const bool exporting = controller->state() == AppController::State::Exporting;
    // Both shortcuts are ignored while an export runs.
    QTest::keyClick(window, Qt::Key_C, Qt::ControlModifier);
    QTest::keyClick(window, Qt::Key_S, Qt::ControlModifier);
    const bool fileRequestedDuringExport = exportControls->property("chooseFile").toBool();
    const bool done = QTest::qWaitFor([&] { return finished > 0; }, 20000);
    QTest::qWait(400);
    QObject::disconnect(connection);
    if (!exporting || !done || !exportOk || finished != 1 || !exportPath.contains(QStringLiteral("/clipboard/"))
        || fileRequestedDuringExport || !preview->property("clipboardExport").toBool())
        return fail(QStringLiteral("Ctrl+C did not run exactly one clipboard export (exporting=%1 done=%2 ok=%3 finished=%4 path=%5)")
                        .arg(exporting).arg(done).arg(exportOk).arg(finished).arg(exportPath));
    // The destination is "Clipboard" by default; Ctrl+S must still choose a file.
    if (exportControls->property("chooseFile").toBool())
        return fail(QStringLiteral("a save dialog was requested during the clipboard export"));
    (void)QTest::qWaitFor([&] { return controller->state() != AppController::State::Exporting; }, 5000);
    press(Qt::Key_S, Qt::ControlModifier);
    const bool choosing = exportControls->property("chooseFile").toBool();
    exportControls->setProperty("chooseFile", false);
    QTest::qWait(300);
    if (!choosing || controller->state() == AppController::State::Exporting)
        return fail(QStringLiteral("Ctrl+S did not open the save dialog flow"));
    out << "PASS: Ctrl+C exports once to the clipboard folder; Ctrl+S opens the save flow; both are ignored while exporting\n";
    controller->setTrim(0, duration);
    return true;
}
}

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QCoreApplication::setApplicationName(QStringLiteral("klap"));
    QCoreApplication::setOrganizationName(QStringLiteral("klap"));
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Isolated Klap regression harness"));
    parser.addHelpOption();
    parser.addOptions({
        {{QStringLiteral("input")}, QStringLiteral("Load an existing recording"), QStringLiteral("path")},
        {{QStringLiteral("export")}, QStringLiteral("Headless export to a new MP4 path"), QStringLiteral("path")},
        {{QStringLiteral("start-ms")}, QStringLiteral("Trim start in milliseconds"), QStringLiteral("ms"), QStringLiteral("0")},
        {{QStringLiteral("end-ms")}, QStringLiteral("Trim end in milliseconds"), QStringLiteral("ms")},
        {{QStringLiteral("fps")}, QStringLiteral("Export FPS"), QStringLiteral("fps"), QStringLiteral("30")},
        {{QStringLiteral("quality")}, QStringLiteral("Export quality: small, balanced, high"), QStringLiteral("name")},
        {{QStringLiteral("max-size-mb")}, QStringLiteral("Maximum output size in megabytes (0 = no limit, 1000 max)"), QStringLiteral("mb")},
        {{QStringLiteral("scale")}, QStringLiteral("Export scale percent: 100, 75 or 50"), QStringLiteral("percent")},
        {{QStringLiteral("smoke-test")}, QStringLiteral("Load QML and exit after two seconds")},
        {{QStringLiteral("preview-test")}, QStringLiteral("Check initial trim, export enablement and selection playback with --input")},
        {{QStringLiteral("shell-test")}, QStringLiteral("Check tray-first startup, safe closing and reachable recording Stop")},
        {{QStringLiteral("ui-export-test")}, QStringLiteral("Export through the editor options and file acceptance handler"), QStringLiteral("path")},
        {{QStringLiteral("ui-screenshot")}, QStringLiteral("Save an isolated fixture preview screenshot"), QStringLiteral("path")},
        {{QStringLiteral("capture-screenshot")}, QStringLiteral("Save an isolated capture-window screenshot"), QStringLiteral("path")},
        {{QStringLiteral("layout-test")}, QStringLiteral("Check that editor controls never obscure video at multiple sizes")},
        {{QStringLiteral("selector-test")}, QStringLiteral("Check custom selector drag and cancellation offscreen without capture")},
        {{QStringLiteral("frame-test")}, QStringLiteral("Check the recording frame and badge Stop button offscreen")},
        {{QStringLiteral("save-preview-edit")}, QStringLiteral("With --preview-test, save --start-ms/--end-ms/--fps after verifying playback")},
        {{QStringLiteral("check-capture-format")}, QStringLiteral("Check the real capture-format gate without opening the picker")},
        {{QStringLiteral("record-test")}, QStringLiteral("Record high-rate untimestamped input plus a static tail for three seconds")}
    });
    parser.process(app);
    const auto dataRoot = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(dataRoot);
    QLockFile instanceLock(dataRoot + QStringLiteral("/instance.lock"));
    const bool readOnly = parser.isSet(QStringLiteral("check-capture-format"));
    if (!readOnly && !instanceLock.tryLock(0)) {
        QTextStream(stderr) << "Klap is already open, or its data directory is not writable.\n";
        return 1;
    }
    if (parser.isSet(QStringLiteral("check-capture-format"))) {
        AppController controller;
        const bool supported = controller.configureCaptureFormat();
        QTextStream(stdout) << controller.diagnostics();
        return supported ? 0 : 1;
    }
    if (parser.isSet(QStringLiteral("record-test"))) {
        AppController controller;
        int recordings = 0;
        QObject::connect(&controller, &AppController::captureFinished, &app, [&controller, &recordings](const QString &path) {
            if (++recordings == 1) {
                QTextStream(stdout) << "RECORD_TEST_PREVIOUS_PATH=" << path << '\n';
                QTimer::singleShot(0, &controller, [&controller] {
                    if (!controller.recordSyntheticClip())
                        QCoreApplication::exit(1);
                });
                return;
            }
            // The scratch capture is deleted when the controller exits; keep a copy.
            const QString kept = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
                + QStringLiteral("/record-test.mp4");
            QFile::remove(kept);
            if (!QFile::copy(path, kept)) {
                QCoreApplication::exit(1);
                return;
            }
            QTextStream(stdout) << controller.diagnostics() << "RECORD_TEST_SCRATCH_PATH=" << path
                                << "\nRECORD_TEST_PATH=" << kept << '\n';
            QCoreApplication::exit(0);
        });
        QTimer::singleShot(0, &controller, [&] {
            if (!controller.recordSyntheticClip()) {
                QTextStream(stderr) << controller.diagnostics();
                app.exit(1);
            }
        });
        QTimer::singleShot(15000, &controller, [&] {
            QTextStream(stderr) << controller.diagnostics() << "Recorder check timed out.\n";
            app.exit(1);
        });
        return app.exec();
    }
    if (parser.isSet(QStringLiteral("export"))) {
        AppController controller;
        QObject::connect(&controller, &AppController::exportFinished, &app, [&controller](bool ok, const QString &) {
            if (ok)
                QTextStream(stdout) << "EXPORT_BYTES=" << controller.lastExportBytes() << '\n' << Qt::flush;
            QCoreApplication::exit(ok ? 0 : 1);
        });
        QTimer::singleShot(0, &controller, [&] {
            bool startOk = false, endOk = false, fpsOk = false;
            const auto start = parser.value(QStringLiteral("start-ms")).toDouble(&startOk);
            const auto end = parser.value(QStringLiteral("end-ms")).toDouble(&endOk);
            const auto fps = parser.value(QStringLiteral("fps")).toInt(&fpsOk);
            if (!startOk || !endOk || !fpsOk || !parser.isSet(QStringLiteral("input"))) {
                qCritical("Export needs --input, --end-ms and valid numeric values.");
                app.exit(2);
                return;
            }
            controller.load(QUrl::fromLocalFile(parser.value(QStringLiteral("input"))));
            // Applied through the real setters, which persist the preferences.
            if (parser.isSet(QStringLiteral("quality"))) {
                const QString name = parser.value(QStringLiteral("quality"));
                const QHash<QString, AppController::ExportQuality> qualities{
                    {QStringLiteral("small"), AppController::ExportQuality::Small},
                    {QStringLiteral("balanced"), AppController::ExportQuality::Balanced},
                    {QStringLiteral("high"), AppController::ExportQuality::High}};
                if (!qualities.contains(name)) {
                    qCritical("--quality must be small, balanced, high.");
                    app.exit(2);
                    return;
                }
                controller.setExportQuality(qualities.value(name));
                if (controller.exportQuality() != qualities.value(name)) {
                    qCritical("Export quality was not applied.");
                    app.exit(2);
                    return;
                }
            }
            for (const auto &[option, apply] : {std::pair<QString, void (AppController::*)(int)>{
                     QStringLiteral("max-size-mb"), &AppController::setExportMaxSizeMb},
                 {QStringLiteral("scale"), &AppController::setExportScale}}) {
                if (!parser.isSet(option))
                    continue;
                bool ok = false;
                const int value = parser.value(option).toInt(&ok);
                (controller.*apply)(ok ? value : -1);
                const int applied = option == QLatin1String("scale") ? controller.exportScale() : controller.exportMaxSizeMb();
                if (!ok || applied != value) {
                    qCritical("--%s was not applied.", qPrintable(option));
                    app.exit(2);
                    return;
                }
            }
            controller.exportClip(QUrl::fromLocalFile(parser.value(QStringLiteral("export"))), start, end, fps, false);
        });
        return app.exec();
    }
    if (parser.isSet(QStringLiteral("frame-test"))) {
        // Region 100,200 300x200 leaves room for the badge above it.
        QQmlApplicationEngine frameEngine;
        frameEngine.loadData(R"(
            import QtQuick
            import Klap
            Item {
                property int stops: 0
                AppController { id: controller }
                RecordingFrame {
                    region: Qt.rect(100, 200, 300, 200)
                    recording: true
                    elapsedMs: 65000
                    selectionModel: controller.regionSelection
                    onStopRequested: parent.stops++
                }
            })");
        if (frameEngine.rootObjects().isEmpty())
            return 1;
        QObject *root = frameEngine.rootObjects().first();
        QTimer::singleShot(300, &app, [&] {
            QQuickWindow *badge = nullptr;
            int frames = 0;
            for (auto *window : QGuiApplication::topLevelWindows()) {
                if (window->objectName() == QStringLiteral("recordingBadgeWindow") && window->isVisible())
                    badge = qobject_cast<QQuickWindow *>(window);
                frames += window->objectName() == QStringLiteral("recordingFrameWindow") && window->isVisible();
            }
            auto *stop = badge ? badge->findChild<QObject *>(QStringLiteral("badgeStopRecording")) : nullptr;
            const QRect region(100, 200, 300, 200);
            if (!frames || !badge || !stop || badge->geometry().intersects(region)) {
                QTextStream(stderr) << "FAIL: frame=" << frames << " badge=" << (badge != nullptr)
                                    << " stop=" << (stop != nullptr) << '\n';
                app.exit(1);
                return;
            }
            // The pill's border must stay inside the surface on every side.
            auto *pill = qobject_cast<QQuickItem *>(stop);
            if (!pill || pill->x() < 1 || pill->y() < 1 || pill->x() + pill->width() > badge->width() - 1
                || pill->y() + pill->height() > badge->height() - 1) {
                QTextStream(stderr) << "FAIL: badge pill touches its window edge\n";
                app.exit(1);
                return;
            }
            if (parser.isSet(QStringLiteral("ui-screenshot")))
                badge->grabWindow().save(parser.value(QStringLiteral("ui-screenshot")));
            QMetaObject::invokeMethod(stop, "clicked");
            if (root->property("stops").toInt() != 1) {
                QTextStream(stderr) << "FAIL: badge Stop did not request stop\n";
                app.exit(1);
                return;
            }
            QTextStream(stdout) << "PASS: recording frame shows a badge outside the region whose Stop requests stopping\n";
            app.exit(0);
        });
        return app.exec();
    }
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("initialSource"),
        parser.isSet(QStringLiteral("input"))
            ? QUrl::fromLocalFile(parser.value(QStringLiteral("input"))) : QUrl{}}});
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] {
        QCoreApplication::exit(2);
    }, Qt::QueuedConnection);
    engine.loadFromModule(QStringLiteral("Klap"), QStringLiteral("Main"));
    if (parser.isSet(QStringLiteral("capture-screenshot"))) {
        QTimer::singleShot(500, &app, [&] {
            auto *root = engine.rootObjects().isEmpty() ? nullptr : engine.rootObjects().first();
            if (!root) { app.exit(1); return; }
            QMetaObject::invokeMethod(root, "showCapture");
            QTimer::singleShot(100, &app, [&] {
                auto *window = engine.rootObjects().first()->findChild<QQuickWindow *>(QStringLiteral("captureWindow"));
                const auto image = window ? window->grabWindow() : QImage{};
                app.exit(!image.isNull() && image.save(parser.value(QStringLiteral("capture-screenshot"))) ? 0 : 1);
            });
        });
        return app.exec();
    }
    if (parser.isSet(QStringLiteral("selector-test"))) {
        if (QGuiApplication::platformName() != QStringLiteral("offscreen")) {
            QTextStream(stderr) << "FAIL: selector check requires QT_QPA_PLATFORM=offscreen\n";
            return 1;
        }
        QTimer poll;
        QElapsedTimer clock;
        clock.start();
        int stage = 0;
        QObject::connect(&poll, &QTimer::timeout, &app, [&] {
            auto *root = engine.rootObjects().isEmpty() ? nullptr : engine.rootObjects().first();
            auto *controller = root ? root->findChild<AppController *>() : nullptr;
            if (!controller || clock.elapsed() > 5000) {
                QTextStream(stderr) << "FAIL: custom selector did not become ready\n";
                app.exit(1);
                return;
            }
            if (stage == 0) {
                controller->startCapture();
                stage = 1;
                return;
            }
            if (stage == 1) {
                QQuickWindow *overlay = nullptr;
                for (auto *window : QGuiApplication::topLevelWindows()) {
                    if (window->objectName() == QStringLiteral("regionSelectorWindow"))
                        overlay = qobject_cast<QQuickWindow *>(window);
                }
                if (!overlay || !overlay->isVisible())
                    return;
                const QPointF start(overlay->width() * 0.2, overlay->height() * 0.4);
                const QPointF end(overlay->width() * 0.7, overlay->height() * 0.8);
                sendPointer(overlay, QEvent::MouseButtonPress, start);
                sendPointer(overlay, QEvent::MouseMove, end);
                sendPointer(overlay, QEvent::MouseButtonRelease, end);
                auto *confirm = overlay->findChild<QObject *>(QStringLiteral("confirmRegionSelection"));
                auto *cancel = overlay->findChild<QObject *>(QStringLiteral("cancelRegionSelection"));
                if (!controller->regionSelection()->valid() || !confirm || !confirm->property("enabled").toBool()
                    || !cancel || controller->state() != AppController::State::Selecting) {
                    QTextStream(stderr) << "FAIL: pointer drag did not create a confirmable selection\n";
                    app.exit(1);
                    return;
                }
                // Contract for every selector chrome variant: the controls (regionSelectorToolbar)
                // sit inside the screen, centred on the selection, without covering its interior;
                // the size readout is outside the selection or contained in the controls.
                const auto sceneRect = [](QQuickItem *item) {
                    return item ? item->mapRectToScene(item->boundingRect()) : QRectF();
                };
                const QRectF screenRect(0, 0, overlay->width(), overlay->height());
                auto *toolbar = overlay->findChild<QQuickItem *>(QStringLiteral("regionSelectorToolbar"));
                // The size shows in the card, or in a pill above the selection while the card is hidden.
                const auto visibleSize = [overlay]() -> QQuickItem * {
                    for (auto *item : overlay->findChildren<QQuickItem *>(QStringLiteral("regionSize")))
                        if (item->isVisible())
                            return item;
                    return nullptr;
                };
                QQuickItem *size = visibleSize();
                const auto layoutOk = [&](const QRectF &region, bool checkCentre, QString *why) {
                    const QRectF interior = region.adjusted(3, 3, -3, -3);
                    const QRectF bar = sceneRect(toolbar);
                    const QRectF label = sceneRect(size);
                    if (!toolbar || !toolbar->isVisible()) { *why = QStringLiteral("controls hidden"); return false; }
                    if (!screenRect.contains(bar)) { *why = QStringLiteral("controls leave the screen"); return false; }
                    if (bar.intersects(interior)) { *why = QStringLiteral("controls cover the selection"); return false; }
                    if (checkCentre && std::abs(bar.center().x() - region.center().x()) > 2) {
                        *why = QStringLiteral("controls not centred on the selection"); return false;
                    }
                    if (!size || !size->isVisible()) { *why = QStringLiteral("size readout hidden"); return false; }
                    const bool insideControls = bar.adjusted(-1, -1, 1, 1).contains(label);
                    if (!insideControls && (label.intersects(interior) || label.intersects(bar))) {
                        *why = QStringLiteral("size readout covers the selection or the controls"); return false;
                    }
                    return true;
                };
                // Optional review renders: <path>.png after drawing, <path>-edge.png near the bottom edge.
                const QString shot = qEnvironmentVariable("KLAP_SELECTOR_SCREENSHOT");
                if (!shot.isEmpty())
                    overlay->grabWindow().save(shot + QStringLiteral(".png"));
                QString why;
                if (!layoutOk(QRectF(start, end).normalized(), true, &why)) {
                    QTextStream(stderr) << "FAIL: selector layout after drawing a region: " << why << '\n';
                    app.exit(1);
                    return;
                }
                // Window mode: the title shows in its own badge outside the card, so the card
                // keeps the same width however long the title is.
                {
                    auto *selection = controller->regionSelection();
                    const double cardWidth = sceneRect(toolbar).width();
                    const QRect windowRect(120, 150, 420, 260);
                    const QString longTitle = QStringLiteral("A window with a deliberately long title that would "
                                                             "have widened the card — Mozilla Firefox Nightly");
                    selection->windowList()->setTestWindows({{"long", windowRect, longTitle, QStringLiteral("app.long")}});
                    selection->setMode(RegionSelection::Mode::Window);
                    selection->hover(windowRect.center().x(), windowRect.center().y());
                    QCoreApplication::processEvents();
                    auto *badge = overlay->findChild<QQuickItem *>(QStringLiteral("windowTitleBadge"));
                    const auto badgeOk = [&] {
                        const QRectF badgeRect = sceneRect(badge);
                        return badge && badge->isVisible() && badge->property("visible").toBool()
                            && screenRect.contains(badgeRect)
                            && !badgeRect.intersects(QRectF(windowRect).adjusted(3, 3, -3, -3))
                            && !badgeRect.intersects(sceneRect(toolbar))
                            && qAbs(sceneRect(toolbar).width() - cardWidth) < 0.5;
                    };
                    const bool hovered = badgeOk();
                    selection->press(windowRect.center().x(), windowRect.center().y());
                    QCoreApplication::processEvents();
                    const bool committed = selection->valid() && badgeOk();
                    if (!hovered || !committed) {
                        QTextStream(stderr) << "FAIL: window title badge (hover " << hovered << ", committed " << committed
                                            << ") card width " << sceneRect(toolbar).width() << " vs " << cardWidth << '\n';
                        app.exit(1);
                        return;
                    }
                    if (const auto shotPath = qEnvironmentVariable("KLAP_SELECTOR_SCREENSHOT"); !shotPath.isEmpty())
                        overlay->grabWindow().save(shotPath + QStringLiteral("-window.png"));
                    selection->setMode(RegionSelection::Mode::Region);
                    QCoreApplication::processEvents();
                }
                // A region touching the screen bottom must keep the same contract.
                const QPointF edgeStart(overlay->width() * 0.45, overlay->height() * 0.5);
                const QPointF edgeEnd(overlay->width() * 0.6, overlay->height() - 1);
                sendPointer(overlay, QEvent::MouseButtonPress, edgeStart);
                sendPointer(overlay, QEvent::MouseMove, edgeEnd);
                const QRectF edgeRegion = QRectF(edgeStart, edgeEnd).normalized();
                size = visibleSize();
                const bool sizeOutsideWhileDragging = size && size->isVisible()
                    && !sceneRect(size).intersects(edgeRegion.adjusted(3, 3, -3, -3));
                sendPointer(overlay, QEvent::MouseButtonRelease, edgeEnd);
                size = visibleSize();
                if (!shot.isEmpty())
                    overlay->grabWindow().save(shot + QStringLiteral("-edge.png"));
                if (!sizeOutsideWhileDragging || !layoutOk(edgeRegion, false, &why)) {
                    QTextStream(stderr) << "FAIL: selector layout near the screen bottom: "
                                        << (sizeOutsideWhileDragging ? why : QStringLiteral("size readout entered the selection while dragging")) << '\n';
                    app.exit(1);
                    return;
                }
                QMetaObject::invokeMethod(cancel, "clicked");
                stage = 2;
                return;
            }
            if (controller->regionSelection()->active() || controller->busy()) {
                QTextStream(stderr) << "FAIL: Cancel left the custom selector or capture active\n";
                app.exit(1);
                return;
            }
            for (auto *window : QGuiApplication::topLevelWindows()) {
                if (window->objectName() == QStringLiteral("regionSelectorWindow") && window->isVisible()) {
                    QTextStream(stderr) << "FAIL: Cancel left a selector surface visible\n";
                    app.exit(1);
                    return;
                }
            }
            QTextStream(stdout) << "PASS: custom selector opens, pointer drag enables Record, controls and size readout keep clear of the selection, a window's title badge leaves the card width unchanged, and Cancel hides every surface without capture\n";
            app.exit(0);
        });
        poll.start(100);
        return app.exec();
    }
    if (parser.isSet(QStringLiteral("layout-test"))) {
        QTimer poll;
        QElapsedTimer clock;
        clock.start();
        const QList<QSize> sizes = {{720, 480}, {960, 640}, {1280, 720}};
        // Even stages have the export popover closed, odd ones open, at each size in turn.
        int stage = 0;
        bool arranged = false;
        bool finishing = false;
        QRectF closedFrame;
        QElapsedTimer settle;
        QObject::connect(&poll, &QTimer::timeout, &app, [&] {
            const auto fail = [&app, &poll](const QString &message) {
                poll.stop();
                QTextStream(stderr) << "FAIL: " << message << '\n';
                app.exit(1);
            };
            auto *window = engine.rootObjects().isEmpty() ? nullptr
                : qobject_cast<QQuickWindow *>(engine.rootObjects().first());
            auto *output = window ? window->findChild<QQuickItem *>(QStringLiteral("previewVideoOutput")) : nullptr;
            auto *options = window ? window->findChild<QObject *>(QStringLiteral("exportOptions")) : nullptr;
            auto *popup = window ? window->findChild<QObject *>(QStringLiteral("exportOptionsPopup")) : nullptr;
            if (!window || !output || !options || !popup || clock.elapsed() > 12000) {
                fail(QStringLiteral("layout objects missing or media did not become ready"));
                return;
            }
            if (finishing || output->property("sourceRect").toRectF().isEmpty())
                return;
            const bool open = stage % 2 != 0;
            if (!arranged) {
                // A max size dims the quality control and shows the chip's alternate text.
                if (auto *controller = window->findChild<AppController *>())
                    controller->setExportMaxSizeMb(10);
                window->resize(sizes[stage / 2]);
                if (options->property("checked").toBool() != open)
                    QMetaObject::invokeMethod(options, "clicked");
                arranged = true;
                settle.restart();
                return;
            }
            // The popover fades in and out and the layout settles after a resize.
            if (settle.elapsed() < 500)
                return;
            const QRectF frame = output->mapRectToScene(output->property("contentRect").toRectF());
            const QRectF editor(0, 0, window->width(), window->height());
            if (frame.isEmpty() || !editor.contains(frame)) {
                fail(QStringLiteral("video frame is empty or clipped by the editor"));
                return;
            }
            if (options->property("checked").toBool() != open || popup->property("visible").toBool() != open) {
                fail(QStringLiteral("the options chip does not follow the popover (open=%1)").arg(open));
                return;
            }
            // Controls that stay put: none of them may touch the video, whatever the popover does.
            for (const auto *name : {"playSelection", "trimRange", "saveExport", "selectCapture", "exportOptions",
                                     "resetTrim"}) {
                auto *control = window->findChild<QQuickItem *>(QString::fromLatin1(name));
                if (!control || !control->isVisible()) {
                    fail(QStringLiteral("%1 is missing or hidden at %2x%3").arg(QString::fromLatin1(name))
                        .arg(window->width()).arg(window->height()));
                    return;
                }
                const QRectF bounds = control->mapRectToScene(control->boundingRect());
                if (frame.intersects(bounds) || !editor.contains(bounds)) {
                    fail(QStringLiteral("%1 covers video or falls outside the editor at %2x%3, popover=%4")
                        .arg(QString::fromLatin1(name)).arg(window->width()).arg(window->height()).arg(open));
                    return;
                }
            }
            // The chip and Export button stay clear of the centred play icon.
            const auto sceneRect = [window](const char *name) {
                auto *item = window->findChild<QQuickItem *>(QString::fromLatin1(name));
                return item ? item->mapRectToScene(item->boundingRect()) : QRectF();
            };
            if (sceneRect("exportOptions").left() <= sceneRect("playSelection").right()
                || sceneRect("exportOptions").right() >= sceneRect("saveExport").left()) {
                fail(QStringLiteral("the export cluster overlaps the play icon or itself at %1x%2")
                    .arg(window->width()).arg(window->height()));
                return;
            }
            if (!open) {
                closedFrame = frame;
            } else {
                // Open: every option is inside the popover, the popover inside the window, and the video unmoved.
                auto *popupParent = qobject_cast<QQuickItem *>(popup->property("parent").value<QObject *>());
                if (!popupParent) {
                    fail(QStringLiteral("export popover has no parent item"));
                    return;
                }
                const QRectF popupRect = popupParent->mapRectToScene(QRectF(
                    popup->property("x").toReal(), popup->property("y").toReal(),
                    popup->property("width").toReal(), popup->property("height").toReal()));
                if (!editor.contains(popupRect)) {
                    fail(QStringLiteral("export popover leaves the window at %1x%2")
                        .arg(window->width()).arg(window->height()));
                    return;
                }
                if (frame != closedFrame) {
                    fail(QStringLiteral("opening the export popover moved or resized the video at %1x%2")
                        .arg(window->width()).arg(window->height()));
                    return;
                }
                for (const auto *name : {"exportQuality", "exportMaxSize", "exportScale", "exportFps", "exportDestination"}) {
                    auto *control = window->findChild<QQuickItem *>(QString::fromLatin1(name));
                    if (!control || !control->isVisible()) {
                        fail(QStringLiteral("%1 is not visible in the open popover").arg(QString::fromLatin1(name)));
                        return;
                    }
                    const QRectF bounds = control->mapRectToScene(control->boundingRect());
                    if (!popupRect.contains(bounds)) {
                        fail(QStringLiteral("%1 falls outside the popover at %2x%3").arg(QString::fromLatin1(name))
                            .arg(window->width()).arg(window->height()));
                        return;
                    }
                }
                // Visual evidence of the open popover (10 MB selected) for manual review.
                if (const auto shot = qEnvironmentVariable("KLAP_UI_OPTIONS_SCREENSHOT");
                    !shot.isEmpty() && sizes[stage / 2] == QSize(960, 640))
                    window->grabWindow().save(shot);
            }
            arranged = false;
            if (++stage < sizes.size() * 2)
                return;
            // Esc and a press outside both close the popover.
            finishing = true;
            const auto key = [window](QEvent::Type type) {
                QKeyEvent event(type, Qt::Key_Escape, Qt::NoModifier);
                QCoreApplication::sendEvent(window, &event);
            };
            if (!window->findChild<QQuickItem *>(QStringLiteral("exportQuality"))) {
                fail(QStringLiteral("export popover options disappeared"));
                return;
            }
            // Stage was left open at the last odd step, so the popover is still up.
            key(QEvent::KeyPress);
            key(QEvent::KeyRelease);
            QTimer::singleShot(400, &app, [&, window, options, frame] {
                if (options->property("checked").toBool()) {
                    fail(QStringLiteral("Esc did not close the export popover"));
                    return;
                }
                QMetaObject::invokeMethod(options, "clicked");
                QTimer::singleShot(400, &app, [&, window, options, frame] {
                    if (!options->property("checked").toBool()) {
                        fail(QStringLiteral("the options chip did not reopen the popover"));
                        return;
                    }
                    sendPointer(window, QEvent::MouseButtonPress, frame.center());
                    sendPointer(window, QEvent::MouseButtonRelease, frame.center());
                    QTimer::singleShot(400, &app, [&, options] {
                        if (options->property("checked").toBool()) {
                            fail(QStringLiteral("a press on the video did not close the export popover"));
                            return;
                        }
                        QTextStream(stdout) << "PASS: full video remains unobscured at three sizes; the export popover opens upward inside the window without moving the video, and closes on Esc or an outside press\n";
                        app.exit(0);
                    });
                });
            });
        });
        poll.start(100);
        return app.exec();
    }
    if (parser.isSet(QStringLiteral("ui-screenshot"))) {
        QTimer poll;
        QElapsedTimer clock;
        clock.start();
        QObject::connect(&poll, &QTimer::timeout, &app, [&] {
            if (engine.rootObjects().isEmpty() || clock.elapsed() > 8000) {
                QTextStream(stderr) << "FAIL: fixture screenshot frame or eight-image filmstrip did not become ready\n";
                app.exit(1);
                return;
            }
            auto *root = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
            auto *player = root ? root->findChild<QObject *>(QStringLiteral("previewPlayer")) : nullptr;
            if (!root || !player || !parser.isSet(QStringLiteral("input"))) {
                QTextStream(stderr) << "FAIL: fixture screenshot needs --input and the editor window\n";
                app.exit(1);
                return;
            }
            if (!root->isVisible() || player->property("duration").toLongLong() <= 0 || clock.elapsed() < 500)
                return;
            auto *output = root->findChild<QObject *>(QStringLiteral("previewVideoOutput"));
            auto *sink = output ? output->property("videoSink").value<QVideoSink *>() : nullptr;
            if (!sink || !sink->videoFrame().isValid())
                return;
            auto *timeline = root->findChild<QObject *>(QStringLiteral("trimRange"));
            const auto value = timeline ? timeline->property("frames") : QVariant{};
            const auto filmstrip = value.metaType() == QMetaType::fromType<QJSValue>()
                ? value.value<QJSValue>().toVariant().toList() : value.toList();
            if (filmstrip.size() != 8)
                return;
            const auto image = root->grabWindow();
            if (image.isNull() || !image.save(parser.value(QStringLiteral("ui-screenshot")))) {
                QTextStream(stderr) << "FAIL: fixture screenshot could not be saved\n";
                app.exit(1);
                return;
            }
            QTextStream(stdout) << "UI_SCREENSHOT=" << parser.value(QStringLiteral("ui-screenshot")) << '\n';
            app.exit(0);
        });
        poll.start(50);
        return app.exec();
    }
    if (parser.isSet(QStringLiteral("shell-test"))) {
        QTimer poll;
        QTimer quitProbe;
        QElapsedTimer clock;
        clock.start();
        quitProbe.setInterval(60000);
        int stage = 0;
        QObject::connect(&poll, &QTimer::timeout, &app, [&] {
            const auto fail = [&app](const QString &message) {
                QTextStream(stderr) << "FAIL: " << message << '\n';
                app.exit(1);
            };
            if (engine.rootObjects().isEmpty() || clock.elapsed() > 10000) {
                fail(QStringLiteral("shell objects missing or lifecycle check timed out"));
                return;
            }
            auto *root = engine.rootObjects().first();
            auto *controller = root->findChild<AppController *>();
            auto *capture = root->findChild<QObject *>(QStringLiteral("captureWindow"));
            auto *stop = root->findChild<QObject *>(QStringLiteral("stopCapture"));
            if (!controller || !capture || !stop) {
                fail(QStringLiteral("capture controller or Stop control is missing"));
                return;
            }
            if (stage == 0) {
                if (!QObject::connect(root, SIGNAL(quitRequested()), &quitProbe, SLOT(start()))) {
                    fail(QStringLiteral("shell does not expose its quit request"));
                    return;
                }
                if (parser.isSet(QStringLiteral("input"))) {
                    if (!root->property("visible").toBool() || controller->source().isEmpty()
                        || !controller->unsaved()) {
                        fail(QStringLiteral("restored unexported source did not open the editor"));
                        return;
                    }
                    const auto source = controller->source();
                    root->setProperty("trayAvailable", true);
                    QMetaObject::invokeMethod(root, "close");
                    if (root->property("visible").toBool() || controller->source() != source
                        || !controller->unsaved()) {
                        fail(QStringLiteral("closing the editor did not hide it while keeping the clip"));
                        return;
                    }
                    auto *editAgain = capture->findChild<QObject *>(QStringLiteral("showEditor"));
                    QMetaObject::invokeMethod(root, "showCapture");
                    if (!editAgain || !editAgain->property("visible").toBool()) {
                        fail(QStringLiteral("capture controls do not offer to reopen the kept clip"));
                        return;
                    }
                    QMetaObject::invokeMethod(editAgain, "clicked");
                    QMetaObject::invokeMethod(root, "requestQuit");
                    auto *quitPrompt = root->findChild<QObject *>(QStringLiteral("quitPrompt"));
                    if (!quitPrompt || quitProbe.isActive()) {
                        fail(QStringLiteral("quitting an unexported editor bypassed confirmation"));
                        return;
                    }
                    // Klap's dialogs draw their own rounded card: the native window has no frame.
                    QCoreApplication::processEvents();
                    auto *promptWindow = qobject_cast<QQuickWindow *>(quitPrompt->property("nativeWindow").value<QObject *>());
                    if (!promptWindow || !promptWindow->flags().testFlag(Qt::FramelessWindowHint)) {
                        fail(QStringLiteral("the confirmation dialog still has a window frame"));
                        return;
                    }
                    if (const auto shot = qEnvironmentVariable("KLAP_DIALOG_SCREENSHOT"); !shot.isEmpty())
                        promptWindow->grabWindow().save(shot);
                    // The window behind a modal dialog keeps transparent rounded corners under the dim.
                    if (auto *editor = qobject_cast<QQuickWindow *>(root)) {
                        const QImage behind = editor->grabWindow();
                        if (const auto shot = qEnvironmentVariable("KLAP_DIALOG_HOST_SCREENSHOT"); !shot.isEmpty())
                            behind.save(shot);
                        if (behind.isNull() || qAlpha(behind.pixel(0, 0)) > 16
                            || qAlpha(behind.pixel(behind.width() - 1, behind.height() - 1)) > 16) {
                            fail(QStringLiteral("the modal dim paints the editor's transparent corners"));
                            return;
                        }
                    }
                    QMetaObject::invokeMethod(quitPrompt, "reject");
                    if (!root->property("visible").toBool() || controller->source() != source
                        || !controller->unsaved() || quitProbe.isActive()) {
                        fail(QStringLiteral("cancelled close or quit changed the recording"));
                        return;
                    }
                    QTextStream(stdout) << "PASS: restored source opens editor; close keeps the clip; frameless quit confirmation can be cancelled\n";
                    app.exit(0);
                    return;
                }
                if (root->property("visible").toBool() || !capture->property("visible").toBool()
                    || !controller->source().isEmpty()) {
                    fail(QStringLiteral("empty startup did not show only the capture controls"));
                    return;
                }
                QTextStream(stdout) << "PASS: empty startup shows capture controls with editor hidden\n";
                // The capture window's ••• menu must open at full width with its items.
                auto *captureMenu = capture->findChild<QObject *>(QStringLiteral("captureOverflowMenu"));
                if (!captureMenu || !QMetaObject::invokeMethod(captureMenu, "open")) {
                    fail(QStringLiteral("capture window More options menu is missing"));
                    return;
                }
                QCoreApplication::processEvents();
                auto *captureDiagnostics = capture->findChild<QQuickItem *>(QStringLiteral("captureMenuDiagnostics"));
                if (captureMenu->property("width").toDouble() < 150 || !captureDiagnostics
                    || !captureDiagnostics->isVisible() || captureDiagnostics->width() < 150) {
                    fail(QStringLiteral("capture window More options menu opens without its items (width %1)")
                        .arg(captureMenu->property("width").toDouble()));
                    return;
                }
                QMetaObject::invokeMethod(captureMenu, "close");
                QTextStream(stdout) << "PASS: capture window More options menu shows its items\n";
                auto *captureWindow = qobject_cast<QQuickWindow *>(capture);
                auto *edit = capture->findChild<QQuickItem *>(QStringLiteral("showEditor"));
                auto *record = capture->findChild<QQuickItem *>(QStringLiteral("captureNewRecording"));
                if (!captureWindow || !captureWindow->flags().testFlag(Qt::FramelessWindowHint)
                    || !edit || edit->isVisible() || !record || record->height() < 40
                    || record->mapToScene(QPointF(0, record->height())).y() > captureWindow->height()) {
                    fail(QStringLiteral("capture window frame or cold-start actions are incorrect"));
                    return;
                }
                root->setProperty("trayAvailable", true);
                if (!controller->recordSyntheticClip()) {
                    fail(QStringLiteral("could not begin an isolated synthetic recording"));
                    return;
                }
                stage = 1;
            } else if (stage == 1 && controller->state() == AppController::State::Recording
                       && controller->elapsedMs() >= 300) {
                QMetaObject::invokeMethod(root, "requestQuit");
                if (quitProbe.isActive() || !capture->property("visible").toBool()
                    || !stop->property("enabled").toBool()) {
                    fail(QStringLiteral("busy quit did not retain a reachable Stop control"));
                    return;
                }
                QMetaObject::invokeMethod(stop, "clicked");
                stage = 2;
            } else if (stage == 2 && !controller->busy()) {
                if (controller->source().isEmpty() || !QFileInfo::exists(controller->source().toLocalFile())
                    || !root->property("visible").toBool() || !controller->unsaved()) {
                    fail(QStringLiteral("stopping from capture controls did not open the new clip in the editor"));
                    return;
                }
                QTextStream(stdout) << "PASS: busy quit reveals Stop; stopping synthetic capture opens the clip in editor\n";
                app.exit(0);
            }
        });
        poll.start(50);
        return app.exec();
    }
    if (parser.isSet(QStringLiteral("ui-export-test"))) {
        QTimer poll;
        QElapsedTimer clock;
        clock.start();
        bool started = false;
        QList<QRectF> exportVideoFrames;
        QList<QRectF> exportClusterEdges;
        bool sawProgressState = false;
        bool sawCancel = false;
        bool savedExportingShot = false;
        QTimer stripSampler;
        QObject::connect(&poll, &QTimer::timeout, &app, [&] {
            if (engine.rootObjects().isEmpty() || clock.elapsed() > 25000) {
                QTextStream(stderr) << "FAIL: editor export timed out\n";
                app.exit(1);
                return;
            }
            if (started)
                return;
            auto *root = engine.rootObjects().first();
            auto *controller = root->findChild<AppController *>();
            auto *preview = root->findChild<QObject *>(QStringLiteral("previewPanel"));
            auto *player = root->findChild<QObject *>(QStringLiteral("previewPlayer"));
            auto *options = root->findChild<QObject *>(QStringLiteral("exportOptions"));
            auto *destination = root->findChild<QObject *>(QStringLiteral("exportDestination"));
            auto *fps = root->findChild<QObject *>(QStringLiteral("exportFps"));
            auto *quality = root->findChild<QObject *>(QStringLiteral("exportQuality"));
            auto *maxSize = root->findChild<QObject *>(QStringLiteral("exportMaxSize"));
            auto *scale = root->findChild<QObject *>(QStringLiteral("exportScale"));
            auto *hint = root->findChild<QObject *>(QStringLiteral("exportQualityHint"));
            auto *clipInfo = root->findChild<QObject *>(QStringLiteral("clipInfo"));
            auto *video = root->findChild<QQuickItem *>(QStringLiteral("previewVideoOutput"));
            auto *saveButton = root->findChild<QQuickItem *>(QStringLiteral("saveExport"));
            if (!controller || !preview || !player || !options || !destination || !fps || !quality || !maxSize
                || !scale || !hint || !clipInfo || !video || !saveButton) {
                QTextStream(stderr) << "FAIL: editor export controls missing\n";
                app.exit(1);
                return;
            }
            if (player->property("duration").toLongLong() <= 0)
                return;
            started = true;
            const auto fail = [&app, &stripSampler](const QString &message) {
                stripSampler.stop();
                QTextStream(stderr) << "FAIL: " << message << '\n';
                app.exit(1);
            };
            // Every video geometry sampled from before the popover opens to the end: the video
            // must never move or resize because of export UI. The sampler also watches the button.
            // Geometry is sampled as each frame is synchronized for drawing (after layout polish,
            // with the GUI thread blocked), so it reflects what is shown, not a mid-layout instant.
            QObject::connect(qobject_cast<QQuickWindow *>(root), &QQuickWindow::beforeSynchronizing, &app,
                             [&, video, saveButton, options] {
                if (!stripSampler.isActive())
                    return;
                const QRectF frame = video->mapRectToScene(video->boundingRect());
                if (!exportVideoFrames.contains(frame))
                    exportVideoFrames.append(frame);
                // The chip's right edge and the button must stay put through every export phase;
                // only the chip's own text may change its left edge.
                if (auto *chip = qobject_cast<QQuickItem *>(options)) {
                    const QRectF chipRect = chip->mapRectToScene(chip->boundingRect());
                    const QRectF buttonRect = saveButton->mapRectToScene(saveButton->boundingRect());
                    const QRectF edges(chipRect.right(), buttonRect.y(), buttonRect.right() - chipRect.right(), buttonRect.height());
                    if (!exportClusterEdges.contains(edges))
                        exportClusterEdges.append(edges);
                }
            }, Qt::DirectConnection);
            QObject::connect(&stripSampler, &QTimer::timeout, &app, [&, saveButton, root, preview] {
                if (saveButton->property("phase").toString() == QStringLiteral("exporting")) {
                    if (saveButton->property("shownLabel").toString().startsWith(QStringLiteral("Exporting ")))
                        sawProgressState = true;
                    auto *cancel = root->findChild<QQuickItem *>(QStringLiteral("cancelExport"));
                    if (cancel && cancel->isVisible() && !saveButton->isEnabled())
                        sawCancel = true;
                    // Visual evidence of the button mid-export for manual review.
                    const double shown = preview->property("shownExportProgress").toDouble();
                    if (const auto shot = qEnvironmentVariable("KLAP_UI_EXPORTING_SCREENSHOT");
                        !shot.isEmpty() && !savedExportingShot && shown > 0.2 && shown < 0.9
                        && QDateTime::currentMSecsSinceEpoch() - preview->property("exportStartedAt").toDouble() > 250) {
                        savedExportingShot = qobject_cast<QQuickWindow *>(root)->grabWindow().save(shot);
                    }
                }
            });
            exportVideoFrames.append(video->mapRectToScene(video->boundingRect()));
            stripSampler.start(10);
            QMetaObject::invokeMethod(options, "clicked");
            QTimer::singleShot(400, &app, [&, controller, root, preview, player, options, destination, fps, quality,
                                           maxSize, scale, hint, clipInfo, video, saveButton, fail] {
                auto *popup = root->findChild<QObject *>(QStringLiteral("exportOptionsPopup"));
                if (!popup || !popup->property("visible").toBool() || !options->property("checked").toBool()
                    || destination->property("currentIndex").toInt() != 0) {
                    fail(QStringLiteral("export options do not open with Clipboard selected"));
                    return;
                }
                destination->setProperty("currentIndex", 1);
                QMetaObject::invokeMethod(destination, "activated", Q_ARG(int, 1));
                fps->setProperty("value", 24);
                QMetaObject::invokeMethod(fps, "valueModified");
                if (destination->property("currentIndex").toInt() != 1 || controller->exportFps() != 24) {
                    fail(QStringLiteral("export destination or FPS option was not applied"));
                    return;
                }
                // The header names the clip's resolution and duration.
                if (!clipInfo->property("text").toString().startsWith(QStringLiteral("320 × 240 · "))) {
                    fail(QStringLiteral("header clip info is %1").arg(clipInfo->property("text").toString()));
                    return;
                }
                const auto select = [](QObject *control, int index) {
                    control->setProperty("currentIndex", index);
                    QMetaObject::invokeMethod(control, "activated", Q_ARG(int, index));
                };
                // Preferences persist between runs; start from "no limit".
                controller->setExportMaxSizeMb(0);
                if (options->property("text").toString().contains(QStringLiteral("≤"))
                    || quality->property("opacity").toDouble() < 0.99) {
                    fail(QStringLiteral("the chip or quality control shows a max size without one"));
                    return;
                }
                select(maxSize, 2); // 25 MB: the quality presets no longer apply
                if (controller->exportMaxSizeMb() != 25 || quality->property("opacity").toDouble() > 0.9
                    || !options->property("text").toString().contains(QStringLiteral("≤ 25 MB"))
                    || hint->property("text").toString() != QStringLiteral("Quality adapts to fit 25 MB")) {
                    fail(QStringLiteral("Max size 25 MB did not dim quality or show its hint; chip is %1, hint is %2")
                        .arg(options->property("text").toString(), hint->property("text").toString()));
                    return;
                }
                // Choosing a quality drops the limit again.
                select(quality, int(AppController::ExportQuality::High));
                select(scale, 2); // 50%
                const auto chipText = options->property("text").toString();
                if (controller->exportQuality() != AppController::ExportQuality::High || controller->exportMaxSizeMb() != 0
                    || controller->exportScale() != 50 || quality->property("opacity").toDouble() < 0.99
                    || maxSize->property("currentIndex").toInt() != 0 || !chipText.contains(QStringLiteral("High"))
                    || !chipText.contains(QStringLiteral("24 FPS"))) {
                    fail(QStringLiteral("quality or size option was not applied; chip is %1").arg(chipText));
                    return;
                }
                controller->setTrim(500, 2500);
                const auto source = controller->source();
                const auto output = QUrl::fromLocalFile(parser.value(QStringLiteral("ui-export-test")));
                QObject::connect(controller, &AppController::exportFinished, &app,
                                 [&, controller, root, preview, source, output, saveButton, options, fail](bool success, const QString &path) {
                    if (!success || QUrl::fromLocalFile(path) != output || controller->source() != source
                        || controller->unsaved() || controller->trimStart() != 500 || controller->trimEnd() != 2500
                        || controller->exportFps() != 24 || controller->exportQuality() != AppController::ExportQuality::High
                        || controller->exportScale() != 50) {
                        fail(QStringLiteral("editor file export failed or changed the original selection"));
                        return;
                    }
                    // A fast export keeps its progress up briefly, finishing at 100%.
                    if (saveButton->property("phase").toString() != QStringLiteral("exporting")) {
                        fail(QStringLiteral("the Export button left its progress state instantly"));
                        return;
                    }
                    // Poll for the check and result on the button, then for its return to Export again.
                    auto *wait = new QTimer(&app);
                    auto *waitClock = new QElapsedTimer;
                    waitClock->start();
                    auto *sawSuccess = new bool(false);
                    QObject::connect(wait, &QTimer::timeout, &app, [&, wait, waitClock, sawSuccess, root, preview, saveButton, options, fail] {
                        auto *success = root->findChild<QQuickItem *>(QStringLiteral("exportSuccess"));
                        auto *folder = root->findChild<QQuickItem *>(QStringLiteral("showExportFolder"));
                        const auto label = saveButton->property("shownLabel").toString();
                        if (!*sawSuccess) {
                            if (waitClock->elapsed() > 4000) {
                                QTextStream(stderr) << "Success evidence: found=" << (success != nullptr)
                                    << " visible=" << (success && success->isVisible())
                                    << " opacity=" << (success ? success->opacity() : -1)
                                    << " text=" << (success ? success->property("text").toString() : QString())
                                    << " phase=" << saveButton->property("phase").toString() << " label=" << label << '\n';
                                wait->stop();
                                fail(QStringLiteral("export success did not appear on the button"));
                                return;
                            }
                            if (!success || !success->isVisible() || success->opacity() < 0.99
                                || !folder || !folder->isVisible())
                                return;
                            const auto text = success->property("text").toString();
                            if (options->property("checked").toBool()) {
                                wait->stop();
                                fail(QStringLiteral("the options popover stayed open during the export"));
                                return;
                            }
                            if (!text.startsWith(QStringLiteral("Saved · "))
                                || !(text.endsWith(QStringLiteral(" KB")) || text.endsWith(QStringLiteral(" MB")))
                                || saveButton->property("phase").toString() != QStringLiteral("success")
                                || !preview->property("folderLinkShown").toBool()) {
                                wait->stop();
                                fail(QStringLiteral("export success text is %1").arg(text));
                                return;
                            }
                            *sawSuccess = true;
                            waitClock->restart();
                            // Let the check finish drawing before the review render.
                            QTimer::singleShot(500, &app, [root] {
                                if (const auto shot = qEnvironmentVariable("KLAP_UI_EXPORT_SCREENSHOT"); !shot.isEmpty())
                                    qobject_cast<QQuickWindow *>(root)->grabWindow().save(shot);
                            });
                            return;
                        }
                        // The success state hands back to "Export again" after about 2.5 s.
                        // (the check fades out over a moment once the button is idle again)
                        if (label != QStringLiteral("Export again") || (success && success->isVisible())) {
                            if (waitClock->elapsed() > 4500) {
                                wait->stop();
                                fail(QStringLiteral("the Export button did not return to Export again; it reads %1").arg(label));
                            }
                            return;
                        }
                        wait->stop();
                        stripSampler.stop();
                        if (!sawProgressState || !sawCancel) {
                            fail(QStringLiteral("the Export button never showed progress with a Cancel beside it"));
                            return;
                        }
                        if (exportClusterEdges.size() != 1) {
                            for (const QRectF &e : exportClusterEdges)
                                QTextStream(stderr) << "cluster edges: chipRight=" << e.x() << " buttonY=" << e.y()
                                                    << " span=" << e.width() << " h=" << e.height() << '\n';
                            fail(QStringLiteral("the export chip or button shifted during export (%1 distinct layouts)")
                                .arg(exportClusterEdges.size()));
                            return;
                        }
                        // Every sampled video geometry from before the popover to the idle button.
                        if (exportVideoFrames.size() != 1 || exportVideoFrames.first().isEmpty()) {
                            fail(QStringLiteral("the video area moved or resized for export UI (%1 distinct geometries)")
                                .arg(exportVideoFrames.size()));
                            return;
                        }
                        root->setProperty("trayAvailable", true);
                        auto *player = root->findChild<QObject *>(QStringLiteral("previewPlayer"));
                        if (!player) { app.exit(1); return; }
                        QMetaObject::invokeMethod(player, "play");
                        QMetaObject::invokeMethod(root, "close");
                        if (root->property("visible").toBool() || player->property("playbackState").toInt() == 1) {
                            fail(QStringLiteral("exported editor did not hide and pause playback on close"));
                            return;
                        }
                        root->setProperty("visible", true);
                        root->setProperty("trayAvailable", false);
                        QMetaObject::invokeMethod(root, "close");
                        auto *capture = root->findChild<QObject *>(QStringLiteral("captureWindow"));
                        if (!capture || !capture->property("visible").toBool()) {
                            fail(QStringLiteral("closing without a tray did not retain capture controls"));
                            return;
                        }
                        QTimer quitProbe;
                        quitProbe.setInterval(60000);
                        if (!QObject::connect(root, SIGNAL(quitRequested()), &quitProbe, SLOT(start()))) {
                            app.exit(1);
                            return;
                        }
                        QMetaObject::invokeMethod(root, "requestQuit");
                        if (!quitProbe.isActive()) {
                            fail(QStringLiteral("exported idle shell could not quit"));
                            return;
                        }
                        QTextStream(stdout) << "PASS: editor File option and 24 FPS export selected trim; the Export button shows progress with Cancel, then a check and the saved size, and returns to Export again; the video never moved; close retains tray or capture controls and idle quit succeeds\n";
                        app.exit(0);
                    });
                    wait->start(50);
                });
                // Exercise the same handler as native FileDialog acceptance, without opening a system dialog.
                if (!QMetaObject::invokeMethod(preview, "exportToFile", Q_ARG(QUrl, output)))
                    fail(QStringLiteral("editor file acceptance handler is unavailable"));
            });
        });
        poll.start(50);
        return app.exec();
    }
    QTimer previewPoll;
    QElapsedTimer previewClock;
    bool playbackStarted = false;
    double playbackStartPosition = 0;
    bool playbackWrapArmed = false;
    if (parser.isSet(QStringLiteral("preview-test"))) {
        previewClock.start();
        QObject::connect(&previewPoll, &QTimer::timeout, &app, [&] {
            if (engine.rootObjects().isEmpty()) {
                app.exit(1);
                return;
            }
            auto *root = engine.rootObjects().first();
            auto *player = root->findChild<QObject *>(QStringLiteral("previewPlayer"));
            auto *trim = root->findChild<QObject *>(QStringLiteral("trimRange"));
            auto *play = root->findChild<QObject *>(QStringLiteral("playSelection"));
            auto *save = root->findChild<QObject *>(QStringLiteral("saveExport"));
            auto *select = root->findChild<QObject *>(QStringLiteral("selectCapture"));
            auto *fpsControl = root->findChild<QObject *>(QStringLiteral("exportFps"));
            if (!player || !trim || !play || !save || !select || !fpsControl || previewClock.elapsed() > 8000) {
                QTextStream(stderr) << "FAIL: preview objects missing or initial frame/playback did not become ready\n";
                app.exit(1);
                return;
            }
            const auto duration = player->property("duration").toLongLong();
            if (duration <= 0)
                return;
            if (!playbackStarted) {
                auto *output = root->findChild<QObject *>(QStringLiteral("previewVideoOutput"));
                auto *sink = output ? output->property("videoSink").value<QVideoSink *>() : nullptr;
                if (!sink) {
                    QTextStream(stderr) << "FAIL: initial preview video sink is missing\n";
                    app.exit(1);
                    return;
                }
                if (!sink->videoFrame().isValid() || player->property("playbackState").toInt() != 1)
                    return;
                QTextStream(stdout) << "PASS: preview shows a decoded frame and starts playing by itself\n";
                const auto start = QQmlProperty(trim, QStringLiteral("first.value")).read().toDouble();
                const auto end = QQmlProperty(trim, QStringLiteral("second.value")).read().toDouble();
                QTextStream(stdout) << "PREVIEW duration=" << duration << " trim=" << start << ',' << end
                                    << " export=" << save->property("enabled").toBool() << '\n';
                const bool restoring = parser.isSet(QStringLiteral("end-ms")) && !parser.isSet(QStringLiteral("save-preview-edit"));
                const auto expectedStart = restoring ? parser.value(QStringLiteral("start-ms")).toDouble() : 0.0;
                const auto expectedEnd = restoring ? parser.value(QStringLiteral("end-ms")).toDouble() : double(duration);
                const auto expectedFps = restoring ? parser.value(QStringLiteral("fps")).toInt() : 30;
                if (std::abs(start * duration - expectedStart) > 1 || std::abs(end * duration - expectedEnd) > 1 || !save->property("enabled").toBool()
                    || !select->property("enabled").toBool() || fpsControl->property("value").toInt() != expectedFps) {
                    QTextStream(stderr) << "FAIL: initial selection is not the entire clip\n";
                    app.exit(1);
                    return;
                }
                auto *firstHandle = QQmlProperty(trim, QStringLiteral("first")).read().value<QObject *>();
                if (!firstHandle) { app.exit(1); return; }
                firstHandle->setProperty("value", end);
                QMetaObject::invokeMethod(firstHandle, "moved");
                if (std::abs(QQmlProperty(trim, QStringLiteral("first.value")).read().toDouble() - start) > 0.000001) {
                    QTextStream(stderr) << "FAIL: empty trim gesture did not restore the valid selection\n";
                    app.exit(1);
                    return;
                }
                if (!checkTimelinePointer(root, trim, root->findChild<AppController *>(), player, expectedStart, expectedEnd)) {
                    QTextStream(stderr) << "FAIL: timeline pointer drag or independent seek did not reach its control\n";
                    app.exit(1);
                    return;
                }
                QTextStream(stdout) << "PASS: pointer drags both trim handles and rail seek preserves the trim interval\n";
                // The gestures above end, so the loop resumes; the user's pause must stick.
                QCoreApplication::processEvents();
                if (player->property("playbackState").toInt() != 1) {
                    QTextStream(stderr) << "FAIL: playback did not resume after trim and seek gestures\n";
                    app.exit(1);
                    return;
                }
                QMetaObject::invokeMethod(play, "clicked");
                if (player->property("playbackState").toInt() == 1) {
                    QTextStream(stderr) << "FAIL: Pause did not pause the looping preview\n";
                    app.exit(1);
                    return;
                }
                auto *controller = root->findChild<AppController *>();
                if (!controller) { app.exit(1); return; }
                // A selection ending at the clip's end must wrap back to its start
                // instead of stopping at end-of-media.
                controller->setTrim(duration - 600, duration);
                QMetaObject::invokeMethod(play, "clicked");
                playbackStartPosition = duration - 600;
                playbackStarted = true;
            } else if (player->property("position").toLongLong() > playbackStartPosition + 300) {
                playbackWrapArmed = true;
            } else if (playbackWrapArmed && player->property("playbackState").toInt() == 1
                       && player->property("position").toLongLong() < playbackStartPosition + 250) {
                QTextStream(stdout) << "PASS: user pause sticks; resumed playback loops the selection\n";
                const auto source = player->property("source");
                QMetaObject::invokeMethod(select, "clicked");
                auto *prompt = root->findChild<QObject *>(QStringLiteral("recordAgainPrompt"));
                if (!prompt) {
                    QTextStream(stderr) << "FAIL: unexported recording was not confirmed\n";
                    app.exit(1);
                    return;
                }
                QMetaObject::invokeMethod(prompt, "reject");
                if (player->property("source") != source || !select->property("enabled").toBool()) {
                    QTextStream(stderr) << "FAIL: cancelling re-record changed the clip\n";
                    app.exit(1);
                    return;
                }
                QTextStream(stdout) << "PASS: re-selection enabled; cancelling confirmation retains preview\n";
                // The header's ••• menu must open with a visible, full-width Diagnostics item.
                auto *menu = root->findChild<QObject *>(QStringLiteral("editorOverflowMenu"));
                if (!menu || !QMetaObject::invokeMethod(menu, "open")) { app.exit(1); return; }
                QCoreApplication::processEvents();
                auto *diagnostics = root->findChild<QQuickItem *>(QStringLiteral("menuDiagnostics"));
                const double menuWidth = menu->property("width").toDouble();
                const bool itemShown = diagnostics && diagnostics->isVisible() && diagnostics->width() >= 150
                    && diagnostics->height() > 0;
                if (!itemShown || menuWidth < 150) {
                    QTextStream(stderr) << "Menu evidence: width=" << menuWidth << " height=" << menu->property("height").toDouble()
                                        << " item=" << (diagnostics != nullptr)
                                        << " itemVisible=" << (diagnostics && diagnostics->isVisible())
                                        << " itemWidth=" << (diagnostics ? diagnostics->width() : -1) << '\n';
                    QTextStream(stderr) << "FAIL: the editor's More options menu opens without its Diagnostics item\n";
                    app.exit(1);
                    return;
                }
                QMetaObject::invokeMethod(menu, "close");
                QTextStream(stdout) << "PASS: More options menu shows Diagnostics\n";
                // The shortcut checks wait on the event loop, so the poll must not re-enter them.
                previewPoll.stop();
                auto *shortcutController = root->findChild<AppController *>();
                QTextStream shortcutOut(stdout);
                if (!shortcutController || !checkEditorShortcuts(root, shortcutController, player, shortcutOut)) {
                    app.exit(1);
                    return;
                }
                shortcutOut.flush();
                if (parser.isSet(QStringLiteral("save-preview-edit"))) {
                    auto *controller = root->findChild<AppController *>();
                    if (!controller) { app.exit(1); return; }
                    controller->setTrim(parser.value(QStringLiteral("start-ms")).toDouble(),
                                   parser.value(QStringLiteral("end-ms")).toDouble());
                    controller->setExportFps(parser.value(QStringLiteral("fps")).toInt());
                    QTextStream(stdout) << "SAVED_EDIT=" << controller->trimStart() << ',' << controller->trimEnd()
                                        << ',' << controller->exportFps() << '\n';
                }
                app.exit(0);
            }
        });
        previewPoll.start(50);
    }
    if (parser.isSet(QStringLiteral("smoke-test")))
        QTimer::singleShot(2000, &app, &QCoreApplication::quit);
    return app.exec();
}
