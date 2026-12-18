#pragma once

#include <QString>

namespace jule {

struct LegacySettingsImportResult
{
    int importedFields = 0;
    bool wouldChange = false;
    bool applied = false;
    QString backupPath;
};

class LegacySettingsImporter final
{
public:
    static LegacySettingsImportResult importFile(
        const QString &legacyFilePath,
        const QString &settingsFilePath,
        bool dryRun = false);
};

} // namespace jule
