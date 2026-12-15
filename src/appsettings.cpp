#include "appsettings.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

int AppSettings::exportFps()
{
    const int fps = QSettings().value(QStringLiteral("export/fps"), 30).toInt();
    return fps >= 1 && fps <= 120 ? fps : 30;
}

bool AppSettings::saveExportFps(int fps)
{
    if (fps < 1 || fps > 120)
        return false;
    QSettings settings;
    settings.setValue(QStringLiteral("export/fps"), fps);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

namespace {
bool validQuality(int quality) { return quality >= 0 && quality <= 2; }
bool validMaxSizeMb(int megabytes) { return megabytes >= 0 && megabytes <= 1000; }
bool validScale(int percent) { return percent == 100 || percent == 75 || percent == 50; }

bool saveInt(const QString &key, int value)
{
    QSettings settings;
    settings.setValue(key, value);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

// Old builds stored "Fit size" as quality 3 with its target in export/targetMb. Treat that as
// Balanced plus a maximum size, write the result back and drop the old key.
void migrateLegacyExport()
{
    QSettings settings;
    if (settings.value(QStringLiteral("export/quality")).toInt() != 3)
        return;
    const int legacyTarget = settings.value(QStringLiteral("export/targetMb"), 10).toInt();
    settings.setValue(QStringLiteral("export/quality"), 1);
    if (!settings.contains(QStringLiteral("export/maxSizeMb")))
        settings.setValue(QStringLiteral("export/maxSizeMb"), validMaxSizeMb(legacyTarget) && legacyTarget > 0 ? legacyTarget : 10);
    settings.remove(QStringLiteral("export/targetMb"));
    settings.sync();
}
}

int AppSettings::exportQuality()
{
    migrateLegacyExport();
    const int quality = QSettings().value(QStringLiteral("export/quality"), 1).toInt();
    return validQuality(quality) ? quality : 1;
}

bool AppSettings::saveExportQuality(int quality)
{
    return validQuality(quality) && saveInt(QStringLiteral("export/quality"), quality);
}

int AppSettings::exportMaxSizeMb()
{
    migrateLegacyExport();
    const int megabytes = QSettings().value(QStringLiteral("export/maxSizeMb"), 0).toInt();
    return validMaxSizeMb(megabytes) ? megabytes : 0;
}

bool AppSettings::saveExportMaxSizeMb(int megabytes)
{
    return validMaxSizeMb(megabytes) && saveInt(QStringLiteral("export/maxSizeMb"), megabytes);
}

int AppSettings::exportScale()
{
    const int percent = QSettings().value(QStringLiteral("export/scale"), 100).toInt();
    return validScale(percent) ? percent : 100;
}

bool AppSettings::saveExportScale(int percent)
{
    return validScale(percent) && saveInt(QStringLiteral("export/scale"), percent);
}

QUrl AppSettings::exportFolder()
{
    const auto saved = QSettings().value(QStringLiteral("export/folder")).toString();
    if (!saved.isEmpty() && QFileInfo(saved).isDir())
        return QUrl::fromLocalFile(saved);
    auto fallback = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    if (!QFileInfo(fallback).isDir())
        fallback = QDir::homePath();
    return QUrl::fromLocalFile(fallback);
}

bool AppSettings::saveExportFolder(const QUrl &folder)
{
    if (!folder.isLocalFile() || !QFileInfo(folder.toLocalFile()).isDir())
        return false;
    QSettings settings;
    settings.setValue(QStringLiteral("export/folder"), folder.toLocalFile());
    settings.sync();
    return settings.status() == QSettings::NoError;
}
