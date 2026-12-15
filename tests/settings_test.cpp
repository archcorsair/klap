#include "appsettings.h"
#include <QCoreApplication>
#include <QDir>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextStream>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir temp;
    if (!temp.isValid())
        return 1;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());
    QCoreApplication::setOrganizationName(QStringLiteral("klap-test"));
    QCoreApplication::setApplicationName(QStringLiteral("settings"));
    const auto folder = QUrl::fromLocalFile(temp.path());
    const bool valid = AppSettings::exportFps() == 30
        && AppSettings::saveExportFps(24) && AppSettings::exportFps() == 24
        && !AppSettings::saveExportFps(0) && AppSettings::exportFps() == 24
        && !AppSettings::saveExportFps(121)
        && AppSettings::saveExportFolder(folder) && AppSettings::exportFolder() == folder
        && !AppSettings::saveExportFolder(QUrl(QStringLiteral("https://example.test")))
        && !AppSettings::saveExportFolder(QUrl::fromLocalFile(temp.filePath("missing")));
    const bool exportOptions = AppSettings::exportQuality() == 1 && AppSettings::exportMaxSizeMb() == 0
        && AppSettings::exportScale() == 100
        && AppSettings::saveExportQuality(2) && AppSettings::exportQuality() == 2
        && !AppSettings::saveExportQuality(3) && !AppSettings::saveExportQuality(4) && !AppSettings::saveExportQuality(-1)
        && AppSettings::saveExportMaxSizeMb(25) && AppSettings::exportMaxSizeMb() == 25
        && AppSettings::saveExportMaxSizeMb(1000) && AppSettings::exportMaxSizeMb() == 1000
        && AppSettings::saveExportMaxSizeMb(0) && AppSettings::exportMaxSizeMb() == 0
        && !AppSettings::saveExportMaxSizeMb(-1) && !AppSettings::saveExportMaxSizeMb(1001)
        && AppSettings::saveExportScale(75) && AppSettings::exportScale() == 75
        && !AppSettings::saveExportScale(60) && AppSettings::exportScale() == 75;
    QSettings().setValue(QStringLiteral("export/quality"), 9);
    QSettings().setValue(QStringLiteral("export/maxSizeMb"), 5000);
    QSettings().setValue(QStringLiteral("export/scale"), 60);
    const bool optionFallbacks = AppSettings::exportQuality() == 1 && AppSettings::exportMaxSizeMb() == 0
        && AppSettings::exportScale() == 100;
    // Old builds stored Fit size as quality 3 plus export/targetMb.
    QSettings().setValue(QStringLiteral("export/quality"), 3);
    QSettings().setValue(QStringLiteral("export/targetMb"), 25);
    QSettings().remove(QStringLiteral("export/maxSizeMb"));
    const bool migrated = AppSettings::exportQuality() == 1 && AppSettings::exportMaxSizeMb() == 25
        && QSettings().value(QStringLiteral("export/quality")).toInt() == 1
        && QSettings().value(QStringLiteral("export/maxSizeMb")).toInt() == 25
        && !QSettings().contains(QStringLiteral("export/targetMb"));
    QSettings().setValue(QStringLiteral("export/quality"), 3);
    QSettings().remove(QStringLiteral("export/targetMb"));
    QSettings().remove(QStringLiteral("export/maxSizeMb"));
    const bool migratedDefault = AppSettings::exportMaxSizeMb() == 10 && AppSettings::exportQuality() == 1;
    QSettings().setValue(QStringLiteral("export/quality"), 3);
    QSettings().setValue(QStringLiteral("export/targetMb"), 40);
    QSettings().setValue(QStringLiteral("export/maxSizeMb"), 5);
    const bool migratedKeepsMax = AppSettings::exportMaxSizeMb() == 5 && AppSettings::exportQuality() == 1
        && !QSettings().contains(QStringLiteral("export/targetMb"));
    QSettings().setValue(QStringLiteral("export/maxSizeMb"), 0);
    QSettings().setValue(QStringLiteral("export/fps"), -5);
    QSettings().setValue(QStringLiteral("export/folder"), temp.filePath("missing"));
    const bool fallbacks = AppSettings::exportFps() == 30
        && QDir(AppSettings::exportFolder().toLocalFile()).exists();
    QTextStream(stdout) << (valid && fallbacks && exportOptions && optionFallbacks && migrated && migratedDefault && migratedKeepsMax ? "PASS" : "FAIL") << " settings persistence, validation and fallbacks\n";
    return valid && fallbacks && exportOptions && optionFallbacks && migrated && migratedDefault && migratedKeepsMax ? 0 : 1;
}
