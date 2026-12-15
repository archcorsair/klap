#pragma once

#include <QUrl>

namespace AppSettings {
int exportFps();
bool saveExportFps(int fps);
// Quality is the integer of AppController::ExportQuality (0 Small .. 2 High).
int exportQuality();
bool saveExportQuality(int quality);
// Maximum output size in megabytes (1 MB = 1,000,000 bytes): 0 = no limit, else 1-1000.
// Settings written by older builds (quality 3 "Fit size" plus targetMb) are migrated on load.
int exportMaxSizeMb();
bool saveExportMaxSizeMb(int megabytes);
// Output scale in percent: 100, 75 or 50.
int exportScale();
bool saveExportScale(int percent);
QUrl exportFolder();
bool saveExportFolder(const QUrl &folder);
}
