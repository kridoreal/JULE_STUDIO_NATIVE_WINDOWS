#include "games/voting/voting_engine.h"

#include <QSignalSpy>
#include <QtTest>

class VotingEngineTest final : public QObject
{
    Q_OBJECT

private slots:
    void startRequiresTwoOptions();
    void votesCanBeChangedAndAreCountedOncePerUser();
    void emitsOneIdempotentCloudRewardPerIdentity();
    void stopReportsTiesAndKeepsResultsVisible();
    void newSessionCancelsOldResultReset();
};

void VotingEngineTest::startRequiresTwoOptions()
{
    jule::games::VotingEngine engine;
    const auto invalid = engine.start(" one ");
    QVERIFY(!invalid.success);
    QVERIFY(!engine.isActive());
    QCOMPARE(engine.publicState().value("mode").toString(), QString("dashboard"));

    const auto started = engine.start(" Alpha, , Beta ");
    QVERIFY(started.success);
    QCOMPARE(started.options, QStringList({"alpha", "beta"}));
    QCOMPARE(engine.publicState().value("mode").toString(), QString("voting"));
}

void VotingEngineTest::votesCanBeChangedAndAreCountedOncePerUser()
{
    jule::games::VotingEngine engine;
    engine.start("alpha,beta");

    QVERIFY(!engine.castVote("viewer", "not a choice"));
    QVERIFY(engine.castVote("viewer", "I choose alpha!"));
    QVERIFY(engine.castVote("viewer", "beta"));
    QVERIFY(engine.castVote("another-viewer", "alpha"));

    const QVariantMap state = engine.publicState();
    const QVariantMap tally = state.value("tally").toMap();
    QCOMPARE(tally.value("alpha").toInt(), 1);
    QCOMPARE(tally.value("beta").toInt(), 1);
}

void VotingEngineTest::emitsOneIdempotentCloudRewardPerIdentity()
{
    jule::games::VotingEngine engine;
    QSignalSpy rewards(&engine, &jule::games::VotingEngine::pointReward);
    QVERIFY(rewards.isValid());
    QVERIFY(engine.start("alpha,beta").success);
    const QVariantMap identity{
        {"platform", "tiktok"},
        {"platformUserId", "viewer-123"},
        {"username", "viewer"},
        {"displayName", "Viewer"}
    };
    QVERIFY(engine.castVote("viewer", "alpha", identity));
    QVERIFY(engine.castVote("viewer", "beta", identity));
    QCOMPARE(rewards.size(), 1);
    const QVariantMap reward = rewards.first().first().toMap();
    QCOMPARE(reward.value("amount").toInt(), 2);
    QCOMPARE(reward.value("source").toString(), QString("vote"));
    QVERIFY(!reward.value("idempotencyKey").toString().isEmpty());
    QCOMPARE(reward.value("identity").toMap()
                 .value("platformUserId").toString(), QString("viewer-123"));
}

void VotingEngineTest::stopReportsTiesAndKeepsResultsVisible()
{
    jule::games::VotingEngine engine;
    QSignalSpy stateChanges(&engine, &jule::games::VotingEngine::stateChanged);
    QVERIFY(engine.start("alpha,beta").success);
    QVERIFY(engine.castVote("one", "alpha"));
    QVERIFY(engine.castVote("two", "beta"));

    const auto result = engine.stop();
    QVERIFY(result.success);
    QCOMPARE(result.totalVotes, 2);
    QCOMPARE(result.winners, QStringList({"alpha", "beta"}));
    QVERIFY(result.message.contains("Hasilnya seri"));
    QVERIFY(!engine.isActive());
    QVERIFY(engine.isShowingFinalResult());
    QCOMPARE(engine.publicState().value("mode").toString(), QString("voting"));

    engine.dismissFinalResult();
    QVERIFY(!engine.isShowingFinalResult());
    QCOMPARE(engine.publicState().value("mode").toString(), QString("dashboard"));
    QVERIFY(stateChanges.count() >= 5);
}

void VotingEngineTest::newSessionCancelsOldResultReset()
{
    jule::games::VotingEngine engine;
    QVERIFY(engine.start("alpha,beta").success);
    QVERIFY(engine.stop().success);
    QVERIFY(engine.isShowingFinalResult());

    QVERIFY(engine.start("gamma,delta").success);
    QVERIFY(engine.isActive());
    QCOMPARE(engine.publicState().value("options").toStringList(),
             QStringList({"gamma", "delta"}));
    QVERIFY(!engine.isShowingFinalResult());
}

QTEST_GUILESS_MAIN(VotingEngineTest)

#include "voting_engine_test.moc"
