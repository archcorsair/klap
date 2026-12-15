#include "appcontroller.h"
#include "desktoptray.h"
#include "windowlist.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QCryptographicHash>
#include <QDir>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QStandardPaths>
#include <QSystemTrayIcon>
#include <QTextStream>
#include <QThread>
#include <QTimer>

namespace {
bool activateInstance(const QString &serverName, const QByteArray &activationToken)
{
    // The lock is acquired before QML is loaded; allow a launching instance to
    // finish opening its activation socket before reporting a failure.
    for (int attempt = 0; attempt < 10; ++attempt) {
        QLocalSocket socket;
        socket.connectToServer(serverName);
        if (socket.waitForConnected(200)) {
            const auto token = activationToken.size() <= 8192
                ? QString::fromUtf8(activationToken) : QString();
            const auto request = QJsonDocument(QJsonObject{{QStringLiteral("token"), token}})
                                     .toJson(QJsonDocument::Compact) + '\n';
            socket.write(request);
            if ((socket.bytesToWrite() == 0 || socket.waitForBytesWritten(500))
                && (socket.bytesAvailable() > 0 || socket.waitForReadyRead(1500))
                && socket.readAll() == QByteArrayLiteral("ok\n"))
                return true;
            return false;
        }
        QThread::msleep(100);
    }
    return false;
}
}

