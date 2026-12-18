#include "live_bridge_manager.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

class LiveBridgeManagerTest final : public QObject
{
    Q_OBJECT

private slots:
    void reportsUnexpectedProcessExit();
    void ignoresRequestedProcessExit();
    void restartsExitedSidecarAndStopsRetryingOnManualStop();
    void reportsProviderReconnectState();
};

void LiveBridgeManagerTest::reportsUnexpectedProcessExit()
{
    jule::LiveBridgeManager manager;
    QSignalSpy errors(&manager, &jule::LiveBridgeManager::errorOccurred);
    QVERIFY(errors.isValid());

    QVERIFY(QMetaObject::invokeMethod(
        &manager,
        "handleProcessFinished",
        Qt::DirectConnection,
        Q_ARG(int, 17),
        Q_ARG(QProcess::ExitStatus, QProcess::CrashExit)));

    QCOMPARE(manager.status(), QString("restarting"));
    QVERIFY(manager.lastError().contains(QStringLiteral("crash")));
    QCOMPARE(errors.size(), 1);
    QCOMPARE(errors.first().at(1).toString(), manager.lastError());
    manager.stop();
}

void LiveBridgeManagerTest::ignoresRequestedProcessExit()
{
    jule::LiveBridgeManager manager;
    QSignalSpy errors(&manager, &jule::LiveBridgeManager::errorOccurred);
    QVERIFY(errors.isValid());
    manager.stop();

    QVERIFY(QMetaObject::invokeMethod(
        &manager,
        "handleProcessFinished",
        Qt::DirectConnection,
        Q_ARG(int, 0),
        Q_ARG(QProcess::ExitStatus, QProcess::NormalExit)));

    QCOMPARE(manager.status(), QString("idle"));
    QVERIFY(manager.lastError().isEmpty());
    QVERIFY(errors.isEmpty());
}

void LiveBridgeManagerTest::restartsExitedSidecarAndStopsRetryingOnManualStop()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString fakeNodePath =
        QDir(QCoreApplication::applicationDirPath())
            .filePath(QStringLiteral("LiveBridgeFakeNode.exe"));
    QVERIFY(QFileInfo::exists(fakeNodePath));
    const QString counterPath =
        QDir(directory.path()).filePath(QStringLiteral("launch-count.txt"));
    const QByteArray previousCounterPath =
        qgetenv("JULE_FAKE_NODE_COUNTER");
    qputenv(
        "JULE_FAKE_NODE_COUNTER",
        QDir::toNativeSeparators(counterPath).toLocal8Bit());

    jule::LiveBridgeManager manager(
        fakeNodePath,
        QStringLiteral("unused-live-bridge.js"));
    QSignalSpy errors(&manager, &jule::LiveBridgeManager::errorOccurred);
    QVERIFY(errors.isValid());
    QVERIFY(manager.start(QStringLiteral("youtube"), QStringLiteral("channel")));

    const auto launchCount = [&counterPath] {
        QFile file(counterPath);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return 0;
        bool valid = false;
        const int count = file.readAll().trimmed().toInt(&valid);
        return valid ? count : 0;
    };
    QTRY_VERIFY_WITH_TIMEOUT(launchCount() >= 2, 8000);
    QVERIFY(errors.count() >= 1);
    manager.stop();
    const int countAfterStop = launchCount();
    QTest::qWait(2200);
    QCOMPARE(launchCount(), countAfterStop);
    QCOMPARE(manager.status(), QString("idle"));

    if (previousCounterPath.isNull()) {
        qunsetenv("JULE_FAKE_NODE_COUNTER");
    } else {
        qputenv("JULE_FAKE_NODE_COUNTER", previousCounterPath);
    }
}

void LiveBridgeManagerTest::reportsProviderReconnectState()
{
    const QByteArray previousMode = qgetenv("JULE_FAKE_NODE_MODE");
    qputenv("JULE_FAKE_NODE_MODE", "retry");
    const QString fakeNodePath =
        QDir(QCoreApplication::applicationDirPath())
            .filePath(QStringLiteral("LiveBridgeFakeNode.exe"));
    jule::LiveBridgeManager manager(
        fakeNodePath,
        QStringLiteral("unused-live-bridge.js"));
    QVERIFY(manager.start(QStringLiteral("youtube"), QStringLiteral("video")));
    QTRY_COMPARE_WITH_TIMEOUT(manager.status(), QString("reconnecting"), 3000);
    QCOMPARE(manager.lastError(), QString("temporary outage"));
    manager.stop();
    QCOMPARE(manager.status(), QString("idle"));
    QVERIFY(manager.lastError().isEmpty());

    if (previousMode.isNull()) {
        qunsetenv("JULE_FAKE_NODE_MODE");
    } else {
        qputenv("JULE_FAKE_NODE_MODE", previousMode);
    }
}

QTEST_GUILESS_MAIN(LiveBridgeManagerTest)

#include "live_bridge_manager_test.moc"
