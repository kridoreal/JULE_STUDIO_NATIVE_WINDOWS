#include "app_paths.h"

#include <QDir>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

#include <stdexcept>

class AppPathsTest final : public QObject
{
    Q_OBJECT

private slots:
    void usesAnExplicitIsolatedDataDirectory();
    void rejectsRelativeTestDataDirectory();
};

void AppPathsTest::usesAnExplicitIsolatedDataDirectory()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const QByteArray previous = qgetenv("JULE_TEST_APP_DATA_DIR");
    const bool wasSet = qEnvironmentVariableIsSet("JULE_TEST_APP_DATA_DIR");
    const QString expected =
        temporaryDirectory.filePath("clean-profile").replace('/', '\\');
    qputenv("JULE_TEST_APP_DATA_DIR", expected.toUtf8());

    QString actual;
    QString error;
    try {
        actual = jule::AppPaths::ensureAppDataDirectory();
    } catch (const std::exception &exception) {
        error = QString::fromLocal8Bit(exception.what());
    }
    if (wasSet) qputenv("JULE_TEST_APP_DATA_DIR", previous);
    else qunsetenv("JULE_TEST_APP_DATA_DIR");

    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(QDir::cleanPath(actual), QDir::cleanPath(expected));
    QVERIFY(QFileInfo(actual).isDir());
}

void AppPathsTest::rejectsRelativeTestDataDirectory()
{
    const QByteArray previous = qgetenv("JULE_TEST_APP_DATA_DIR");
    const bool wasSet = qEnvironmentVariableIsSet("JULE_TEST_APP_DATA_DIR");
    qputenv("JULE_TEST_APP_DATA_DIR", "relative-test-profile");
    bool rejected = false;
    try {
        jule::AppPaths::ensureAppDataDirectory();
    } catch (const std::runtime_error &) {
        rejected = true;
    }
    if (wasSet) qputenv("JULE_TEST_APP_DATA_DIR", previous);
    else qunsetenv("JULE_TEST_APP_DATA_DIR");
    QVERIFY(rejected);
}

QTEST_GUILESS_MAIN(AppPathsTest)

#include "app_paths_test.moc"
