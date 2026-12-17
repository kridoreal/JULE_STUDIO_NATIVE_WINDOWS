#include "games/interaction_war/interaction_war_engine.h"

#include <QSignalSpy>
#include <QtTest>

class InteractionWarEngineTest final : public QObject
{
    Q_OBJECT

private slots:
    void processesAndDeduplicatesCommands();
};

void InteractionWarEngineTest::processesAndDeduplicatesCommands()
{
    jule::games::InteractionWarEngine engine;
    QSignalSpy events(&engine, &jule::games::InteractionWarEngine::eventOccurred);
    QVERIFY(events.isValid());
    const auto first =
        engine.processCommand("!sandal @target", "viewer", "event-1");
    QVERIFY(first.success);
    QCOMPARE(first.event.value("itemType").toString(), QString("sandal"));
    QCOMPARE(events.size(), 1);
    const auto duplicate =
        engine.processCommand("!tomat @target", "viewer", "event-1");
    QVERIFY(!duplicate.success);
    QCOMPARE(duplicate.reason, QString("duplicate_event"));
    QVERIFY(!engine.processCommand("!unknown", "viewer", "event-2").success);
}

QTEST_GUILESS_MAIN(InteractionWarEngineTest)

#include "interaction_war_engine_test.moc"
