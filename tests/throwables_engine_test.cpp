#include "games/throwables/throwables_engine.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

class ThrowablesEngineTest final : public QObject
{
    Q_OBJECT

private slots:
    void loadsDefaultCatalogAndFiltersDisabledItems();
    void itemChangesPersistAndValidate();
    void settingsChangesPersistAndRejectInvalidValues();
    void emptyCatalogReseedsDefaultsAndPreservesSettings();
    void testThrowDispatchesOverlayCompatibleEvent();
    void paidThrowsReserveAndCommitIdempotently();
    void paidThrowReservationsRespectQueueCapacity();
    void tracksSimulatedPlayersByPlatformIdentity();
    void resolvesTargetsWithPlatformHints();
    void playerPositionsPersistClampAndDelete();
    void testThrowQueueHonorsCapacityAndConcurrency();
    void upgradesVersionOneStoreWithoutDroppingSettings();
    void upgradesVersionTwoStoreWithHistory();
    void malformedStoreIsPreservedAndBlocksMutation();
};

void ThrowablesEngineTest::loadsDefaultCatalogAndFiltersDisabledItems()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::games::ThrowablesEngine engine(directory.filePath("throwables.json"));

    QCOMPARE(engine.listItems().size(), 10);
    QCOMPARE(engine.listItems().first().toMap().value("id").toString(), QString("bom"));
    QCOMPARE(engine.listItems().first().toMap().value("isDefault").toBool(), true);
    QCOMPARE(engine.listItems(true).size(), 10);
    QVERIFY(engine.publicState().value("storageAvailable").toBool());
}

void ThrowablesEngineTest::itemChangesPersistAndValidate()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString filePath = directory.filePath("throwables.json");
    QString createdId;
    {
        jule::games::ThrowablesEngine engine(filePath);
        const auto created = engine.createItem({
            {"id", "snowball"},
            {"name", "Snowball"},
            {"icon", "❄"},
            {"price", 25},
            {"durationMs", 2100},
            {"cooldownMs", 500},
            {"throwAnimation", "arc"},
            {"impactAnimation", "splat"},
            {"soundEffect", "slap"},
            {"enabled", true}
        });
        QVERIFY2(created.success, qPrintable(created.reason));
        createdId = created.value.value("item").toMap().value("id").toString();
        QCOMPARE(createdId, QString("snowball"));

        const auto duplicate = engine.createItem({
            {"id", "snowball"}, {"name", "Duplicate"}
        });
        QVERIFY(!duplicate.success);
        QCOMPARE(duplicate.statusCode, 409);

        const auto invalid = engine.updateItem("snowball", {{"price", -1}});
        QVERIFY(!invalid.success);
        QCOMPARE(invalid.reason, QString("invalid_item_price"));
        const auto invalidAnimation = engine.createItem({
            {"id", "bad-animation"}, {"name", "Invalid"},
            {"throwAnimation", "remote-script"}
        });
        QVERIFY(!invalidAnimation.success);
        QCOMPARE(invalidAnimation.reason, QString("invalid_throw_animation"));

        const auto updated = engine.updateItem("snowball", {
            {"name", "Ice Ball"}, {"price", 30}, {"enabled", false}
        });
        QVERIFY(updated.success);
        QCOMPARE(engine.listItems(true).size(), 10);
    }

    jule::games::ThrowablesEngine restored(filePath);
    QCOMPARE(restored.listItems().size(), 11);
    QCOMPARE(restored.listItems().first().toMap().value("isDefault").toBool(), true);
    const auto restoredItem = restored.listItems().last().toMap();
    QCOMPARE(restoredItem.value("id").toString(), QString("snowball"));
    QCOMPARE(restoredItem.value("name").toString(), QString("Ice Ball"));
    QCOMPARE(restoredItem.value("enabled").toBool(), false);
    QVERIFY(restored.deleteItem("snowball").success);
    QCOMPARE(restored.listItems().size(), 10);
}

