#include "games/quiz/quiz_engine.h"

#include <QtTest>

class QuizEngineTest final : public QObject
{
    Q_OBJECT

private slots:
    void rejectsQuestionSetsWithoutValidAnswers();
    void publishesQuestionAndAwardsRankedLocalScores();
    void ignoresDuplicateWinnersAndStopsCleanly();
};

void QuizEngineTest::rejectsQuestionSetsWithoutValidAnswers()
{
    jule::games::QuizEngine engine;
    const auto result = engine.start({
        QVariantMap{{"clue", "short answer"}, {"answer", "a"}},
        QVariantMap{{"clue", "missing answer"}}
    });
    QVERIFY(!result.success);
    QVERIFY(!engine.isActive());
}

void QuizEngineTest::publishesQuestionAndAwardsRankedLocalScores()
{
    jule::games::QuizEngine engine;
    QVERIFY(engine.start({
        QVariantMap{
            {"no", 7},
            {"clue", "A yellow fruit"},
            {"answer", "Ba-na-na"}
        }
    }).success);

    const QVariantMap question = engine.publicState();
    QCOMPARE(question.value("mode").toString(), QString("game"));
    QCOMPARE(question.value("type").toString(), QString("timerStart"));
    QCOMPARE(question.value("no").toInt(), 7);
    QCOMPARE(question.value("answerLength").toInt(), 8);

    const auto first = engine.checkAnswer("Alice", "banana!");
    QVERIFY(first.correct);
    QCOMPARE(first.points, 5);
    QCOMPARE(first.rank, 1);
    const auto second = engine.checkAnswer("Bob", "I think it is banana");
    QVERIFY(second.correct);
    QCOMPARE(second.points, 3);
    QCOMPARE(second.rank, 2);
}

void QuizEngineTest::ignoresDuplicateWinnersAndStopsCleanly()
{
    jule::games::QuizEngine engine;
    QVERIFY(engine.start({
        QVariantMap{{"clue", "A pet that meows"}, {"answer", "cat"}}
    }).success);

    QVERIFY(engine.checkAnswer("  Alice ", "cat").correct);
    QVERIFY(!engine.checkAnswer("alice", "cat").correct);
    const auto stopped = engine.stop();
    QVERIFY(stopped.success);
    QVERIFY(!engine.isActive());
    QVERIFY(!engine.hasVisibleState());
    QCOMPARE(engine.publicState().value("mode").toString(), QString("dashboard"));
}

QTEST_GUILESS_MAIN(QuizEngineTest)

#include "quiz_engine_test.moc"
