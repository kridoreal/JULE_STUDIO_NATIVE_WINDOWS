#include "app_paths.h"
#include "diagnostic_log.h"
#include "legacy_settings_importer.h"
#include "mainwindow.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QLockFile>
#include <QMessageBox>
#include <QStringList>

#include <exception>
#include <stdexcept>

int main(int argc, char *argv[])
{
    QApplication application(argc, argv);
    QCoreApplication::setOrganizationName("JULE");
    QCoreApplication::setApplicationName("JULE Studio Native");
    QCoreApplication::setApplicationVersion(JULE_APP_VERSION);

    const QStringList arguments = application.arguments();
    const int importArgument = arguments.indexOf("--import-legacy-settings");
    const bool dryRun = arguments.contains("--dry-run");
    if ((importArgument >= 0 &&
         (importArgument + 1 >= arguments.size() ||
          arguments.at(importArgument + 1).startsWith("--"))) ||
        (dryRun && importArgument < 0)) {
        QMessageBox::critical(
            nullptr,
            QObject::tr("Invalid migration command"),
            QObject::tr(
                "Use --import-legacy-settings with an absolute path to "
                "jule-feature-data.json; optionally add --dry-run."));
        return 2;
    }

    try {
        const QString appDataDirectory = jule::AppPaths::ensureAppDataDirectory();
        jule::DiagnosticLog::initialize(appDataDirectory);
        QLockFile instanceLock(QDir(appDataDirectory).filePath("application.lock"));
        if (!instanceLock.tryLock(0)) {
            if (instanceLock.error() == QLockFile::LockFailedError) {
                QMessageBox::information(
                    nullptr,
                    QObject::tr("JULE STUDIO is already running"),
                    QObject::tr("The native application already has an active instance."));
                return 0;
            }
            throw std::runtime_error("Could not acquire the application instance lock.");
        }

        if (importArgument >= 0) {
            const QString legacyPath = arguments.at(importArgument + 1);
            const auto result = jule::LegacySettingsImporter::importFile(
                legacyPath,
                QDir(appDataDirectory).filePath("settings.json"),
                dryRun);
            QString message = QObject::tr(
                "%1 compatible setting(s) found. No secrets or feature history "
                "were imported.")
                .arg(result.importedFields);
            if (dryRun) {
                message += result.wouldChange
                    ? QObject::tr("\nDry run: settings would change; nothing was written.")
                    : QObject::tr("\nDry run: no changes are needed.");
            } else if (result.applied) {
                message += QObject::tr("\nSettings imported.");
                if (!result.backupPath.isEmpty()) {
                    message += QObject::tr("\nPrevious settings backed up to:\n%1")
                        .arg(result.backupPath);
                }
            } else {
                message += QObject::tr("\nNo changes were needed.");
            }
            QMessageBox::information(
                nullptr, QObject::tr("JULE settings migration"), message);
            return 0;
        }

        jule::MainWindow window(appDataDirectory);
        window.show();
        return application.exec();
    } catch (const std::exception &error) {
        jule::DiagnosticLog::recordStartupFailure();
        QMessageBox::critical(
            nullptr,
            QObject::tr("JULE STUDIO could not start"),
            QString::fromUtf8(error.what()));
        return 1;
    }
}