void ThrowablesEngineTest::settingsChangesPersistAndRejectInvalidValues()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString filePath = directory.filePath("throwables.json");
    {
        jule::games::ThrowablesEngine engine(filePath);
        const auto invalid = engine.saveSettings({{"volume", 1.1}});
        QVERIFY(!invalid.success);
        QCOMPARE(invalid.reason, QString("invalid_volume"));

        const auto saved = engine.saveSettings({
            {"enabled", false}, {"volume", 0.35}, {"maxConcurrent", 8},
            {"layoutMode", "9:16"}
        });
        QVERIFY(saved.success);
    }
    jule::games::ThrowablesEngine restored(filePath);
    QCOMPARE(restored.settings().value("enabled").toBool(), false);
    QCOMPARE(restored.settings().value("volume").toDouble(), 0.35);
    QCOMPARE(restored.settings().value("maxConcurrent").toInt(), 8);
}

void ThrowablesEngineTest::emptyCatalogReseedsDefaultsAndPreservesSettings()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString filePath = directory.filePath("throwables.json");
    {
        jule::games::ThrowablesEngine engine(filePath);
        QVERIFY(engine.saveSettings({{"enabled", false}}).success);
        const QVariantList items = engine.listItems();
        for (const QVariant &entry : items) {
            QVERIFY(engine.deleteItem(entry.toMap().value("id").toString()).success);
        }
        QVERIFY(engine.listItems().isEmpty());
    }

    jule::games::ThrowablesEngine restored(filePath);
    QCOMPARE(restored.listItems().size(), 10);
    QCOMPARE(restored.settings().value("enabled").toBool(), false);
}

void ThrowablesEngineTest::testThrowDispatchesOverlayCompatibleEvent()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::games::ThrowablesEngine engine(directory.filePath("throwables.json"));
    QSignalSpy dispatched(&engine, &jule::games::ThrowablesEngine::eventDispatched);
    QVERIFY(dispatched.isValid());
    const auto position = engine.savePlayerPosition({
        {"platform", "tiktok"},
        {"platformUserId", "test_tiktok_sender1"},
        {"xPct", 40}, {"yPct", 35},
        {"portrait", QVariantMap{{"xPct", 32}, {"yPct", 58}}}
    });
    QVERIFY2(position.success, qPrintable(position.reason));

    const auto result = engine.triggerTestThrow({
        {"itemId", "sandal"}, {"senderName", "@sender<1>"},
        {"targetName", "target"}, {"senderPlatform", "tiktok"},
        {"targetPlatform", "youtube"}
    });
    QVERIFY2(result.success, qPrintable(result.reason));
    const QVariantMap event = result.value.value("event").toMap();
    QCOMPARE(event.value("isTest").toBool(), true);
    QCOMPARE(event.value("item").toMap().value("throwAnimation").toString(),
             QString("spin-fast"));
    QCOMPARE(event.value("sender").toMap().value("username").toString(),
             QString("sender1"));
    const QVariantMap positions = event.value("positions").toMap();
    QCOMPARE(positions.value("16:9").toMap().value("from").toMap()
                 .value("xPct").toDouble(), 40.0);
    QCOMPARE(positions.value("16:9").toMap().value("from").toMap()
                 .value("custom").toBool(), true);
    QCOMPARE(positions.value("9:16").toMap().value("from").toMap()
                 .value("yPct").toDouble(), 58.0);
    QCOMPARE(dispatched.size(), 1);
    QCOMPARE(engine.historyEntries().size(), 1);
    QCOMPARE(engine.historyEntries(50, "youtube", "", "sender").size(), 1);
    QVERIFY(engine.historyEntries(50, {}, {}, {}, false).isEmpty());
    QCOMPARE(engine.publicState().value("queue").toMap()
        .value("processedCount").toInt(), 1);
    QCOMPARE(engine.historyStats().value("totalThrows").toInt(), 0);

    const auto invalid = engine.triggerTestThrow({{"itemId", "missing"}});
    QVERIFY(!invalid.success);
    QCOMPARE(dispatched.size(), 1);
    jule::games::ThrowablesEngine restored(directory.filePath("throwables.json"));
    QCOMPARE(restored.historyEntries().size(), 1);
    QCOMPARE(restored.historyEntries().first().toMap()
        .value("itemId").toString(), QString("sandal"));
}

