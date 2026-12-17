#include "app_paths.h"

#include <QDir>
#include <QStandardPaths>

#include <stdexcept>

namespace jule {

QString AppPaths::ensureAppDataDirectory()
{
    const QString path = QStandardPaths::writableLocation(
        QStandardPaths::AppLocalDataLocation);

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
