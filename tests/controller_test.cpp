#include "appcontroller.h"
#include "appsettings.h"
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>

namespace {
int failure(const char *message)
{
    QTextStream(stderr) << "FAIL: " << message << '\n';
    return 1;
}

bool writeFixture(const QString &path)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write("fixture") == 7;
}

// Records one synthetic clip and returns its scratch path, or an empty string.
QString recordClip(AppController &controller)
{
    QString path;
    QEventLoop loop;
    QObject::connect(&controller, &AppController::captureFinished, &loop, [&](const QString &finished) {
        path = finished;
        loop.quit();
    });
    QTimer::singleShot(15000, &loop, &QEventLoop::quit);
    if (!controller.recordSyntheticClip())
        return {};
    loop.exec();
    return path;
}
}

int main(int argc, char **argv)
{
    QTemporaryDir temp;
    if (!temp.isValid())
        return 1;
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("XDG_DATA_HOME", temp.filePath("data").toUtf8());
    qputenv("XDG_CONFIG_HOME", temp.filePath("config").toUtf8());
    qputenv("XDG_CACHE_HOME", temp.filePath("cache").toUtf8());
    QGuiApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("klap-test"));
    QCoreApplication::setApplicationName(QStringLiteral("controller"));
    if (!AppSettings::saveExportFps(24))
        return failure("cannot save export FPS default");

    const QString external = temp.filePath("external.mp4");
    const QString stale = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
        + QStringLiteral("/captures/stale.mp4");
    const QString unrelated = QFileInfo(stale).absolutePath() + QStringLiteral("/notes.txt");
    if (!writeFixture(external) || !writeFixture(stale) || !writeFixture(unrelated))
        return failure("cannot write fixtures");
    if (AppController::purgeStaleCaptures() != 1 || QFile::exists(stale) || !QFile::exists(unrelated))
        return failure("startup purge must remove only leftover MP4 captures");

    QString first;
    {
        AppController controller;
        QSignalSpy states(&controller, &AppController::stateChanged);
        QSignalSpy statuses(&controller, &AppController::statusChanged);
        controller.load(QUrl::fromLocalFile(external));
        controller.setDuration(1000);
        if (controller.state() != AppController::State::Ready || controller.exportFps() != 24
            || !controller.unsaved() || states.count() != 1 || statuses.count() != 1)
            return failure("loading an external file must open it unsaved with the default FPS");
        QSignalSpy diagnostics(&controller, &AppController::diagnosticsChanged);
        controller.setTrim(100, 900);
        if (states.count() != 1 || diagnostics.count() != 0)
            return failure("trim edits must not emit state or diagnostics changes");

        first = recordClip(controller);
        if (first.isEmpty() || !QFile::exists(first) || !QFile::exists(external)
            || controller.source() != QUrl::fromLocalFile(first) || controller.trimStart() != 0)
            return failure("a capture must replace a loaded file without deleting it");

        const QString second = recordClip(controller);
        if (second.isEmpty() || QFile::exists(first) || !QFile::exists(second))
            return failure("a new capture must delete the clip it replaces");
        first = second;

        controller.discard();
        if (QFile::exists(second) || !controller.source().isEmpty() || controller.unsaved()
            || controller.state() != AppController::State::Idle)
            return failure("discard must delete the owned capture and return to idle");

        first = recordClip(controller);
        if (first.isEmpty())
            return failure("could not record after discarding");
    }
    if (QFile::exists(first) || !QFile::exists(external))
        return failure("exiting must delete the owned capture and keep external files");
    QTextStream(stdout) << "PASS: purge scope, external files kept, captures replaced/discarded/removed on exit, quiet edit signals\n";
    return 0;
}