void ThrowablesEngineTest::paidThrowsReserveAndCommitIdempotently()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString filePath = directory.filePath("throwables.json");
    jule::games::ThrowablesEngine engine(filePath);
    QSignalSpy dispatched(&engine, &jule::games::ThrowablesEngine::eventDispatched);
    const QVariantMap sender = {
        {"platform", "tiktok"}, {"platformUserId", "sender-1"},
        {"username", "sender"}, {"displayName", "Sender"}
    };
    const QVariantMap target = {
        {"platform", "youtube"}, {"platformUserId", "target-1"},
        {"username", "target"}, {"displayName", "Target"}
    };

    const auto firstReservation =
        engine.reservePaidThrow(sender, target, "sandal", "event-1");
    QVERIFY2(firstReservation.success, qPrintable(firstReservation.reason));
    QCOMPARE(engine.publicState().value("queue").toMap()
                 .value("pendingCount").toInt(), 1);
    const auto blockedByPendingCooldown =
        engine.reservePaidThrow(sender, target, "sandal", "event-2");
    QVERIFY(!blockedByPendingCooldown.success);
    QCOMPARE(blockedByPendingCooldown.reason, QString("cooldown_active"));

    const QString reservationId =
        firstReservation.value.value("reservationId").toString();
    engine.cancelPaidThrow(reservationId);
    const auto retryReservation =
        engine.reservePaidThrow(sender, target, "sandal", "event-2");
    QVERIFY2(retryReservation.success, qPrintable(retryReservation.reason));
    const auto committed = engine.completePaidThrow(
        retryReservation.value.value("reservationId").toString(), 70);
    QVERIFY2(committed.success, qPrintable(committed.reason));
    const QVariantMap event = committed.value.value("event").toMap();
    QCOMPARE(event.value("isTest").toBool(), false);
    QCOMPARE(event.value("senderBalanceAfter").toLongLong(), qlonglong(70));
    QVERIFY(event.value("pointsSpent").toInt() > 0);
    QCOMPARE(dispatched.size(), 1);
    QCOMPARE(engine.historyEntries(50, {}, {}, {}, false).size(), 1);

    const auto duplicate =
        engine.reservePaidThrow(sender, target, "sandal", "event-2");
    QVERIFY(!duplicate.success);
    QCOMPARE(duplicate.reason, QString("duplicate_event"));
    const auto spamLimited =
        engine.reservePaidThrow(sender, target, "bom", "event-3");
    QVERIFY(!spamLimited.success);
    QCOMPARE(spamLimited.reason, QString("spam_rate_limited"));
    jule::games::ThrowablesEngine restored(filePath);
    QCOMPARE(restored.historyEntries(50, {}, {}, {}, false).size(), 1);
}

void ThrowablesEngineTest::paidThrowReservationsRespectQueueCapacity()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::games::ThrowablesEngine engine(directory.filePath("throwables.json"));
    QVERIFY(engine.saveSettings({
        {"maxQueueSize", 5}, {"maxConcurrent", 1}
    }).success);
    for (int index = 0; index < 6; ++index) {
        const auto testThrow = engine.triggerTestThrow({
            {"itemId", "sandal"},
            {"senderName", QStringLiteral("sender-%1").arg(index)},
            {"targetName", QStringLiteral("target-%1").arg(index)}
        });
        QVERIFY2(testThrow.success, qPrintable(testThrow.reason));
    }

    const auto reserved = engine.reservePaidThrow({
        {"platform", "tiktok"}, {"platformUserId", "sender-1"},
        {"username", "sender"}, {"displayName", "Sender"}
    }, {
        {"platform", "youtube"}, {"platformUserId", "target-1"},
        {"username", "target"}, {"displayName", "Target"}
    }, "sandal", "event-full");
    QVERIFY(!reserved.success);
    QCOMPARE(reserved.reason, QString("queue_full"));
}

void ThrowablesEngineTest::playerPositionsPersistClampAndDelete()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString filePath = directory.filePath("throwables.json");
    {
        jule::games::ThrowablesEngine engine(filePath);
        const auto invalid = engine.savePlayerPosition({
            {"platform", "unknown"}
        });
        QVERIFY(!invalid.success);
        QCOMPARE(invalid.reason, QString("missing_player_identity"));

        const auto saved = engine.savePlayerPosition({
            {"platform", "unknown"}, {"platformUserId", " User-1 "},
            {"xPct", 2}, {"yPct", 99},
            {"portrait", QVariantMap{{"xPct", 100}, {"yPct", -2}}}
        });
        QVERIFY2(saved.success, qPrintable(saved.reason));
        QCOMPARE(saved.value.value("position").toMap().value("landscape").toMap()
                     .value("xPct").toDouble(), 8.0);
        QCOMPARE(saved.value.value("position").toMap().value("landscape").toMap()
                     .value("yPct").toDouble(), 92.0);
        QCOMPARE(saved.value.value("position").toMap().value("portrait").toMap()
                     .value("xPct").toDouble(), 92.0);
        QCOMPARE(engine.customPositions().size(), 1);
    }

    jule::games::ThrowablesEngine restored(filePath);
    QVERIFY2(restored.storageError().isEmpty(), qPrintable(restored.storageError()));
    QCOMPARE(restored.customPositions().size(), 1);
    const auto removed = restored.removePlayerPosition({
        {"platform", "tiktok"}, {"platformUserId", "user-1"}
    });
    QVERIFY(removed.success);
    QCOMPARE(removed.value.value("removed").toBool(), true);
    QVERIFY(restored.customPositions().isEmpty());
}

