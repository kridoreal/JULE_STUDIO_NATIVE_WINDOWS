#include "diagnostic_log.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

class DiagnosticLogTest final : public QObject
{
    Q_OBJECT

private slots:
    void cleanup();
    void recordsSeverityWithoutMessageContent();
    void rotatesAtTheSizeLimit();
    void removesExpiredLogs();
};

void DiagnosticLogTest::cleanup()
{
    qInstallMessageHandler(nullptr);
}

void DiagnosticLogTest::recordsSeverityWithoutMessageContent()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    jule::DiagnosticLog::initialize(directory.path());
    qWarning().noquote() << "private diagnostic payload";
    jule::DiagnosticLog::recordStartupFailure();

    QFile logFile(directory.filePath("diagnostics/diagnostics.log"));
    QVERIFY(logFile.open(QIODevice::ReadOnly));
    const QByteArray contents = logFile.readAll();
    QVERIFY(contents.contains("qt_warning"));
    QVERIFY(contents.contains("startup_failure"));
    QVERIFY(!contents.contains("private diagnostic payload"));
}

void DiagnosticLogTest::rotatesAtTheSizeLimit()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    jule::DiagnosticLog::initialize(directory.path());
    const QString logPath = directory.filePath("diagnostics/diagnostics.log");
    QFile logFile(logPath);
    QVERIFY(logFile.open(QIODevice::WriteOnly));
    QCOMPARE(logFile.write(QByteArray(1024 * 1024, 'x')), qint64(1024 * 1024));
    logFile.close();

    qWarning().noquote() << "rotation marker";

    QFile archive(logPath + ".1");
    QVERIFY(archive.exists());
    QCOMPARE(archive.size(), qint64(1024 * 1024));
    QVERIFY(logFile.open(QIODevice::ReadOnly));
    QVERIFY(logFile.readAll().contains("qt_warning"));
}

void DiagnosticLogTest::removesExpiredLogs()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const QString logDirectory = directory.filePath("diagnostics");
    QVERIFY(QDir().mkpath(logDirectory));
    const QDateTime expiredAt = QDateTime::currentDateTime().addDays(-15);
    for (const QString &name : {QStringLiteral("diagnostics.log"),
                                QStringLiteral("diagnostics.log.1")}) {
        QFile file(QDir(logDirectory).filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write("old log") > 0);
        QVERIFY(file.setFileTime(expiredAt, QFileDevice::FileModificationTime));
    }

    jule::DiagnosticLog::initialize(directory.path());

    QVERIFY(!QFileInfo::exists(QDir(logDirectory).filePath("diagnostics.log")));
    QVERIFY(!QFileInfo::exists(QDir(logDirectory).filePath("diagnostics.log.1")));
}

QTEST_GUILESS_MAIN(DiagnosticLogTest)

#include "diagnostic_log_test.moc"
