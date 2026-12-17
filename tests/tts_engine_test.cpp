#include "games/tts/tts_engine.h"

#include <QtTest>

class TtsEngineTest final : public QObject
{
    Q_OBJECT

private slots:
    void startsAnswersAndPauses();
    void awardsCorrectAnswers();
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
    const QVariantList leaderboard =
        engine.publicState().value("leaderboard").toList();
    QVERIFY(!leaderboard.isEmpty());
    QCOMPARE(leaderboard.first().toMap().value("username").toString(),
             QString("viewer"));
}

QTEST_GUILESS_MAIN(TtsEngineTest)

#include "tts_engine_test.moc"