void ThrowablesEngineTest::tracksSimulatedPlayersByPlatformIdentity()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::games::ThrowablesEngine engine(directory.filePath("throwables.json"));
    const QVariantMap first = engine.observePlayer(
        "tt", "Viewer-1", "viewer", "Viewer One", "chat");
    QVERIFY(!first.isEmpty());
    QTest::qWait(2);
    const QVariantMap updated = engine.observePlayer(
        "tiktok", "viewer-1", "viewer_new", "Viewer Updated", "gift");
    QCOMPARE(updated.value("key").toString(), QString("tiktok:viewer-1"));
    QCOMPARE(updated.value("firstSeenAt"), first.value("firstSeenAt"));
    QVERIFY(updated.value("lastSeenAt").toLongLong() >
            first.value("lastSeenAt").toLongLong());
    QCOMPARE(updated.value("lastEvent").toString(), QString("gift"));
    QCOMPARE(updated.value("source").toString(), QString("simulation"));
    QCOMPARE(engine.activePlayers().size(), 1);
    QCOMPARE(engine.activePlayers().first().toMap().value("username").toString(),
             QString("viewer_new"));
    const QVariantMap platforms = engine.platformSnapshot();
    QCOMPARE(platforms.value("tiktok").toMap().value("connected").toBool(), false);
    QCOMPARE(platforms.value("tiktok").toMap().value("lastEventAt"),
             updated.value("lastSeenAt"));
    QVERIFY(platforms.value("youtube").toMap().value("lastEventAt").isNull());
    QVERIFY(engine.observePlayer(
        "twitch", "external-1", "external", "External", "chat").isEmpty());
}

void ThrowablesEngineTest::resolvesTargetsWithPlatformHints()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::games::ThrowablesEngine engine(directory.filePath("throwables.json"));
    engine.observePlayer("tiktok", "tt-1", "alex", "Alex", "chat");
    engine.observePlayer("youtube", "yt-1", "alex", "Alex", "chat");

    const QVariantMap ambiguous =
        engine.resolveActivePlayer("@Alex", "simulasi", "sender");
    QCOMPARE(ambiguous.value("status").toString(), QString("ambiguous"));
    QCOMPARE(ambiguous.value("candidates").toList().size(), 2);

    const QVariantMap resolved =
        engine.resolveActivePlayer("tt:@alex", "youtube", "sender");
    QCOMPARE(resolved.value("status").toString(), QString("found"));
    QCOMPARE(resolved.value("player").toMap().value("key").toString(),
             QString("tiktok:tt-1"));

    const QVariantMap self =
        engine.resolveActivePlayer("tiktok:alex", "tt", "TT-1");
    QCOMPARE(self.value("status").toString(), QString("self_throw"));
    QCOMPARE(engine.resolveActivePlayer("", "tiktok", "sender")
                 .value("status").toString(), QString("invalid_target"));
    QCOMPARE(engine.resolveActivePlayer("@missing", "tiktok", "sender")
                 .value("status").toString(), QString("not_found"));
}

