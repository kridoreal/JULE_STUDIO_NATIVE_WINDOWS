#include "games/warzone/warzone_engine.h"

#include <QMetaObject>
#include <QSignalSpy>
#include <QtTest>

class WarzoneEngineTest final : public QObject
{
    Q_OBJECT

private slots:
    void lobbyJoinDeployAndReset();
    void emitsIdempotentHostedRewardsForLiveIdentity();
};

void WarzoneEngineTest::lobbyJoinDeployAndReset()
{
    jule::games::WarzoneEngine engine;
    QVERIFY(engine.start("Tester").success);
    QVERIFY(engine.join("Alpha").success);
    QVERIFY(engine.join("Beta").success);
    QCOMPARE(engine.publicState().value("status").toString(), QString("lobby"));
    for (int tick = 0; tick < 60; ++tick) {
        QVERIFY(QMetaObject::invokeMethod(&engine, "onTick", Qt::DirectConnection));
    }
    QCOMPARE(engine.publicState().value("status").toString(), QString("deploying"));
    QVERIFY(engine.stop("Tester").success);
    QCOMPARE(engine.publicState().value("status").toString(), QString("idle"));
}

void WarzoneEngineTest::emitsIdempotentHostedRewardsForLiveIdentity()
{
    jule::games::WarzoneEngine engine;
    QSignalSpy rewards(&engine, &jule::games::WarzoneEngine::pointReward);
    QVERIFY(rewards.isValid());
    QVERIFY(engine.start("Tester").success);
    QVERIFY(engine.join("Viewer", "youtube", "channel-123", "join-event-1").success);
    QVERIFY(engine.join("Another viewer", "tiktok", "viewer-456", "join-event-2").success);
    QCOMPARE(rewards.size(), 2);
    for (const QList<QVariant> &arguments : rewards) {
        const QVariantMap reward = arguments.first().toMap();
        QCOMPARE(reward.value("amount").toInt(), 10);
        QCOMPARE(reward.value("source").toString(), QString("warzone"));
        QVERIFY(!reward.value("idempotencyKey").toString().isEmpty());
    }

    for (int tick = 0; tick < 60 + 4 + 12 + 4 + 3; ++tick) {
        QVERIFY(QMetaObject::invokeMethod(&engine, "onTick", Qt::DirectConnection));
    }
    QCOMPARE(engine.publicState().value("status").toString(), QString("champion"));
    QCOMPARE(rewards.size(), 3);
    const QVariantMap championReward = rewards.last().first().toMap();
    QCOMPARE(championReward.value("amount").toInt(), 500);
    QCOMPARE(championReward.value("source").toString(), QString("warzone"));
    QVERIFY(!championReward.value("idempotencyKey").toString().isEmpty());
}

QTEST_GUILESS_MAIN(WarzoneEngineTest)

#include "warzone_engine_test.moc"
