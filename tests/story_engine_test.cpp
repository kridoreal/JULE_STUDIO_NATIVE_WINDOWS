#include "games/story/story_engine.h"

#include <QtTest>

class StoryEngineTest final : public QObject
{
    Q_OBJECT

private slots:
    void startsAndStopsStory();
};

void StoryEngineTest::startsAndStopsStory()
{
    jule::games::StoryEngine engine;
    QVERIFY(engine.start("Judul", "Petualangan",
                        "Kalimat pertama. Kalimat kedua!"));
    const QVariantMap state = engine.publicState();
    QCOMPARE(state.value("active").toBool(), true);
    QCOMPARE(state.value("totalSentences").toInt(), 2);
    engine.stop();
    QCOMPARE(engine.publicState().value("active").toBool(), false);
}

QTEST_GUILESS_MAIN(StoryEngineTest)

#include "story_engine_test.moc"
