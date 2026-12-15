#include "appcontroller.h"
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>
#include <QTimer>
int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    QCoreApplication::setApplicationName("klap-export-failure-check");
    const auto args = app.arguments();
    const auto mode = args.at(1);
    const auto source = QUrl::fromLocalFile(args.at(2));
    const auto destination = args.at(3);
    const auto originalPath = args.at(4).toUtf8();
    AppController controller;
    int completions = 0;
    QObject::connect(&controller, &AppController::exportFinished, &app, [&](bool success, const QString &path) {
        ++completions;
        const QJsonObject result{{"completion", completions}, {"success", success},
            {"path", path}, {"unsaved", controller.unsaved()}, {"state", controller.stateName()},
            {"busy", controller.busy()}, {"source_preserved", controller.source() == source}};
        QTextStream(stdout) << QJsonDocument(result).toJson(QJsonDocument::Compact) << '\n';
        if (mode == "retry" && completions == 1) {
            qputenv("PATH", originalPath);
            QTimer::singleShot(0, &controller, [&] {
                controller.exportClip(QUrl::fromLocalFile(destination + ".retry.mp4"), 0, 500, 15, false);
            });
        } else {
            QCoreApplication::exit(0);
        }
    });
    QTimer::singleShot(0, &controller, [&] {
        controller.load(source);
        // Preferences persist across modes; fit-to-size modes must not leak into the others.
        controller.setExportQuality(AppController::ExportQuality::Balanced);
        controller.setExportMaxSizeMb(mode.startsWith("fit-") ? 1 : 0);
        const bool empty = mode == "empty";
        controller.exportClip(QUrl::fromLocalFile(destination), empty ? 970 : 0,
                         empty ? 980 : 500, 15, false);
        if (mode == "cancel-now")
            controller.cancelExport();
        if (mode == "cancel-running" || mode == "fit-cancel")
            QTimer::singleShot(100, &controller, &AppController::cancelExport);
    });
    QTimer::singleShot(5000, &app, [&] { app.exit(2); });
    return app.exec();
}
