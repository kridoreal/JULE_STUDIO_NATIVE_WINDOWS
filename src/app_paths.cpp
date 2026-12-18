#include "app_paths.h"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

#include <stdexcept>

namespace jule {

QString AppPaths::ensureAppDataDirectory()
{
    const QString testDirectory =
        qEnvironmentVariable("JULE_TEST_APP_DATA_DIR").trimmed();
    QString path;
    if (!testDirectory.isEmpty()) {
        const QFileInfo overrideInfo(testDirectory);
        if (!overrideInfo.isAbsolute()) {
            throw std::runtime_error(
                "JULE_TEST_APP_DATA_DIR must be an absolute path.");
        }
        path = overrideInfo.absoluteFilePath();
    } else {
        path = QStandardPaths::writableLocation(
            QStandardPaths::AppLocalDataLocation);
    }

    if (path.isEmpty()) {
        throw std::runtime_error("Windows did not provide an application data directory.");
    }

    QDir directory;
    if (!directory.mkpath(path)) {
        throw std::runtime_error("Could not create the application data directory.");
    }

    return QDir::cleanPath(path);
}

} // namespace jule
