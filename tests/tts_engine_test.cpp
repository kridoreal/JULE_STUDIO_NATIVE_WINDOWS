#include "games/tts/tts_engine.h"

#include <QtTest>

#include <algorithm>

class TtsEngineTest final : public QObject
{
    Q_OBJECT

private slots:
    void startsAnswersAndPauses();
    void awardsCorrectAnswers();
    void capsRoundsAtTen();
};

void TtsEngineTest::startsAnswersAndPauses()
{
    jule::games::TtsEngine engine;
    const auto started = engine.start("makanan indonesia");
    QVERIFY(started.success);
    QVERIFY(engine.isActive());
    QCOMPARE(engine.publicState().value("status").toString(),
             QString("round_playing"));
    QVERIFY(!engine.publicState().value("answers").toList().isEmpty());
    QVERIFY(engine.pause().success);
    QCOMPARE(engine.publicState().value("status").toString(),
             QString("paused"));
    QVERIFY(engine.resume().success);
    QVERIFY(engine.stop().success);
    QVERIFY(!engine.isActive());
}

void TtsEngineTest::awardsCorrectAnswers()
{
    jule::games::TtsEngine engine;
    QVERIFY(engine.start("makanan indonesia").success);
    const auto answer = engine.processChatAnswer("viewer", "SATE");
    QVERIFY(answer.correct);
    QCOMPARE(answer.username, QString("viewer"));
    QCOMPARE(answer.answer, QString("SATE"));
    const QVariantMap overlay = engine.overlayState();
    QCOMPARE(overlay.value("mode").toString(), QString("tts"));
    QCOMPARE(overlay.value("type").toString(), QString("tts_success"));
    const QVariantList words = overlay.value("words").toList();
    QVERIFY(std::any_of(words.cbegin(), words.cend(), [](const QVariant &entry) {
        const QVariantMap word = entry.toMap();
        return word.value("answer").toString() == QString("SATE") &&
               word.value("solved").toBool();
    }));
    QVERIFY(std::none_of(words.cbegin(), words.cend(), [](const QVariant &entry) {
        return !entry.toMap().value("solved").toBool() &&
               entry.toMap().contains("answer");
    }));
    const QVariantList leaderboard =
        engine.publicState().value("leaderboard").toList();
    QVERIFY(!leaderboard.isEmpty());
    QCOMPARE(leaderboard.first().toMap().value("username").toString(),
             QString("viewer"));
}

void TtsEngineTest::capsRoundsAtTen()
{
    jule::games::TtsEngine engine;
    QVERIFY(engine.start("makanan indonesia").success);
    for (int round = 1; round < 10; ++round) {
        QVERIFY(engine.nextRound().success);
    }
    QCOMPARE(engine.publicState().value("round").toInt(), 10);
    const auto limit = engine.nextRound();
    QVERIFY(!limit.success);
    QCOMPARE(limit.reason, QString("tts_round_limit"));
    QCOMPARE(engine.publicState().value("round").toInt(), 10);
    QVERIFY(engine.stop().success);
}

QTEST_GUILESS_MAIN(TtsEngineTest)

#include "tts_engine_test.moc"