int main(int argc, char *argv[])
{
    const auto activationToken = qgetenv("XDG_ACTIVATION_TOKEN");
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("klap"));
    QCoreApplication::setApplicationName(QStringLiteral("klap"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("Klap"));
    QGuiApplication::setDesktopFileName(QStringLiteral("com.archcorsair.klap"));
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/klap/packaging/com.archcorsair.klap.svg")));
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Record, trim and share a short screen video."));
    parser.addHelpOption();
    parser.addOption({QStringLiteral("check-capture-support"),
                      QStringLiteral("Check KDE capture authorization without windows or recording")});
    parser.addOption({QStringLiteral("list-windows"),
                      QStringLiteral("List pickable windows as JSON without opening windows")});
    parser.process(app);

    if (parser.isSet(QStringLiteral("check-capture-support"))) {
        // Keep this before storage locking/activation and all QML/tray creation.
        DesktopCapture capture;
        QObject::connect(&capture, &DesktopCapture::availabilityChanged, &app, [&] {
            if (!capture.available())
                return;
            QTextStream(stdout) << "KDE capture interface available\n";
            app.exit(0);
        });
        QTimer::singleShot(3000, &app, [&app] {
            QTextStream(stderr) << "KDE capture interface unavailable after registry initialization\n";
            app.exit(1);
        });
        return app.exec();
    }

    if (parser.isSet(QStringLiteral("list-windows"))) {
        // Same placement as above: no storage lock, QML or tray.
        WindowList list;
        QTimer settle;
        settle.setSingleShot(true);
        settle.setInterval(300);
        const auto print = [&] {
            QJsonArray array;
            for (const auto &window : list.windows()) {
                array.append(QJsonObject{{QStringLiteral("uuid"), QString::fromLatin1(window.uuid)},
                                         {QStringLiteral("title"), window.title},
                                         {QStringLiteral("appId"), window.appId},
                                         {QStringLiteral("x"), window.geometry.x()},
                                         {QStringLiteral("y"), window.geometry.y()},
                                         {QStringLiteral("width"), window.geometry.width()},
                                         {QStringLiteral("height"), window.geometry.height()}});
            }
            QTextStream(stdout) << QJsonDocument(array).toJson(QJsonDocument::Compact) << '\n';
            app.exit(0);
        };
        // Wait for the initial burst of windows and stacking order to settle.
        QObject::connect(&settle, &QTimer::timeout, &app, print);
        QObject::connect(&list, &WindowList::windowsChanged, &settle, qOverload<>(&QTimer::start));
        QObject::connect(&list, &WindowList::availabilityChanged, &settle, qOverload<>(&QTimer::start));
        QTimer::singleShot(3000, &app, [&] {
            if (list.available()) {
                print();
                return;
            }
            QTextStream(stderr) << "KDE window management interface unavailable after registry initialization\n";
            app.exit(1);
        });
        return app.exec();
    }

    const auto storage = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (!QDir().mkpath(storage)) {
        QTextStream(stderr) << "Cannot create Klap's recording directory.\n";
        return 1;
    }
    QLockFile lock(storage + QStringLiteral("/instance.lock"));
    const auto storageHash = QCryptographicHash::hash(storage.toUtf8(), QCryptographicHash::Sha256)
                                 .toHex().left(24);
    const QString serverName = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation)
                              + QStringLiteral("/klap-") + QString::fromLatin1(storageHash);
    if (!lock.tryLock(0)) {
        if (activateInstance(serverName, activationToken))
            return 0;
        QTextStream(stderr) << "Cannot activate Klap's existing instance or lock its recording directory.\n";
        return 1;
    }

    if (const int removed = AppController::purgeStaleCaptures())
        QTextStream(stderr) << "Removed " << removed << " unfinished capture(s) from an earlier session.\n";

    QLocalServer activationServer;
    activationServer.setSocketOptions(QLocalServer::UserAccessOption);
    // Only the storage-lock owner may remove a socket left by a crashed instance.
    QLocalServer::removeServer(serverName);
    if (!activationServer.listen(serverName)) {
        QTextStream(stderr) << "Cannot open Klap's activation socket: "
                            << activationServer.errorString() << '\n';
        return 1;
    }

    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed,
                     &app, [] { QCoreApplication::exit(2); }, Qt::QueuedConnection);
    const bool trayAvailable = QSystemTrayIcon::isSystemTrayAvailable();
    app.setQuitOnLastWindowClosed(!trayAvailable);
    engine.setInitialProperties({{QStringLiteral("trayAvailable"), trayAvailable}});
    engine.loadFromModule(QStringLiteral("Klap"), QStringLiteral("Main"));
    if (engine.rootObjects().isEmpty())
        return 2;
    const QPointer<QObject> root = engine.rootObjects().first();
    auto *controller = qobject_cast<AppController *>(root->property("controller").value<QObject *>());
    if (!controller) {
        QTextStream(stderr) << "Klap's desktop shell could not find the recording controller.\n";
        return 2;
    }
    DesktopTray tray(root, controller);
    QObject::connect(root, SIGNAL(quitRequested()), &app, SLOT(quit()));
    QObject::connect(&activationServer, &QLocalServer::newConnection, &app, [&] {
        while (auto *socket = activationServer.nextPendingConnection()) {
            socket->setParent(&activationServer);
            socket->setReadBufferSize(16384);
            QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            const auto activate = [socket, root] {
                if (socket->state() != QLocalSocket::ConnectedState)
                    return;
                if (!socket->canReadLine()) {
                    if (socket->bytesAvailable() >= 16384)
                        socket->abort();
                    return;
                }
                QJsonParseError error;
                const auto request = QJsonDocument::fromJson(socket->readLine(), &error);
                if (error.error != QJsonParseError::NoError || !request.isObject()) {
                    socket->abort();
                    return;
                }
                // Qt's Wayland requestActivate() consumes this token. Forward
                // launcher authority to the existing window before it requests focus.
                const auto token = request.object().value(QStringLiteral("token")).toString().toUtf8();
                if (!token.isEmpty())
                    qputenv("XDG_ACTIVATION_TOKEN", token);
                if (root && QMetaObject::invokeMethod(root, "showCapture"))
                    socket->write("ok\n");
                if (!token.isEmpty())
                    qunsetenv("XDG_ACTIVATION_TOKEN");
                socket->disconnectFromServer();
            };
            QObject::connect(socket, &QLocalSocket::readyRead, socket, activate);
            QTimer::singleShot(0, socket, activate);
            QTimer::singleShot(2000, socket, &QLocalSocket::abort);
        }
    });
    return app.exec();
}
