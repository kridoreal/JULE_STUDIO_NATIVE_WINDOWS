#include "app_paths.h"
#include "mainwindow.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QLockFile>
#include <QMessageBox>

#include <exception>
#include <stdexcept>

int main(int argc, char *argv[])
{
    QApplication application(argc, argv);
    QCoreApplication::setOrganizationName("JULE");
    QCoreApplication::setApplicationName("JULE Studio Native");
    QCoreApplication::setApplicationVersion(JULE_APP_VERSION);

    try {
        const QString appDataDirectory = jule::AppPaths::ensureAppDataDirectory();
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

        jule::MainWindow window(appDataDirectory);
        window.show();
        return application.exec();
    } catch (const std::exception &error) {
        QMessageBox::critical(
            nullptr,
            QObject::tr("JULE STUDIO could not start"),
            QString::fromUtf8(error.what()));
        return 1;
    }
}
