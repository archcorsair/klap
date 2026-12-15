#include "previewframes.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QProcess>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>
#include <functional>

namespace {
bool waitUntil(const std::function<bool()> &condition, int timeoutMs = 10000)
{
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < timeoutMs) {
        QCoreApplication::processEvents();
        QThread::msleep(5);
    }
    return condition();
}

QByteArray hash(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256);
}
}

int main(int argc, char **argv)
{
    QTemporaryDir work;
    if (!work.isValid())
        return 1;
    qputenv("TMPDIR", work.path().toUtf8());
    QCoreApplication app(argc, argv);
    const QString source = work.filePath(QStringLiteral("fixture.mp4"));
    QProcess fixture;
    fixture.start(QStringLiteral("ffmpeg"), {
        QStringLiteral("-nostdin"), QStringLiteral("-v"), QStringLiteral("error"),
        QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"), QStringLiteral("color=red:s=320x240:r=10:d=2"),
        QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"), QStringLiteral("color=green:s=320x240:r=10:d=2"),
        QStringLiteral("-filter_complex"), QStringLiteral("[0:v][1:v]concat=n=2:v=1:a=0"),
        QStringLiteral("-c:v"), QStringLiteral("libx264"), QStringLiteral("-threads"), QStringLiteral("1"), source
    });
    if (!fixture.waitForFinished(10000) || fixture.exitCode() != 0) {
        QTextStream(stderr) << fixture.readAllStandardError();
        return 1;
    }
    const auto originalHash = hash(source);
    PreviewFrames frames;
    frames.setSource(QUrl::fromLocalFile(source));
    frames.setDurationMs(4000);
    frames.setActive(true);
    if (!waitUntil([&] { return frames.frames().size() == 8; })) {
        QTextStream(stderr) << "FAIL: eight real thumbnails were not generated\n";
        return 1;
    }
    const QString firstCache = QFileInfo(frames.frames().first().toUrl().toLocalFile()).absolutePath();
    for (int i = 0; i < 8; ++i) {
        const QImage image(frames.frames()[i].toUrl().toLocalFile());
        if (image.isNull() || image.width() > 160 || image.height() > 90
            || image.width() <= 0 || image.height() <= 0)
            return 1;
        const auto pixel = image.pixelColor(image.width() / 2, image.height() / 2);
        if ((i < 4 && (pixel.red() < 200 || pixel.green() > 50))
            || (i >= 4 && (pixel.green() < 100 || pixel.red() > 50))) {
            QTextStream(stderr) << "FAIL: thumbnails did not sample their actual source positions\n";
            return 1;
        }
    }
    frames.setActive(false);
    if (!frames.frames().isEmpty() || QFileInfo::exists(firstCache))
        return 1;
    frames.setActive(true);
    if (!waitUntil([&] { return frames.frames().size() == 8; }))
        return 1;
    const QString secondCache = QFileInfo(frames.frames().first().toUrl().toLocalFile()).absolutePath();
    frames.setSource(QUrl(QStringLiteral("https://example.invalid/fixture.mp4")));
    if (!frames.frames().isEmpty() || QFileInfo::exists(secondCache))
        return 1;

    // Deterministically interrupt an in-flight subprocess, then resume using the
    // real backend. The fake command has no descendants and writes only our marker.
    const QByteArray originalPath = qgetenv("PATH");
    const QString backend = work.filePath(QStringLiteral("backend"));
    QDir().mkpath(backend);
    const QString marker = work.filePath(QStringLiteral("started"));
    QFile delayed(backend + QStringLiteral("/ffmpeg"));
    if (!delayed.open(QIODevice::WriteOnly)
        || delayed.write("#!/bin/sh\nprintf started > \"$KLAP_THUMBNAIL_MARKER\"\nexec sleep 30\n") <= 0)
        return 1;
    delayed.close();
    if (!delayed.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner))
        return 1;
    qputenv("KLAP_THUMBNAIL_MARKER", marker.toUtf8());
    qputenv("PATH", backend.toUtf8() + ':' + originalPath);
    frames.setSource(QUrl::fromLocalFile(source));
    if (!waitUntil([&] { return QFileInfo::exists(marker); }, 3000))
        return 1;
    frames.setActive(false);
    frames.setSource(QUrl::fromLocalFile(work.filePath(QStringLiteral("missing.mp4"))));
    qputenv("PATH", originalPath);
    frames.setSource(QUrl::fromLocalFile(source));
    frames.setActive(true);
    if (!waitUntil([&] { return frames.frames().size() == 8; }) || hash(source) != originalHash)
        return 1;
    const QString finalCache = QFileInfo(frames.frames().first().toUrl().toLocalFile()).absolutePath();
    frames.setDurationMs(0);
    if (!frames.frames().isEmpty() || QFileInfo::exists(finalCache))
        return 1;
    QTextStream(stdout) << "PASS: eight actual bounded stills, temporary cache cleanup, inactive/source cancellation, safe restart and source preservation\n";
    return 0;
}
