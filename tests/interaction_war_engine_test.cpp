#include "games/interaction_war/interaction_war_engine.h"
#include "games/interaction_war/interaction_war_store.h"

#include <QTemporaryDir>
#include <QSignalSpy>
#include <QtTest>

class InteractionWarEngineTest final : public QObject
{
    Q_OBJECT

private slots:
    void processesAndDeduplicatesCommands();
    void persistsSettingsAndHistoryAcrossEngineInstances();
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

void InteractionWarEngineTest::persistsSettingsAndHistoryAcrossEngineInstances()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::games::InteractionWarStore store(
        directory.filePath("interaction-war.json"));
    {
        jule::games::InteractionWarEngine engine;
        engine.setStore(&store);
        const auto configured = engine.configureSettings({
            {"animationDurationMs", 4500},
            {"itemCosts", QVariantMap{{"sandal", 0}}}
        });
        QVERIFY(configured.success);
        QCOMPARE(engine.publicState().value("animationDurationMs").toInt(), 4500);

        const auto prepared = engine.prepareCommand(
            "!sandal @target", "viewer", "youtube", "channel-1", "event-1");
        QVERIFY(prepared.success);
        QCOMPARE(prepared.event.value("cost").toInt(), 0);
        QVERIFY(engine.commitPreparedCommand(prepared.event).success);
        QCOMPARE(engine.history().size(), 1);
    }

    jule::games::InteractionWarEngine restored;
    restored.setStore(&store);
    QCOMPARE(restored.publicState().value("animationDurationMs").toInt(), 4500);
    QCOMPARE(restored.publicState().value("itemCosts").toMap()
                 .value("sandal").toInt(), 0);
    const auto duplicate = restored.prepareCommand(
        "!sandal @target", "viewer", "youtube", "channel-1", "event-1");
    QVERIFY(!duplicate.success);
    QCOMPARE(duplicate.reason, QString("duplicate_event"));

    const auto missingId = restored.prepareCommand(
        "!tomat", "viewer", "youtube", "channel-1");
    QVERIFY(!missingId.success);
    QCOMPARE(missingId.reason, QString("event_id_required"));
}

QTEST_GUILESS_MAIN(InteractionWarEngineTest)

#include "interaction_war_engine_test.moc"