void ThrowablesEngineTest::testThrowQueueHonorsCapacityAndConcurrency()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::games::ThrowablesEngine engine(directory.filePath("throwables.json"));
    QVERIFY(engine.saveSettings({{"maxQueueSize", 5}, {"maxConcurrent", 1}}).success);
    QVERIFY(engine.updateItem("bom", {{"durationMs", 600}}).success);

    for (int index = 0; index < 11; ++index) {
        const auto result = engine.triggerTestThrow({{"senderName", QString::number(index)}});
        QVERIFY2(result.success, qPrintable(result.reason));
    }
    const QVariantMap queue = engine.publicState().value("queue").toMap();
    QCOMPARE(queue.value("activeCount").toInt(), 1);
    QCOMPARE(queue.value("queuedCount").toInt(), 10);
    QCOMPARE(queue.value("processedCount").toInt(), 1);

    const auto overflow = engine.triggerTestThrow({{"senderName", "overflow"}});
    QVERIFY(!overflow.success);
    QCOMPARE(overflow.reason, QString("queue_full"));
    QCOMPARE(engine.publicState().value("queue").toMap()
        .value("droppedCount").toInt(), 1);

    QElapsedTimer timer;
    timer.start();
    while (engine.publicState().value("queue").toMap()
               .value("processedCount").toInt() < 2 &&
           timer.elapsed() < 2000) {
        QCoreApplication::processEvents();
        QTest::qWait(5);
    }
    const QVariantMap advancedQueue = engine.publicState().value("queue").toMap();
    QCOMPARE(advancedQueue.value("processedCount").toInt(), 2);
    QCOMPARE(advancedQueue.value("activeCount").toInt(), 1);
    QCOMPARE(advancedQueue.value("queuedCount").toInt(), 9);
}

void ThrowablesEngineTest::upgradesVersionOneStoreWithoutDroppingSettings()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString filePath = directory.filePath("throwables.json");
    {
        jule::games::ThrowablesEngine initial(filePath);
        QVERIFY(initial.saveSettings({{"enabled", false}}).success);
    }

    QFile file(filePath);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    file.close();
    root.remove("history");
    root.insert("version", 1);
    const QByteArray versionOneStore = QJsonDocument(root).toJson();
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(file.write(versionOneStore), qint64(versionOneStore.size()));
    file.close();

    {
        jule::games::ThrowablesEngine upgraded(filePath);
        QVERIFY2(upgraded.storageError().isEmpty(), qPrintable(upgraded.storageError()));
        QCOMPARE(upgraded.settings().value("enabled").toBool(), false);
        QVERIFY(upgraded.saveSettings({{"volume", 0.4}}).success);
    }
    QVERIFY(file.open(QIODevice::ReadOnly));
    root = QJsonDocument::fromJson(file.readAll()).object();
    QCOMPARE(root.value("version").toInt(), 3);
    QVERIFY(root.value("history").isArray());
    QCOMPARE(root.value("history").toArray().size(), 0);
    QVERIFY(root.value("positions").isObject());
}

void ThrowablesEngineTest::upgradesVersionTwoStoreWithHistory()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString filePath = directory.filePath("throwables.json");
    {
        jule::games::ThrowablesEngine initial(filePath);
        QVERIFY(initial.saveSettings({{"enabled", false}}).success);
        QVERIFY(initial.triggerTestThrow({{"senderName", "legacy"}}).success);
    }

    QFile file(filePath);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    file.close();
    root.remove("positions");
    root.insert("version", 2);
    const QByteArray versionTwoStore = QJsonDocument(root).toJson();
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(file.write(versionTwoStore), qint64(versionTwoStore.size()));
    file.close();

    {
        jule::games::ThrowablesEngine upgraded(filePath);
        QVERIFY2(upgraded.storageError().isEmpty(), qPrintable(upgraded.storageError()));
        QCOMPARE(upgraded.settings().value("enabled").toBool(), false);
        QCOMPARE(upgraded.historyEntries().size(), 1);
        QVERIFY(upgraded.saveSettings({{"volume", 0.4}}).success);
    }
    QVERIFY(file.open(QIODevice::ReadOnly));
    root = QJsonDocument::fromJson(file.readAll()).object();
    QCOMPARE(root.value("version").toInt(), 3);
    QCOMPARE(root.value("history").toArray().size(), 1);
    QVERIFY(root.value("positions").isObject());
}

void ThrowablesEngineTest::malformedStoreIsPreservedAndBlocksMutation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath("throwables.json");
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    const QByteArray corrupted = R"({"version":99,"items":[],"settings":{}})";
    QCOMPARE(file.write(corrupted), qint64(corrupted.size()));
    file.close();

    jule::games::ThrowablesEngine engine(path);
    QVERIFY(!engine.storageError().isEmpty());
    QVERIFY(!engine.createItem({{"id", "new"}, {"name", "New"}}).success);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), corrupted);
}

QTEST_GUILESS_MAIN(ThrowablesEngineTest)

#include "throwables_engine_test.moc"
