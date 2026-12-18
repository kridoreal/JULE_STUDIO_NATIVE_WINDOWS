#include "games/labirin/labirin_game_engine.h"
#include "games/interaction_war/interaction_war_store.h"
#include "games/siapa/siapa_history_store.h"
#include "games/story/story_store.h"
#include "hosted_api_configuration.h"
#include "hosted_cloud_client.h"
#include "server/local_compatibility_server.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTcpSocket>
#include <QUuid>
#include <QtTest>

#include <algorithm>
#include <exception>

namespace {

QByteArray sendRequest(
    quint16 port,
    const QByteArray &request,
    qsizetype splitAt = -1)
{
    QTcpSocket client;
    client.connectToHost(QHostAddress::LocalHost, port);
    QElapsedTimer timer;
    timer.start();
    while (client.state() != QAbstractSocket::ConnectedState && timer.elapsed() < 2000) {
        QCoreApplication::processEvents();
        QTest::qWait(1);
    }
    if (client.state() != QAbstractSocket::ConnectedState) {
        return {};
    }
    if (splitAt > 0 && splitAt < request.size()) {
        const QByteArray firstPart = request.first(splitAt);
        if (client.write(firstPart) != firstPart.size()) {
            return {};
        }
        QElapsedTimer pause;
        pause.start();
        while (pause.elapsed() < 20) {
            QCoreApplication::processEvents();
            QTest::qWait(1);
        }
        const QByteArray secondPart = request.sliced(splitAt);
        if (client.write(secondPart) != secondPart.size()) {
            return {};
        }
    } else if (client.write(request) != request.size()) {
        return {};
    }

    while (client.state() != QAbstractSocket::UnconnectedState && timer.elapsed() < 2000) {
        QCoreApplication::processEvents();
        QTest::qWait(1);
    }
    return client.readAll();
}

QByteArray requestFor(
    quint16 port,
    const QByteArray &method,
    const QByteArray &path,
    const QByteArray &body = {},
    const QByteArray &origin = {})
{
    QByteArray request = method + " " + path + " HTTP/1.1\r\n";
    request += "Host: 127.0.0.1:" + QByteArray::number(port) + "\r\n";
    if (!origin.isEmpty()) {
        request += "Origin: " + origin + "\r\n";
    }
    if (method == "POST" || method == "PUT" ||
        (method == "DELETE" && !body.isEmpty())) {
        request += "Content-Type: application/json\r\n";
        request += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    }
    request += "Connection: close\r\n\r\n";
    request += body;
    return request;
}

QByteArray responseBody(const QByteArray &response)
{
    const qsizetype separator = response.indexOf("\r\n\r\n");
    return separator < 0 ? QByteArray() : response.mid(separator + 4);
}

} // namespace

class LocalCompatibilityServerTest final : public QObject
{
    Q_OBJECT

private slots:
    void servesHealthAndOverlayAssets();
    void rejectsSingerSkipWhenIdle();
    void persistsSingerSettingsAndReportsBotLifecycle();
    void exposesLabirinStateAndActions();
    void routesAndDeduplicatesLiveGameCommands();
    void reportsLiveSessionViewersAndEventParity();
    void servesMediaShareQueueActions();
    void requiresCloudSessionForCloudChatCommands();
    void servesThrowablesCatalogAndSettings();
    void rejectsCrossOriginActions();
    void rejectsTraversalPaths();
    void acceptsFragmentedLargeRequestBodies();
    void startsSiapaAndRoutesSimulatedPlayerCommands();
    void quizConsumesSimulatedChatAndPublishesOverlayState();
    void persistsTtsSettingsThroughCompatibilityApi();
    void ttsCollectsThemeSuggestionsFromChat();
    void ttsConsumesSimulatedChatAndPublishesOverlayState();
    void ttsSubmitsCloudRewardsWithStableLiveIdentity();
    void votesFromChatAndPublishesResultsToOverlays();
    void streamsOverlayStateOverSse();
    void streamsMediaShareStateOverSse();
    void servesPersistentLabirinStats();
    void persistsStoryAndInteractionWarFlows();
    void servesSafeLocalConfiguration();
    void refusesCredentialsWithoutPartialSettingsUpdates();
    void storesSecretsOutsideSettingsAndMasksThem();
    void streamsSimulatedChatAndClearsRecentMessages();
    void cleanup();

private:
    QString credentialTargetPrefix_;
};

void LocalCompatibilityServerTest::servesHealthAndOverlayAssets()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile index(QDir(directory.path()).filePath("index.html"));
    QVERIFY(index.open(QIODevice::WriteOnly));
    QCOMPARE(index.write("<html>overlay</html>"), qint64(20));
    index.close();

    jule::labirin::LabirinGameEngine engine;
    jule::LocalCompatibilityServer server(engine, directory.path());
    QVERIFY2(server.listen(), qPrintable(server.errorString()));
    QVERIFY(server.port() != 0);

    const QByteArray health = sendRequest(
        server.port(), requestFor(server.port(), "GET", "/api/health"));
    QVERIFY(health.startsWith("HTTP/1.1 503 Service Unavailable"));
    const QJsonObject healthPayload =
        QJsonDocument::fromJson(responseBody(health)).object();
    QCOMPARE(healthPayload.value("status").toString(), QString("degraded"));
    QCOMPARE(healthPayload.value("version").toString(), QString("0.0.1"));
    QCOMPARE(
        healthPayload.value("persistentDataService").toObject()
            .value("state").toString(),
        QString("unavailable"));

    const QByteArray overlay = sendRequest(
        server.port(), requestFor(server.port(), "GET", "/overlay/"));
    QVERIFY(overlay.startsWith("HTTP/1.1 200 OK"));
    QCOMPARE(responseBody(overlay), QByteArray("<html>overlay</html>"));
}

void LocalCompatibilityServerTest::rejectsSingerSkipWhenIdle()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile index(QDir(directory.path()).filePath("index.html"));
    QVERIFY(index.open(QIODevice::WriteOnly));
    index.write("<html></html>");
    index.close();

    jule::labirin::LabirinGameEngine engine;
    jule::LocalCompatibilityServer server(engine, directory.path());
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    const QByteArray response = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/singer/action",
            R"({"action":"skip"})"));
    QVERIFY(response.startsWith("HTTP/1.1 409 Conflict"));
    const QJsonObject payload =
        QJsonDocument::fromJson(responseBody(response)).object();
    QCOMPARE(payload.value("reason").toString(),
             QString("singer_nothing_playing"));
}

void LocalCompatibilityServerTest::persistsSingerSettingsAndReportsBotLifecycle()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::labirin::LabirinGameEngine engine;
    jule::SettingsStore settingsStore(directory.filePath("settings.json"));
    jule::AppSettings settings;
    jule::LocalCompatibilityServer server(
        engine,
        directory.path(),
        nullptr,
        &settingsStore,
        &settings);
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    const QByteArray botState = sendRequest(
        server.port(), requestFor(server.port(), "GET", "/api/bot/state"));
    QVERIFY(botState.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject botStatePayload =
        QJsonDocument::fromJson(responseBody(botState)).object();
    QCOMPARE(botStatePayload.value("running").toBool(), false);
    QCOMPARE(botStatePayload.value("lifecycleState").toString(), QString("idle"));

    const QByteArray aiEnabled = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/bot/ai-response",
            R"({"enabled":true})"));
    QVERIFY(aiEnabled.startsWith("HTTP/1.1 200 OK"));
    QCOMPARE(settings.aiChatResponsesEnabled, true);
    const QByteArray aiState = sendRequest(
        server.port(),
        requestFor(server.port(), "GET", "/api/bot/ai-response"));
    QCOMPARE(
        QJsonDocument::fromJson(responseBody(aiState)).object()
            .value("enabled").toBool(),
        true);

    const QByteArray updated = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/singer/settings",
            R"({"settings":{"enabled":true,"eventToggles":{"chat":false,"gift":true},"filterBadWords":true,"badWordsList":["spam"]}})"));
    QVERIFY(updated.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject updatedPayload =
        QJsonDocument::fromJson(responseBody(updated)).object();
    QCOMPARE(updatedPayload.value("success").toBool(), true);
    QCOMPARE(updatedPayload.value("settings").toObject()
                 .value("eventToggles").toObject().value("chat").toBool(),
             false);
    QCOMPARE(settings.singerSettings.value("filterBadWords").toBool(), true);
    QCOMPARE(settingsStore.load().singerSettings.value("badWordsList")
                 .toStringList(), QStringList{"spam"});

    const QByteArray aiDisabled = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/bot/ai-response",
            R"({"enabled":false})"));
    QVERIFY(aiDisabled.startsWith("HTTP/1.1 200 OK"));
    QCOMPARE(settings.aiChatResponsesEnabled, false);

    const QByteArray invalid = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/singer/settings",
            R"({"settings":{"eventToggles":{"chat":"false"}}})"));
    QVERIFY(invalid.startsWith("HTTP/1.1 400 Bad Request"));
}

void LocalCompatibilityServerTest::exposesLabirinStateAndActions()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(QDir().mkpath(QDir(directory.path()).filePath("assets")));

    jule::labirin::LabirinGameEngine engine;
    jule::LocalCompatibilityServer server(engine, directory.path());
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    const QByteArray startBody = R"({"action":"start","username":"tester","size":15})";
    const QByteArray action = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/labirin/action", startBody));
    QVERIFY(action.startsWith("HTTP/1.1 200 OK"));
    QVERIFY(QJsonDocument::fromJson(responseBody(action))
        .object().value("success").toBool());

    const QByteArray state = sendRequest(
        server.port(), requestFor(server.port(), "GET", "/api/labirin/state"));
    QVERIFY(state.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject payload = QJsonDocument::fromJson(responseBody(state)).object();
    QCOMPARE(payload.value("status").toString(), QString("lobby"));
    QCOMPARE(payload.value("size").toObject().value("width").toInt(), 15);

    const QByteArray botJoin = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/bot/simulate-chat",
            R"({"authorName":"maze-viewer","message":"!join"})"));
    QVERIFY(botJoin.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject botPayload = QJsonDocument::fromJson(
        responseBody(botJoin)).object();
    QCOMPARE(botPayload.value("botProcessed").toBool(), true);
    QCOMPARE(botPayload.value("labirinAction").toObject()
        .value("accepted").toBool(), true);
    QCOMPARE(engine.players().count(), 1);
}

void LocalCompatibilityServerTest::routesAndDeduplicatesLiveGameCommands()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::labirin::LabirinGameEngine engine;
    jule::LocalCompatibilityServer server(engine, directory.path());
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    const QByteArray started = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/labirin/action",
            R"({"action":"start","username":"owner","size":15})"));
    QVERIFY(started.startsWith("HTTP/1.1 200 OK"));

    const QVariantMap liveChat{
        {"platform", "tiktok"},
        {"eventId", "live-join-event"},
        {"authorName", "Live Viewer"},
        {"platformUserId", "stable-live-user"},
        {"message", "!join"}
    };
    server.handleLiveBridgeEvent("chat", liveChat);
    QCOMPARE(engine.players().count(), 1);
    server.handleLiveBridgeEvent("chat", liveChat);
    QCOMPARE(engine.players().count(), 1);
}

void LocalCompatibilityServerTest::reportsLiveSessionViewersAndEventParity()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::labirin::LabirinGameEngine engine;
    jule::SettingsStore settingsStore(directory.filePath("settings.json"));
    jule::AppSettings settings;
    settings.singerSettings = {{"enabled", false}};
    jule::LocalCompatibilityServer server(
        engine,
        directory.path(),
        nullptr,
        &settingsStore,
        &settings);
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    server.handleLiveBridgeEvent(
        "live-session",
        {{"platform", "youtube"}, {"videoId", "active-video"}});
    server.handleLiveBridgeEvent(
        "viewer-count",
        {{"platform", "youtube"}, {"count", 117}});
    const QVariantMap member{
        {"platform", "youtube"},
        {"eventId", "member-event"},
        {"authorName", "Channel Member"},
        {"platformUserId", "member-channel"},
        {"tier", "Gold"}
    };
    server.handleLiveBridgeEvent("member", member);
    server.handleLiveBridgeEvent(
        "like",
        {
            {"platform", "tiktok"},
            {"eventId", "like-event"},
            {"authorName", "Live Liker"},
            {"platformUserId", "live-liker"},
            {"count", 8}
        });
    server.handleLiveBridgeEvent(
        "share",
        {
            {"platform", "tiktok"},
            {"eventId", "share-event"},
            {"authorName", "Live Sharer"},
            {"platformUserId", "live-sharer"}
        });
    server.handleLiveBridgeEvent("like", {
        {"platform", "tiktok"},
        {"eventId", "like-event"},
        {"authorName", "Live Liker"},
        {"platformUserId", "live-liker"},
        {"count", 8}
    });

    const QByteArray stateResponse = sendRequest(
        server.port(),
        requestFor(server.port(), "GET", "/api/live/state"));
    QVERIFY(stateResponse.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject state =
        QJsonDocument::fromJson(responseBody(stateResponse)).object();
    QCOMPARE(state.value("sessionId").toString(), QString("active-video"));
    QCOMPARE(state.value("viewerCount").toInt(), 117);
    const QJsonObject counts = state.value("eventCounts").toObject();
    QCOMPARE(counts.value("member").toInt(), 1);
    QCOMPARE(counts.value("like").toInt(), 1);
    QCOMPARE(counts.value("share").toInt(), 1);

    const QByteArray recentResponse = sendRequest(
        server.port(),
        requestFor(server.port(), "GET", "/api/chat/recent"));
    const QJsonArray messages =
        QJsonDocument::fromJson(responseBody(recentResponse)).object()
            .value("messages").toArray();
    QCOMPARE(messages.size(), 3);
    QCOMPARE(messages.at(0).toObject().value("type").toString(),
             QString("member"));
    QCOMPARE(messages.at(0).toObject().value("memberTier").toString(),
             QString("Gold"));
    QCOMPARE(messages.at(1).toObject().value("likeCount").toInt(), 8);
    QCOMPARE(messages.at(2).toObject().value("type").toString(),
             QString("share"));
}

void LocalCompatibilityServerTest::servesMediaShareQueueActions()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::labirin::LabirinGameEngine gameEngine;
    jule::games::MediaShareEngine mediaShareEngine(
        directory.filePath("media-share.json"));
    jule::LocalCompatibilityServer server(gameEngine, directory.path());
    server.setMediaShareEngine(&mediaShareEngine);
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    const QByteArray submitted = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/mediashare/submit",
            R"({"url":"https://youtu.be/dQw4w9WgXcQ?t=10","username":"viewer-one","message":"play this","durationSeconds":20})"));
    QVERIFY(submitted.startsWith("HTTP/1.1 201 Created"));
    const QJsonObject submitPayload = QJsonDocument::fromJson(
        responseBody(submitted)).object();
    QCOMPARE(submitPayload.value("success").toBool(), true);
    QCOMPARE(submitPayload.value("item").toObject()
        .value("platform").toString(), QString("youtube"));
    QCOMPARE(submitPayload.value("state").toObject()
        .value("queue").toArray().size(), 1);
    const QByteArray secondSubmitted = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/mediashare/submit",
            R"({"url":"https://open.spotify.com/track/0123456789012345678901","username":"viewer-two","durationSeconds":20})"));
    QVERIFY(secondSubmitted.startsWith("HTTP/1.1 201 Created"));
    const QJsonObject secondPayload = QJsonDocument::fromJson(
        responseBody(secondSubmitted)).object();
    const QString secondItemId = secondPayload.value("item").toObject()
        .value("id").toString();
    const QByteArray mediaState = sendRequest(
        server.port(),
        requestFor(server.port(), "GET", "/api/mediashare/state"));
    QVERIFY(mediaState.startsWith("HTTP/1.1 200 OK"));
    QCOMPARE(QJsonDocument::fromJson(responseBody(mediaState)).object()
        .value("queue").toArray().size(), 2);
    const QByteArray overlayState = sendRequest(
        server.port(),
        requestFor(server.port(), "GET", "/api/overlay"));
    QVERIFY(overlayState.startsWith("HTTP/1.1 200 OK"));
    QCOMPARE(QJsonDocument::fromJson(responseBody(overlayState)).object()
        .value("mediaShare").toObject().value("queue").toArray().size(), 2);
    const QByteArray removed = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "DELETE",
            QByteArray("/api/mediashare/queue/") + secondItemId.toUtf8()));
    QVERIFY(removed.startsWith("HTTP/1.1 200 OK"));
    QCOMPARE(QJsonDocument::fromJson(responseBody(removed)).object()
        .value("state").toObject().value("queue").toArray().size(), 1);

    const QByteArray next = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/mediashare/control/next",
            "{}"));
    QVERIFY(next.startsWith("HTTP/1.1 200 OK"));
    QCOMPARE(QJsonDocument::fromJson(responseBody(next)).object()
        .value("state").toObject().value("playbackStatus").toString(),
        QString("playing"));
    const QByteArray skipped = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/mediashare/control/skip",
            "{}"));
    QVERIFY(skipped.startsWith("HTTP/1.1 200 OK"));
    const QByteArray history = sendRequest(
        server.port(),
        requestFor(server.port(), "GET", "/api/mediashare/history?limit=1"));
    QVERIFY(history.startsWith("HTTP/1.1 200 OK"));
    QCOMPARE(QJsonDocument::fromJson(responseBody(history)).object()
        .value("history").toArray().size(), 1);

    const QByteArray invalid = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/mediashare/submit",
            R"({"url":"https://127.0.0.1/private","username":"viewer-two","durationSeconds":20})"));
    QVERIFY(invalid.startsWith("HTTP/1.1 400 Bad Request"));
}

void LocalCompatibilityServerTest::requiresCloudSessionForCloudChatCommands()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("JULE_SUPABASE_ENVIRONMENT"), QStringLiteral("staging"));
    environment.insert(
        QStringLiteral("SUPABASE_URL_STAGING"),
        QStringLiteral("https://lflryivejdxiidyovsnk.supabase.co"));
    environment.insert(
        QStringLiteral("SUPABASE_PUBLISHABLE_KEY_STAGING"),
        QStringLiteral("sb_publishable_test_value"));
    const jule::HostedApiConfiguration configuration =
        jule::HostedApiConfiguration::fromEnvironment(environment);
    QVERIFY(configuration.state() == jule::HostedApiConfiguration::State::Ready);

    jule::CredentialStore credentials;
    jule::HostedCloudClient cloudClient(configuration, credentials);
    jule::labirin::LabirinGameEngine gameEngine;
    jule::games::ThrowablesEngine throwablesEngine(
        directory.filePath("throwables.json"));
    jule::LocalCompatibilityServer server(gameEngine, directory.path());
    server.setHostedCloudClient(&cloudClient);
    server.setThrowablesEngine(&throwablesEngine);
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    const QByteArray response = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/chat/simulate",
            R"({"platform":"youtube","authorName":"viewer","platformUserId":"youtube-viewer-id","message":"!saldo"})"));
    QVERIFY(response.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject payload = QJsonDocument::fromJson(responseBody(response)).object();
    const QJsonObject command =
        payload.value("throwablesCommand").toObject();
    QCOMPARE(command.value("handled").toBool(), true);
    QCOMPARE(command.value("success").toBool(), false);
    QCOMPARE(command.value("reason").toString(), QString("points_request_failed"));
    QVERIFY(command.value("message").toString().contains(QString("Sesi JULE Cloud")));
    QCOMPARE(payload.value("item").toObject().value("author").toObject()
                 .value("platformUserId").toString(),
             QString("youtube-viewer-id"));

    const QByteArray targetMessage = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/chat/simulate",
            R"({"platform":"youtube","authorName":"host","platformUserId":"youtube-host-id","message":"hello"})"));
    QVERIFY(targetMessage.startsWith("HTTP/1.1 200 OK"));
    const QByteArray missingEventId = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/chat/simulate",
            R"({"platform":"tiktok","authorName":"viewer","platformUserId":"tiktok-viewer-id","message":"!lempar @host sandal"})"));
    QVERIFY(missingEventId.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject missingEventCommand = QJsonDocument::fromJson(
        responseBody(missingEventId)).object().value("throwablesCommand").toObject();
    QCOMPARE(missingEventCommand.value("reason").toString(), QString("event_id_required"));

    const QByteArray unauthenticatedThrow = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/chat/simulate",
            R"({"platform":"tiktok","authorName":"viewer","platformUserId":"tiktok-viewer-id","eventId":"chat-event-1","message":"!lempar @host sandal"})"));
    QVERIFY(unauthenticatedThrow.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject unauthenticatedThrowCommand = QJsonDocument::fromJson(
        responseBody(unauthenticatedThrow)).object().value("throwablesCommand").toObject();
    QCOMPARE(unauthenticatedThrowCommand.value("reason").toString(),
             QString("points_request_failed"));
    QCOMPARE(throwablesEngine.publicState().value("queue").toMap()
                 .value("pendingCount").toInt(), 0);
}

void LocalCompatibilityServerTest::servesThrowablesCatalogAndSettings()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::labirin::LabirinGameEngine gameEngine;
    jule::games::ThrowablesEngine throwablesEngine(
        directory.filePath("throwables.json"));
    jule::LocalCompatibilityServer server(gameEngine, directory.path());
    server.setThrowablesEngine(&throwablesEngine);
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    const QByteArray list = sendRequest(
        server.port(), requestFor(server.port(), "GET", "/api/throwables/items"));
    QVERIFY(list.startsWith("HTTP/1.1 200 OK"));
    QCOMPARE(QJsonDocument::fromJson(responseBody(list)).object()
        .value("items").toArray().size(), 10);

    const QByteArray created = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/throwables/items",
            R"({"id":"bola-salju","name":"Bola Salju","icon":"snow","price":20})"));
    QVERIFY(created.startsWith("HTTP/1.1 201 Created"));
    QCOMPARE(QJsonDocument::fromJson(responseBody(created)).object()
        .value("item").toObject().value("id").toString(), QString("bola-salju"));

    const QByteArray updated = sendRequest(
        server.port(),
        requestFor(server.port(), "PUT", "/api/throwables/items/bola-salju",
            R"({"name":"Bola Es","enabled":false})"));
    QVERIFY(updated.startsWith("HTTP/1.1 200 OK"));
    QCOMPARE(QJsonDocument::fromJson(responseBody(updated)).object()
        .value("item").toObject().value("name").toString(), QString("Bola Es"));

    const QByteArray enabled = sendRequest(
        server.port(),
        requestFor(server.port(), "GET", "/api/throwables/items?enabled=1"));
    QCOMPARE(QJsonDocument::fromJson(responseBody(enabled)).object()
        .value("items").toArray().size(), 10);

    QTcpSocket eventStream;
    eventStream.connectToHost(QHostAddress::LocalHost, server.port());
    QElapsedTimer connectTimer;
    connectTimer.start();
    while (eventStream.state() != QAbstractSocket::ConnectedState &&
           connectTimer.elapsed() < 2000) {
        QCoreApplication::processEvents();
        QTest::qWait(1);
    }
    QVERIFY(eventStream.state() == QAbstractSocket::ConnectedState);
    const QByteArray streamRequest =
        requestFor(server.port(), "GET", "/api/throwables/stream");
    QCOMPARE(eventStream.write(streamRequest), qint64(streamRequest.size()));
    QByteArray streamData;
    QElapsedTimer streamTimer;
    streamTimer.start();
    while (!streamData.contains("event: throwable-init") &&
           streamTimer.elapsed() < 2000) {
        QCoreApplication::processEvents();
        QTest::qWait(1);
        streamData += eventStream.readAll();
    }
    QVERIFY(streamData.contains("event: throwable-init"));

    const QByteArray settings = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/throwables/settings",
            R"({"enabled":false,"volume":0.5})"));
    QVERIFY(settings.startsWith("HTTP/1.1 200 OK"));
    QCOMPARE(QJsonDocument::fromJson(responseBody(settings)).object()
        .value("settings").toObject().value("enabled").toBool(), false);
    streamTimer.restart();
    while (!streamData.contains("event: throwable-settings") &&
           streamTimer.elapsed() < 2000) {
        QCoreApplication::processEvents();
        QTest::qWait(1);
        streamData += eventStream.readAll();
    }
    QVERIFY(streamData.contains("event: throwable-settings"));
    const QByteArray enableThrowables = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/throwables/settings",
            R"({"enabled":true})"));
    QVERIFY(enableThrowables.startsWith("HTTP/1.1 200 OK"));
    const QByteArray savedPosition = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/throwables/positions",
            R"({"platform":"tiktok","platformUserId":"test_tiktok_viewer","xPct":31,"yPct":42})"));
    QVERIFY(savedPosition.startsWith("HTTP/1.1 200 OK"));
    const QByteArray simulatedPlayer = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/chat/simulate",
            R"({"platform":"tiktok","authorName":"viewer","message":"hello"})"));
    QVERIFY(simulatedPlayer.startsWith("HTTP/1.1 200 OK"));
    const QByteArray itemCommand = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/chat/simulate",
            R"({"platform":"tiktok","authorName":"viewer","message":"!items"})"));
    QVERIFY(itemCommand.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject itemCommandResult = QJsonDocument::fromJson(
        responseBody(itemCommand)).object().value("throwablesCommand").toObject();
    QCOMPARE(itemCommandResult.value("success").toBool(), true);
    QCOMPARE(itemCommandResult.value("items").toArray().size(), 10);
    const QByteArray itemInfo = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/chat/simulate",
            R"({"platform":"tiktok","authorName":"viewer","message":"!iteminfo sandal"})"));
    QVERIFY(itemInfo.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject itemInfoResult = QJsonDocument::fromJson(
        responseBody(itemInfo)).object().value("throwablesCommand").toObject();
    QCOMPARE(itemInfoResult.value("success").toBool(), true);
    QCOMPARE(itemInfoResult.value("item").toObject().value("id").toString(),
             QString("sandal"));
    const QByteArray saldoUnavailable = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/chat/simulate",
            R"({"platform":"youtube","authorName":"viewer","message":"!saldo"})"));
    QVERIFY(saldoUnavailable.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject saldoUnavailableResult = QJsonDocument::fromJson(
        responseBody(saldoUnavailable)).object().value("throwablesCommand").toObject();
    QCOMPARE(saldoUnavailableResult.value("success").toBool(), false);
    QCOMPARE(saldoUnavailableResult.value("reason").toString(),
             QString("points_service_unavailable"));
    const QByteArray invalidPlatformUserId = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/chat/simulate",
            R"({"platform":"youtube","authorName":"viewer","platformUserId":12,"message":"!saldo"})"));
    QVERIFY(invalidPlatformUserId.startsWith("HTTP/1.1 400 Bad Request"));
    const QByteArray unavailableThrow = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/chat/simulate",
            R"({"platform":"tiktok","authorName":"viewer","message":"!lempar @host sandal"})"));
    QVERIFY(unavailableThrow.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject unresolvedThrowResult = QJsonDocument::fromJson(
        responseBody(unavailableThrow)).object().value("throwablesCommand").toObject();
    QCOMPARE(unresolvedThrowResult.value("success").toBool(), false);
    QCOMPARE(unresolvedThrowResult.value("reason").toString(),
             QString("target_not_found"));
    const QByteArray simulatedTarget = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/chat/simulate",
            R"({"platform":"youtube","authorName":"host","message":"hello"})"));
    QVERIFY(simulatedTarget.startsWith("HTTP/1.1 200 OK"));
    const QByteArray pointsUnavailableThrow = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/chat/simulate",
            R"({"platform":"tiktok","authorName":"viewer","message":"!lempar @host sandal"})"));
    QVERIFY(pointsUnavailableThrow.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject unavailableThrowResult = QJsonDocument::fromJson(
        responseBody(pointsUnavailableThrow)).object().value("throwablesCommand").toObject();
    QCOMPARE(unavailableThrowResult.value("success").toBool(), false);
    QCOMPARE(unavailableThrowResult.value("reason").toString(),
             QString("points_service_unavailable"));
    const QByteArray selfThrow = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/chat/simulate",
            R"({"platform":"tiktok","authorName":"viewer","message":"!lempar @viewer sandal"})"));
    QVERIFY(selfThrow.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject selfThrowResult = QJsonDocument::fromJson(
        responseBody(selfThrow)).object().value("throwablesCommand").toObject();
    QCOMPARE(selfThrowResult.value("reason").toString(), QString("self_throw"));
    const QByteArray players = sendRequest(
        server.port(), requestFor(server.port(), "GET", "/api/throwables/players"));
    QVERIFY(players.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject playersPayload =
        QJsonDocument::fromJson(responseBody(players)).object();
    QCOMPARE(playersPayload.value("customPositions").toObject().size(), 1);
    QCOMPARE(playersPayload.value("players").toArray().size(), 3);
    bool viewerFound = false;
    for (const QJsonValue &playerValue : playersPayload.value("players").toArray()) {
        const QJsonObject player = playerValue.toObject();
        if (player.value("key").toString() == "tiktok:viewer") {
            viewerFound = player.value("source").toString() == "simulation";
        }
    }
    QVERIFY(viewerFound);
    const QByteArray testThrow = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/throwables/test",
                   R"({"itemId":"sandal","senderName":"viewer","targetName":"host"})"));
    QVERIFY(testThrow.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject testPayload = QJsonDocument::fromJson(
        responseBody(testThrow)).object();
    QCOMPARE(testPayload.value("event").toObject()
        .value("isTest").toBool(), true);
    QCOMPARE(testPayload.value("event").toObject().value("positions").toObject()
        .value("16:9").toObject().value("from").toObject()
        .value("xPct").toDouble(), 31.0);
    const QByteArray history = sendRequest(
        server.port(),
        requestFor(server.port(), "GET",
            "/api/throwables/history?platform=youtube&itemId=sandal&search=viewer"));
    QVERIFY(history.startsWith("HTTP/1.1 200 OK"));
    QCOMPARE(QJsonDocument::fromJson(responseBody(history)).object()
        .value("history").toArray().size(), 1);
    const QByteArray withoutTests = sendRequest(
        server.port(),
        requestFor(server.port(), "GET",
            "/api/throwables/history?includeTests=false"));
    QCOMPARE(QJsonDocument::fromJson(responseBody(withoutTests)).object()
        .value("history").toArray().size(), 0);
    streamTimer.restart();
    while (!streamData.contains("event: throwable\n") &&
           streamTimer.elapsed() < 2000) {
        QCoreApplication::processEvents();
        QTest::qWait(1);
        streamData += eventStream.readAll();
    }
    QVERIFY(streamData.contains("event: throwable\n"));
    eventStream.disconnectFromHost();

    const QByteArray removed = sendRequest(
        server.port(),
        requestFor(server.port(), "DELETE", "/api/throwables/items/bola-salju"));
    QVERIFY(removed.startsWith("HTTP/1.1 200 OK"));
    const QByteArray reset = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/throwables/items/reset"));
    QVERIFY(reset.startsWith("HTTP/1.1 200 OK"));
    QCOMPARE(QJsonDocument::fromJson(responseBody(reset)).object()
        .value("items").toArray().size(), 10);

    const QByteArray state = sendRequest(
        server.port(), requestFor(server.port(), "GET", "/api/throwables/state"));
    QVERIFY(state.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject statePayload = QJsonDocument::fromJson(responseBody(state)).object();
    QVERIFY(statePayload.value("storageAvailable").toBool());
    QCOMPARE(statePayload.value("platforms").toObject()
        .value("tiktok").toObject().value("connected").toBool(), false);
    QVERIFY(statePayload.value("platforms").toObject()
        .value("tiktok").toObject().value("lastEventAt").isDouble());

    const QByteArray removedPosition = sendRequest(
        server.port(),
        requestFor(server.port(), "DELETE", "/api/throwables/positions",
            R"({"platform":"tiktok","platformUserId":"test_tiktok_viewer"})"));
    QVERIFY(removedPosition.startsWith("HTTP/1.1 200 OK"));
    QCOMPARE(QJsonDocument::fromJson(responseBody(removedPosition)).object()
        .value("removed").toBool(), true);

    const QByteArray crossOriginUpdate = sendRequest(
        server.port(),
        requestFor(server.port(), "PUT", "/api/throwables/items/bom",
                   R"({"name":"Changed"})", "http://attacker.example"));
    QVERIFY(crossOriginUpdate.startsWith("HTTP/1.1 403 Forbidden"));
    QCOMPARE(throwablesEngine.listItems().first().toMap().value("name").toString(),
             QString("Bom"));
}

void LocalCompatibilityServerTest::rejectsCrossOriginActions()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::labirin::LabirinGameEngine engine;
    jule::LocalCompatibilityServer server(engine, directory.path());
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    const QByteArray body = R"({"action":"start"})";
    const QByteArray response = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/labirin/action", body,
                   "http://attacker.example"));
    QVERIFY(response.startsWith("HTTP/1.1 403 Forbidden"));
    QVERIFY(!engine.isActive());
}

void LocalCompatibilityServerTest::rejectsTraversalPaths()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::labirin::LabirinGameEngine engine;
    jule::LocalCompatibilityServer server(engine, directory.path());
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    const QByteArray response = sendRequest(
        server.port(),
        requestFor(server.port(), "GET", "/overlay/%2e%2e/CMakeLists.txt"));
    QVERIFY(response.startsWith("HTTP/1.1 400 Bad Request"));
}

void LocalCompatibilityServerTest::acceptsFragmentedLargeRequestBodies()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::labirin::LabirinGameEngine engine;
    jule::LocalCompatibilityServer server(engine, directory.path());
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    const QByteArray body(20 * 1024, 'x');
    const QByteArray request = requestFor(
        server.port(), "POST", "/api/labirin/action", body);
    const qsizetype headerEnd = request.indexOf("\r\n\r\n") + 4;
    const QByteArray response = sendRequest(
        server.port(), request, headerEnd + 18 * 1024);
    QVERIFY(response.startsWith("HTTP/1.1 400 Bad Request"));
}

void LocalCompatibilityServerTest::votesFromChatAndPublishesResultsToOverlays()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::labirin::LabirinGameEngine gameEngine;
    jule::games::VotingEngine votingEngine;
    jule::LocalCompatibilityServer server(gameEngine, directory.path());
    server.setVotingEngine(&votingEngine);
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    const QByteArray started = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/voting/action",
            R"({"action":"start","options":"alpha,beta"})"));
    QVERIFY(started.startsWith("HTTP/1.1 200 OK"));
    QVERIFY(QJsonDocument::fromJson(responseBody(started))
        .object().value("success").toBool());

    const QByteArray vote = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/bot/simulate-chat",
            R"({"authorName":"viewer-one","message":"I choose alpha"})"));
    QVERIFY(vote.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject votePayload = QJsonDocument::fromJson(
        responseBody(vote)).object();
    QCOMPARE(votePayload.value("botProcessed").toBool(), true);

    const QByteArray state = sendRequest(
        server.port(),
        requestFor(server.port(), "GET", "/api/overlay"));
    QVERIFY(state.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject statePayload = QJsonDocument::fromJson(responseBody(state)).object();
    QCOMPARE(statePayload.value("mode").toString(), QString("voting"));
    QCOMPARE(statePayload.value("tally").toObject().value("alpha").toInt(), 1);

    const QByteArray stopped = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/voting/action",
            R"({"action":"stop"})"));
    QVERIFY(stopped.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject result = QJsonDocument::fromJson(responseBody(stopped)).object();
    QCOMPARE(result.value("totalVotes").toInt(), 1);
    QCOMPARE(result.value("winners").toArray().first().toString(), QString("alpha"));
}

void LocalCompatibilityServerTest::quizConsumesSimulatedChatAndPublishesOverlayState()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::labirin::LabirinGameEngine gameEngine;
    jule::games::QuizEngine quizEngine;
    jule::games::VotingEngine votingEngine;
    jule::LocalCompatibilityServer server(gameEngine, directory.path());
    server.setQuizEngine(&quizEngine);
    server.setVotingEngine(&votingEngine);
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    const QByteArray started = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/quiz/action",
            R"({"action":"start","questions":[{"clue":"A yellow fruit","answer":"banana"}]})"));
    QVERIFY(started.startsWith("HTTP/1.1 200 OK"));
    QVERIFY(QJsonDocument::fromJson(responseBody(started))
        .object().value("success").toBool());

    const QByteArray state = sendRequest(
        server.port(),
        requestFor(server.port(), "GET", "/state/overlay.json"));
    QVERIFY(state.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject statePayload = QJsonDocument::fromJson(responseBody(state)).object();
    QCOMPARE(statePayload.value("mode").toString(), QString("game"));
    QCOMPARE(statePayload.value("type").toString(), QString("timerStart"));
    QCOMPARE(statePayload.value("clue").toString(), QString("A yellow fruit"));

    const QByteArray blockedVoting = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/voting/action",
            R"({"action":"start","options":"alpha,beta"})"));
    QVERIFY(blockedVoting.startsWith("HTTP/1.1 409 Conflict"));

    const QByteArray correctAnswer = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/bot/simulate-chat",
            R"({"authorName":"viewer-one","message":"banana!"})"));
    QVERIFY(correctAnswer.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject chatPayload = QJsonDocument::fromJson(
        responseBody(correctAnswer)).object();
    QCOMPARE(chatPayload.value("botProcessed").toBool(), true);
    QCOMPARE(chatPayload.value("quizAnswer").toObject().value("points").toInt(), 5);
    const QJsonObject reward = chatPayload.value("quizReward").toObject();
    QCOMPARE(reward.value("success").toBool(), false);
    QCOMPARE(reward.value("reason").toString(),
             QString("points_service_unavailable"));

    const QByteArray duplicateAnswer = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/chat/simulate",
            R"({"authorName":"VIEWER-ONE","message":"banana"})"));
    QVERIFY(duplicateAnswer.startsWith("HTTP/1.1 200 OK"));
    QVERIFY(!QJsonDocument::fromJson(responseBody(duplicateAnswer))
        .object().contains("quizAnswer"));

    const QByteArray stopped = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/quiz/action",
            R"({"action":"stop"})"));
    QVERIFY(stopped.startsWith("HTTP/1.1 200 OK"));
    QVERIFY(!quizEngine.hasVisibleState());

    const QByteArray votingStarted = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/voting/action",
            R"({"action":"start","options":"alpha,beta"})"));
    QVERIFY(votingStarted.startsWith("HTTP/1.1 200 OK"));
    const QByteArray blockedQuiz = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/quiz/action",
            R"({"action":"start","questions":[{"clue":"A fruit","answer":"apple"}]})"));
    QVERIFY(blockedQuiz.startsWith("HTTP/1.1 409 Conflict"));
}

void LocalCompatibilityServerTest::ttsConsumesSimulatedChatAndPublishesOverlayState()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::labirin::LabirinGameEngine gameEngine;
    jule::LocalCompatibilityServer server(gameEngine, directory.path());
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    const QByteArray started = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/tts/action",
            R"({"action":"start","theme":"makanan indonesia"})"));
    QVERIFY(started.startsWith("HTTP/1.1 200 OK"));
    QVERIFY(QJsonDocument::fromJson(responseBody(started))
        .object().value("success").toBool());

    const QByteArray correctAnswer = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/bot/simulate-chat",
            R"({"authorName":"viewer-tts","message":"SATE"})"));
    QVERIFY(correctAnswer.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject chatPayload = QJsonDocument::fromJson(
        responseBody(correctAnswer)).object();
    QCOMPARE(chatPayload.value("botProcessed").toBool(), true);
    QCOMPARE(chatPayload.value("ttsAnswer").toObject()
                 .value("answer").toString(),
             QString("SATE"));

    const QByteArray state = sendRequest(
        server.port(),
        requestFor(server.port(), "GET", "/api/overlay"));
    QVERIFY(state.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject overlay =
        QJsonDocument::fromJson(responseBody(state)).object();
    QCOMPARE(overlay.value("mode").toString(), QString("tts"));
    QCOMPARE(overlay.value("type").toString(), QString("tts_success"));
    QVERIFY(overlay.value("words").isArray());
    QVERIFY(!overlay.value("words").toArray().isEmpty());
    QCOMPARE(overlay.value("leaderboard").toArray().first().toObject()
                 .value("username").toString(),
             QString("viewer-tts"));

    const QByteArray stopped = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/tts/action",
            R"({"action":"stop"})"));
    QVERIFY(stopped.startsWith("HTTP/1.1 200 OK"));
}

void LocalCompatibilityServerTest::ttsSubmitsCloudRewardsWithStableLiveIdentity()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("JULE_SUPABASE_ENVIRONMENT"), QStringLiteral("staging"));
    environment.insert(
        QStringLiteral("SUPABASE_URL_STAGING"),
        QStringLiteral("https://lflryivejdxiidyovsnk.supabase.co"));
    environment.insert(
        QStringLiteral("SUPABASE_PUBLISHABLE_KEY_STAGING"),
        QStringLiteral("sb_publishable_test_value"));
    const jule::HostedApiConfiguration configuration =
        jule::HostedApiConfiguration::fromEnvironment(environment);
    QVERIFY(configuration.state() == jule::HostedApiConfiguration::State::Ready);

    jule::CredentialStore credentials;
    jule::HostedCloudClient cloudClient(configuration, credentials);
    jule::labirin::LabirinGameEngine gameEngine;
    jule::LocalCompatibilityServer server(gameEngine, directory.path());
    server.setHostedCloudClient(&cloudClient);
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    const QByteArray started = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/tts/action",
            R"({"action":"start","theme":"makanan indonesia"})"));
    QVERIFY(started.startsWith("HTTP/1.1 200 OK"));

    const QByteArray initialState = sendRequest(
        server.port(),
        requestFor(server.port(), "GET", "/api/tts/state"));
    QVERIFY(initialState.startsWith("HTTP/1.1 200 OK"));
    const QJsonArray roundAnswers = QJsonDocument::fromJson(
        responseBody(initialState)).object().value("answers").toArray();
    QVERIFY(!roundAnswers.isEmpty());
    const QString correctWord =
        roundAnswers.first().toObject().value("answer").toString();
    QVERIFY(!correctWord.isEmpty());

    QTest::ignoreMessage(
        QtWarningMsg,
        QRegularExpression(
            QStringLiteral("^TTS points reward native:tts:[0-9a-f]{64} failed: .*Sesi JULE Cloud.*$")));
    const QByteArray chatBody = QJsonDocument(QJsonObject{
        {"platform", "tiktok"},
        {"authorName", "viewer"},
        {"platformUserId", "tiktok-viewer-id"},
        {"eventId", "tts-event-1"},
        {"message", correctWord}
    }).toJson(QJsonDocument::Compact);
    const QByteArray correctAnswer = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/chat/simulate",
            chatBody));
    QVERIFY(correctAnswer.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject payload =
        QJsonDocument::fromJson(responseBody(correctAnswer)).object();
    QVERIFY(!payload.contains("ttsAnswer"));
    QCOMPARE(payload.value("ttsReward").toObject()
                 .value("success").toBool(),
             false);
    QVERIFY(!cloudClient.isBusy());

    const QByteArray state = sendRequest(
        server.port(),
        requestFor(server.port(), "GET", "/api/overlay"));
    QVERIFY(state.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject overlay =
        QJsonDocument::fromJson(responseBody(state)).object();
    QCOMPARE(overlay.value("type").toString(), QString("tts_round"));
    QVERIFY(overlay.value("leaderboard").toArray().isEmpty());

    const QByteArray finalState = sendRequest(
        server.port(),
        requestFor(server.port(), "GET", "/api/tts/state"));
    QVERIFY(finalState.startsWith("HTTP/1.1 200 OK"));
    const QJsonArray answers = QJsonDocument::fromJson(
        responseBody(finalState)).object().value("answers").toArray();
    const auto attemptedWord = std::find_if(
        answers.cbegin(), answers.cend(), [&correctWord](const QJsonValue &entry) {
            return entry.toObject().value("answer").toString() == correctWord;
        });
    QVERIFY(attemptedWord != answers.cend());
    QVERIFY(!attemptedWord->toObject().value("solved").toBool());
}

void LocalCompatibilityServerTest::persistsTtsSettingsThroughCompatibilityApi()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::labirin::LabirinGameEngine gameEngine;
    jule::SettingsStore settingsStore(
        QDir(directory.path()).filePath("settings.json"));
    jule::AppSettings settings;
    jule::LocalCompatibilityServer server(
        gameEngine,
        directory.path(),
        nullptr,
        &settingsStore,
        &settings);
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    const QByteArray saved = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/tts/settings",
            R"({"settings":{"roundSeconds":90,"wordCount":8,"preferredTheme":"transport"}})"));
    QVERIFY(saved.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject savedPayload =
        QJsonDocument::fromJson(responseBody(saved)).object();
    QCOMPARE(savedPayload.value("settings").toObject()
                 .value("roundSeconds").toInt(), 90);
    QCOMPARE(savedPayload.value("settings").toObject()
                 .value("wordCount").toInt(), 8);
    const jule::AppSettings reloaded = settingsStore.load();
    QCOMPARE(reloaded.ttsSettings.value("roundSeconds").toInt(), 90);
    QCOMPARE(reloaded.ttsSettings.value("wordCount").toInt(), 8);
    QCOMPARE(reloaded.ttsSettings.value("preferredTheme").toString(),
             QString("transportasi"));

    const QByteArray invalid = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/tts/settings",
            R"({"settings":{"roundSeconds":5}})"));
    QVERIFY(invalid.startsWith("HTTP/1.1 400 Bad Request"));
    QCOMPARE(settingsStore.load().ttsSettings.value("roundSeconds").toInt(), 90);

    const QByteArray started = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/tts/action",
            R"({"action":"start","theme":"makanan indonesia"})"));
    QVERIFY(started.startsWith("HTTP/1.1 200 OK"));
    const QByteArray regenerated = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/tts/action",
            R"({"action":"regenerate"})"));
    QVERIFY(regenerated.startsWith("HTTP/1.1 200 OK"));
    const QByteArray blockedUpdate = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/tts/settings",
            R"({"settings":{"roundSeconds":120}})"));
    QVERIFY(blockedUpdate.startsWith("HTTP/1.1 409 Conflict"));
    const QByteArray stopped = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/tts/action",
            R"({"action":"stop"})"));
    QVERIFY(stopped.startsWith("HTTP/1.1 200 OK"));
    const QByteArray reset = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/tts/action",
            R"({"action":"reset"})"));
    QVERIFY(reset.startsWith("HTTP/1.1 200 OK"));
}

void LocalCompatibilityServerTest::ttsCollectsThemeSuggestionsFromChat()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::labirin::LabirinGameEngine gameEngine;
    jule::LocalCompatibilityServer server(gameEngine, directory.path());
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    const QByteArray started = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/tts/action",
            R"({"action":"start"})"));
    QVERIFY(started.startsWith("HTTP/1.1 200 OK"));
    QVERIFY(QJsonDocument::fromJson(responseBody(started))
        .object().value("success").toBool());

    const QByteArray chat = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/bot/simulate-chat",
            R"({"authorName":"viewer-theme","message":"anime"})"));
    QVERIFY(chat.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject chatPayload =
        QJsonDocument::fromJson(responseBody(chat)).object();
    QCOMPARE(chatPayload.value("botProcessed").toBool(), true);
    QCOMPARE(chatPayload.value("ttsAction").toObject()
                 .value("accepted").toBool(),
             true);

    const QByteArray overlay = sendRequest(
        server.port(),
        requestFor(server.port(), "GET", "/api/overlay"));
    QVERIFY(overlay.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject overlayPayload =
        QJsonDocument::fromJson(responseBody(overlay)).object();
    QCOMPARE(overlayPayload.value("type").toString(),
             QString("tts_theme_collection"));
    QCOMPARE(overlayPayload.value("suggestionCount").toInt(), 1);

    const QByteArray stopped = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/tts/action",
            R"({"action":"stop"})"));
    QVERIFY(stopped.startsWith("HTTP/1.1 200 OK"));
}

void LocalCompatibilityServerTest::startsSiapaAndRoutesSimulatedPlayerCommands()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::labirin::LabirinGameEngine gameEngine;
    jule::games::SiapaEngine siapaEngine;
    jule::games::SiapaHistoryStore siapaHistoryStore(
        directory.filePath("siapa-history.json"));
    jule::games::QuizEngine quizEngine;
    jule::games::VotingEngine votingEngine;
    jule::LocalCompatibilityServer server(gameEngine, directory.path());
    siapaEngine.setHistoryStore(&siapaHistoryStore);
    server.setSiapaEngine(&siapaEngine);
    server.setQuizEngine(&quizEngine);
    server.setVotingEngine(&votingEngine);
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    const QByteArray started = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/siapa/action",
            R"({"action":"start","initiator":"local-test","lobbySeconds":10})"));
    QVERIFY(started.startsWith("HTTP/1.1 200 OK"));
    QVERIFY(QJsonDocument::fromJson(responseBody(started))
        .object().value("success").toBool());

    const QByteArray state = sendRequest(
        server.port(),
        requestFor(server.port(), "GET", "/state/overlay.json"));
    QVERIFY(state.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject statePayload = QJsonDocument::fromJson(responseBody(state)).object();
    QCOMPARE(statePayload.value("mode").toString(), QString("siapa"));
    QCOMPARE(statePayload.value("status").toString(), QString("lobby"));
    const QByteArray leaderboard = sendRequest(
        server.port(),
        requestFor(server.port(), "GET", "/api/siapa/leaderboard?limit=5"));
    QVERIFY(leaderboard.startsWith("HTTP/1.1 200 OK"));
    QVERIFY(QJsonDocument::fromJson(responseBody(leaderboard))
        .object().value("leaderboard").toArray().isEmpty());
    QVERIFY(siapaHistoryStore.recordGameResult(
        "server-api-fixture",
        {QVariantMap{
            {"username", "history-viewer"},
            {"displayName", "History Viewer"},
            {"points", 25},
            {"rank", 1},
            {"survivedRounds", 2}
        }},
        2,
        true));
    const QByteArray populatedLeaderboard = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "GET",
            "/api/siapa/leaderboard?limit=1&sort=total_survival_rounds"));
    QVERIFY(populatedLeaderboard.startsWith("HTTP/1.1 200 OK"));
    const QJsonArray leaderboardEntries = QJsonDocument::fromJson(
        responseBody(populatedLeaderboard)).object().value("leaderboard").toArray();
    QCOMPARE(leaderboardEntries.size(), 1);
    QCOMPARE(leaderboardEntries.first().toObject().value("username").toString(),
             QString("history-viewer"));
    const QByteArray playerStats = sendRequest(
        server.port(),
        requestFor(server.port(), "GET", "/api/siapa/stats/history-viewer"));
    QVERIFY(playerStats.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject statsPayload = QJsonDocument::fromJson(
        responseBody(playerStats)).object();
    QCOMPARE(statsPayload.value("stats").toObject()
        .value("totalPoints").toInt(), 25);

    const QByteArray joined = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/chat/simulate",
            R"({"authorName":"viewer-one","message":"!join"})"));
    QVERIFY(joined.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject joinPayload = QJsonDocument::fromJson(responseBody(joined)).object();
    QCOMPARE(joinPayload.value("siapaAction").toObject()
        .value("accepted").toBool(), true);
    QCOMPARE(siapaEngine.publicState().value("players").toInt(), 1);

    const QByteArray botJoin = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/bot/simulate-chat",
            R"({"authorName":"viewer-two","message":"!join"})"));
    QVERIFY(botJoin.startsWith("HTTP/1.1 200 OK"));
    QCOMPARE(QJsonDocument::fromJson(responseBody(botJoin))
        .object().value("botProcessed").toBool(), true);
    QCOMPARE(siapaEngine.publicState().value("players").toInt(), 2);

    const QByteArray blockedQuiz = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/quiz/action",
            R"({"action":"start","questions":[{"clue":"Fruit","answer":"apple"}]})"));
    QVERIFY(blockedQuiz.startsWith("HTTP/1.1 409 Conflict"));

    const QByteArray directJoin = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/siapa/action",
            R"({"action":"join","username":"viewer-three"})"));
    QVERIFY(directJoin.startsWith("HTTP/1.1 200 OK"));
    QVERIFY(QJsonDocument::fromJson(responseBody(directJoin))
        .object().value("success").toBool());
    QCOMPARE(siapaEngine.publicState().value("players").toInt(), 3);

    for (int tick = 0; tick < 40; ++tick) {
        QVERIFY(QMetaObject::invokeMethod(
            &siapaEngine, "tick", Qt::DirectConnection));
    }
    QCOMPARE(siapaEngine.status(), QString("running"));
    const QByteArray directInput = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/siapa/action",
            R"({"action":"input","username":"viewer-one","choice":1})"));
    QVERIFY(directInput.startsWith("HTTP/1.1 200 OK"));
    QVERIFY(QJsonDocument::fromJson(responseBody(directInput))
        .object().value("success").toBool());

    const QByteArray stopped = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/siapa/action",
            R"({"action":"stop"})"));
    QVERIFY(stopped.startsWith("HTTP/1.1 200 OK"));
    QCOMPARE(siapaEngine.status(), QString("idle"));

    const QByteArray sourceContractStart = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/siapa/action",
            R"({"action":"start","username":"source-contract","seconds":10})"));
    QVERIFY(sourceContractStart.startsWith("HTTP/1.1 200 OK"));
    QCOMPARE(siapaEngine.status(), QString("lobby"));
    const QByteArray sourceContractStop = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/siapa/action",
            R"({"action":"stop","username":"source-contract"})"));
    QVERIFY(sourceContractStop.startsWith("HTTP/1.1 200 OK"));
    QCOMPARE(siapaEngine.status(), QString("idle"));
}

void LocalCompatibilityServerTest::streamsOverlayStateOverSse()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::labirin::LabirinGameEngine engine;
    jule::LocalCompatibilityServer server(engine, directory.path());
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    QTcpSocket client;
    QByteArray events;
    connect(&client, &QTcpSocket::readyRead, &client, [&] {
        events += client.readAll();
    });
    client.connectToHost(QHostAddress::LocalHost, server.port());
    QTRY_COMPARE_WITH_TIMEOUT(client.state(), QAbstractSocket::ConnectedState, 2000);

    const QByteArray request = requestFor(
        server.port(), "GET", "/api/realtime/monitor?topics=overlay,speech");
    QCOMPARE(client.write(request), qint64(request.size()));
    QTRY_VERIFY_WITH_TIMEOUT(events.contains("event: monitor.snapshot"), 2000);

    QVERIFY(engine.start("SSE test").success);
    QTRY_VERIFY_WITH_TIMEOUT(events.contains("event: monitor.overlay"), 2000);
    client.abort();
}

void LocalCompatibilityServerTest::streamsMediaShareStateOverSse()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::labirin::LabirinGameEngine gameEngine;
    jule::games::MediaShareEngine mediaShareEngine(
        directory.filePath("media-share.json"));
    jule::LocalCompatibilityServer server(gameEngine, directory.path());
    server.setMediaShareEngine(&mediaShareEngine);
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    QTcpSocket client;
    QByteArray events;
    connect(&client, &QTcpSocket::readyRead, &client, [&] {
        events += client.readAll();
    });
    client.connectToHost(QHostAddress::LocalHost, server.port());
    QTRY_COMPARE_WITH_TIMEOUT(client.state(), QAbstractSocket::ConnectedState, 2000);

    const QByteArray request = requestFor(
        server.port(), "GET", "/api/mediashare/stream");
    QCOMPARE(client.write(request), qint64(request.size()));
    QTRY_VERIFY_WITH_TIMEOUT(events.contains("event: mediashare-init"), 2000);

    QVERIFY(mediaShareEngine.submit(
        "https://www.youtube.com/watch?v=dQw4w9WgXcQ",
        "viewer",
        {},
        15).success);
    QTRY_VERIFY_WITH_TIMEOUT(events.contains("event: mediashare-state"), 2000);
    QVERIFY(events.contains("\"username\":\"viewer\""));
    client.abort();
}

void LocalCompatibilityServerTest::servesPersistentLabirinStats()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::labirin::LabirinHistoryStore history(
        QDir(directory.path()).filePath("labirin-history.json"));
    QVERIFY(history.recordGameResult({
        {"sessionId", "history-session"},
        {"players", QVariantList{
            QVariantMap{
                {"username", "history-user"},
                {"displayName", "History User"},
                {"finishRank", 1},
                {"finishTime", 12.25},
                {"moveCount", 7}
            }
        }}
    }));

    jule::labirin::LabirinGameEngine engine;
    jule::LocalCompatibilityServer server(engine, directory.path(), &history);
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    const QByteArray leaderboard = sendRequest(
        server.port(),
        requestFor(server.port(), "GET", "/api/labirin/leaderboard?limit=1"));
    QVERIFY(leaderboard.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject leaderboardPayload =
        QJsonDocument::fromJson(responseBody(leaderboard)).object();
    const QJsonArray entries = leaderboardPayload.value("leaderboard").toArray();
    QCOMPARE(static_cast<int>(entries.size()), 1);
    QCOMPARE(entries[0].toObject().value("username").toString(), QString("history-user"));

    const QByteArray stats = sendRequest(
        server.port(),
        requestFor(server.port(), "GET", "/api/labirin/stats/%40HISTORY-USER"));
    QVERIFY(stats.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject statsPayload = QJsonDocument::fromJson(responseBody(stats)).object();
    const QJsonObject playerStats = statsPayload.value("stats").toObject();
    QCOMPARE(playerStats.value("gamesPlayed").toInt(), 1);
    QCOMPARE(playerStats.value("wins").toInt(), 1);
}

void LocalCompatibilityServerTest::persistsStoryAndInteractionWarFlows()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::games::StoryStore storyStore(
        directory.filePath("stories.json"));
    jule::games::InteractionWarStore interactionStore(
        directory.filePath("interaction-war.json"));
    jule::labirin::LabirinGameEngine gameEngine;
    jule::LocalCompatibilityServer server(gameEngine, directory.path());
    server.setStoryStore(&storyStore);
    server.setInteractionWarStore(&interactionStore);
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    const QByteArray savedStory = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/story/action",
            R"({"action":"save","title":"Petualangan","genre":"Fantasi","text":"Kalimat pertama. Kalimat kedua!"})"));
    QVERIFY(savedStory.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject savedPayload =
        QJsonDocument::fromJson(responseBody(savedStory)).object();
    const QString storyId = savedPayload.value("storyId").toString();
    QVERIFY(!storyId.isEmpty());

    const QByteArray listedStories = sendRequest(
        server.port(),
        requestFor(server.port(), "GET", "/api/story/stories"));
    QVERIFY(listedStories.startsWith("HTTP/1.1 200 OK"));
    QCOMPARE(QJsonDocument::fromJson(responseBody(listedStories)).object()
                 .value("stories").toArray().size(), 1);
    const QByteArray loadedStory = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/story/action",
            QJsonDocument(QJsonObject{
                {"action", "load"},
                {"storyId", storyId}
            }).toJson(QJsonDocument::Compact)));
    QVERIFY(loadedStory.startsWith("HTTP/1.1 200 OK"));
    QCOMPARE(QJsonDocument::fromJson(responseBody(loadedStory)).object()
                 .value("state").toObject()
                 .value("totalSentences").toInt(), 2);

    const QByteArray settings = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/interaction-war/settings",
            R"({"settings":{"itemCosts":{"sandal":0}}})"));
    QVERIFY(settings.startsWith("HTTP/1.1 200 OK"));
    const QByteArray actionBody = R"({"command":"!sandal @target","actor":"viewer","username":"viewer","platform":"simulasi","platformUserId":"viewer-id","eventId":"iw-event-1"})";
    const QByteArray action = sendRequest(
        server.port(),
        requestFor(
            server.port(), "POST", "/api/interaction-war/action", actionBody));
    QVERIFY(action.startsWith("HTTP/1.1 200 OK"));
    QCOMPARE(QJsonDocument::fromJson(responseBody(action)).object()
                 .value("rewardConfirmed").toBool(), true);
    const QByteArray duplicate = sendRequest(
        server.port(),
        requestFor(
            server.port(), "POST", "/api/interaction-war/action", actionBody));
    QVERIFY(duplicate.startsWith("HTTP/1.1 409 Conflict"));
    const QByteArray history = sendRequest(
        server.port(),
        requestFor(
            server.port(), "GET", "/api/interaction-war/history?limit=10"));
    QVERIFY(history.startsWith("HTTP/1.1 200 OK"));
    QCOMPARE(QJsonDocument::fromJson(responseBody(history)).object()
                 .value("history").toArray().size(), 1);

    const QByteArray paidWithoutCloud = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/chat/simulate",
            R"({"platform":"tiktok","authorName":"viewer","platformUserId":"viewer-live-id","eventId":"iw-live-1","message":"!tomat"})"));
    QVERIFY(paidWithoutCloud.startsWith("HTTP/1.1 503 Service Unavailable"));
    const QByteArray unchangedHistory = sendRequest(
        server.port(),
        requestFor(
            server.port(), "GET", "/api/interaction-war/history?limit=10"));
    QCOMPARE(QJsonDocument::fromJson(responseBody(unchangedHistory)).object()
                 .value("history").toArray().size(), 1);
}

void LocalCompatibilityServerTest::servesSafeLocalConfiguration()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::SettingsStore settingsStore(
        QDir(directory.path()).filePath("settings.json"));
    jule::AppSettings settings;
    bool settingsCallbackCalled = false;
    jule::labirin::LabirinGameEngine engine;
    jule::LocalCompatibilityServer server(
        engine, directory.path(), nullptr, &settingsStore, &settings,
        [&settingsCallbackCalled](const jule::AppSettings &updated) {
            settingsCallbackCalled = updated.tiktokUsername == "streamer";
        });
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    const QByteArray initial = sendRequest(
        server.port(), requestFor(server.port(), "GET", "/api/config"));
    QVERIFY(initial.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject publicConfig = QJsonDocument::fromJson(responseBody(initial)).object();
    QVERIFY(publicConfig.value("geminiApiKey").toString().isEmpty());
    QCOMPARE(publicConfig.value("secureStorageAvailable").toBool(), false);
    QVERIFY(!publicConfig.contains("GEMINI_API_KEY"));

    const QByteArray body =
        R"({"tiktokUsername":"streamer","ytTargetGoal":"2500","model":"gemini-2.5-flash","voiceSpeed":"fast","geminiApiKey":""})";
    const QByteArray saved = sendRequest(
        server.port(), requestFor(server.port(), "POST", "/api/config", body));
    QVERIFY(saved.startsWith("HTTP/1.1 200 OK"));
    QVERIFY(QJsonDocument::fromJson(responseBody(saved))
        .object().value("success").toBool());
    QCOMPARE(settings.tiktokUsername, QString("streamer"));
    QCOMPARE(settings.ytTargetGoal, 2500);
    QCOMPARE(settings.geminiModel, QString("gemini-2.5-flash"));
    QCOMPARE(settings.voiceSpeed, QString("fast"));
    QVERIFY(settingsCallbackCalled);
    QCOMPARE(settingsStore.load().tiktokUsername, QString("streamer"));
}

void LocalCompatibilityServerTest::refusesCredentialsWithoutPartialSettingsUpdates()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::SettingsStore settingsStore(
        QDir(directory.path()).filePath("settings.json"));
    jule::AppSettings settings;
    settings.tiktokUsername = "unchanged";
    jule::labirin::LabirinGameEngine engine;
    jule::LocalCompatibilityServer server(
        engine, directory.path(), nullptr, &settingsStore, &settings);
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    const QByteArray body =
        R"({"tiktokUsername":"should-not-save","geminiApiKey":"fake-test-secret"})";
    const QByteArray response = sendRequest(
        server.port(), requestFor(server.port(), "POST", "/api/config", body));
    QVERIFY(response.startsWith("HTTP/1.1 503 Service Unavailable"));
    QCOMPARE(settings.tiktokUsername, QString("unchanged"));
    QVERIFY(!QFile::exists(QDir(directory.path()).filePath("settings.json")));

    const QByteArray invalidCredential = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/config",
            R"({"tiktokUsername":"should-not-save","geminiApiKey":"invalid\ncredential"})"));
    QVERIFY(invalidCredential.startsWith("HTTP/1.1 400 Bad Request"));
    QCOMPARE(settings.tiktokUsername, QString("unchanged"));
    QVERIFY(!QFile::exists(QDir(directory.path()).filePath("settings.json")));

    const QByteArray conflictingAliases = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/config",
            R"({"geminiApiKey":"first","geminiKey":"second"})"));
    QVERIFY(conflictingAliases.startsWith("HTTP/1.1 400 Bad Request"));
    QVERIFY(!QFile::exists(QDir(directory.path()).filePath("settings.json")));
}

void LocalCompatibilityServerTest::storesSecretsOutsideSettingsAndMasksThem()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    credentialTargetPrefix_ = QStringLiteral("JULE Studio Native Test ") +
        QUuid::createUuid().toString(QUuid::WithoutBraces);
    jule::CredentialStore credentialStore(credentialTargetPrefix_);
    if (!credentialStore.isAvailable()) {
        QSKIP("Windows Credential Manager is only available on Windows.");
    }

    jule::SettingsStore settingsStore(
        QDir(directory.path()).filePath("settings.json"));
    jule::AppSettings settings;
    jule::labirin::LabirinGameEngine engine;
    jule::LocalCompatibilityServer server(
        engine, directory.path(), nullptr, &settingsStore, &settings);
    server.setCredentialStore(&credentialStore);
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    const QByteArray body = R"({
        "tiktokUsername":"streamer",
        "geminiApiKey":"test-gemini-secret",
        "deepgramApiKey":"test-deepgram-secret",
        "tiktokApiKey":"test-tiktok-secret"
    })";
    const QByteArray saved = sendRequest(
        server.port(), requestFor(server.port(), "POST", "/api/config", body));
    QVERIFY(saved.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject savedConfig =
        QJsonDocument::fromJson(responseBody(saved))
            .object().value("config").toObject();
    QCOMPARE(savedConfig.value("secureStorageAvailable").toBool(), true);
    QCOMPARE(savedConfig.value("geminiKeySet").toBool(), true);
    QVERIFY(savedConfig.value("geminiApiKey").toString().contains("••••"));
    QCOMPARE(savedConfig.value("deepgramApiKeySet").toBool(), true);
    QCOMPARE(savedConfig.value("tiktokApiKeySet").toBool(), true);
    QVERIFY(!responseBody(saved).contains("test-gemini-secret"));
    QVERIFY(!responseBody(saved).contains("test-deepgram-secret"));
    QVERIFY(!responseBody(saved).contains("test-tiktok-secret"));

    QFile settingsFile(QDir(directory.path()).filePath("settings.json"));
    QVERIFY(settingsFile.open(QIODevice::ReadOnly));
    const QByteArray persistedSettings = settingsFile.readAll();
    QVERIFY(!persistedSettings.contains("test-gemini-secret"));
    QVERIFY(!persistedSettings.contains("test-deepgram-secret"));
    QVERIFY(!persistedSettings.contains("test-tiktok-secret"));
    settingsFile.close();

    const QByteArray cleared = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/config", R"({"clearDeepgramApiKey":true})"));
    QVERIFY(cleared.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject clearedConfig =
        QJsonDocument::fromJson(responseBody(cleared))
            .object().value("config").toObject();
    QCOMPARE(clearedConfig.value("geminiKeySet").toBool(), true);
    QCOMPARE(clearedConfig.value("deepgramApiKeySet").toBool(), false);
    QCOMPARE(clearedConfig.value("tiktokApiKeySet").toBool(), true);

}

void LocalCompatibilityServerTest::cleanup()
{
    if (credentialTargetPrefix_.isEmpty()) {
        return;
    }

    try {
        jule::CredentialStore credentialStore(credentialTargetPrefix_);
        if (credentialStore.isAvailable()) {
            credentialStore.applyChanges({
                {jule::CredentialId::GeminiApiKey, std::nullopt},
                {jule::CredentialId::DeepgramApiKey, std::nullopt},
                {jule::CredentialId::TikTokApiKey, std::nullopt}
            });
        }
    } catch (const std::exception &error) {
        credentialTargetPrefix_.clear();
        QFAIL(qPrintable(QString::fromUtf8(error.what())));
    }
    credentialTargetPrefix_.clear();
}

void LocalCompatibilityServerTest::streamsSimulatedChatAndClearsRecentMessages()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::labirin::LabirinGameEngine engine;
    jule::LocalCompatibilityServer server(engine, directory.path());
    QVERIFY2(server.listen(), qPrintable(server.errorString()));

    QTcpSocket client;
    QByteArray events;
    connect(&client, &QTcpSocket::readyRead, &client, [&] {
        events += client.readAll();
    });
    client.connectToHost(QHostAddress::LocalHost, server.port());
    QTRY_COMPARE_WITH_TIMEOUT(client.state(), QAbstractSocket::ConnectedState, 2000);
    const QByteArray streamRequest = requestFor(
        server.port(), "GET", "/api/chat/stream");
    QCOMPARE(client.write(streamRequest), qint64(streamRequest.size()));
    QTRY_VERIFY_WITH_TIMEOUT(events.contains("event: init"), 2000);

    const QByteArray simulationBody =
        R"({"platform":"simulasi","authorName":"Viewer One","message":"Halo JULE","isOwner":true})";
    const QByteArray simulation = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/chat/simulate", simulationBody));
    QVERIFY(simulation.startsWith("HTTP/1.1 200 OK"));
    QTRY_VERIFY_WITH_TIMEOUT(events.contains("event: message"), 2000);

    const QByteArray recent = sendRequest(
        server.port(), requestFor(server.port(), "GET", "/api/chat/recent?limit=1"));
    QVERIFY(recent.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject recentPayload = QJsonDocument::fromJson(responseBody(recent)).object();
    QCOMPARE(recentPayload.value("count").toInt(), 1);
    const QJsonObject message = recentPayload.value("messages").toArray()[0].toObject();
    QCOMPARE(message.value("message").toString(), QString("Halo JULE"));
    QCOMPARE(message.value("author").toObject().value("name").toString(), QString("Viewer One"));

    const QByteArray botSimulation = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/bot/simulate-chat",
            R"({"authorName":"Bot Tester","message":"!labirin"})"));
    QVERIFY(botSimulation.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject botPayload =
        QJsonDocument::fromJson(responseBody(botSimulation)).object();
    QCOMPARE(botPayload.value("success").toBool(), true);
    QCOMPARE(botPayload.value("botProcessed").toBool(), false);
    const QJsonObject botItem = botPayload.value("item").toObject();
    QCOMPARE(botItem.value("platform").toString(), QString("simulasi"));
    QCOMPARE(botItem.value("type").toString(), QString("chat"));
    QCOMPARE(botItem.value("message").toString(), QString("!labirin"));
    QVERIFY(!botItem.value("author").toObject().value("isOwner").toBool());
    QVERIFY(!botItem.value("author").toObject().value("isAdmin").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(events.contains("\"message\":\"!labirin\""), 2000);

    const QByteArray gift = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/chat/simulate",
            R"({"type":"gift","platform":"tiktok","authorName":"Gift Viewer","giftName":"Rose","coinValue":75,"repeatCount":2,"giftPictureUrl":"https://example.com/rose.png"})"));
    QVERIFY(gift.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject giftItem =
        QJsonDocument::fromJson(responseBody(gift)).object()
            .value("item").toObject();
    QCOMPARE(giftItem.value("type").toString(), QString("gift"));
    QCOMPARE(giftItem.value("giftName").toString(), QString("Rose"));
    QCOMPARE(giftItem.value("coinValue").toInt(), 75);
    QCOMPARE(giftItem.value("repeatCount").toInt(), 2);

    const QByteArray superchat = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/chat/simulate",
            R"({"type":"superchat","authorName":"Supporter","message":"Terima kasih","amount":"Rp 50000","coinValue":500,"color":"#12abef"})"));
    QVERIFY(superchat.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject superchatItem =
        QJsonDocument::fromJson(responseBody(superchat)).object()
            .value("item").toObject();
    QCOMPARE(superchatItem.value("type").toString(), QString("superchat"));
    QCOMPARE(superchatItem.value("giftType").toString(), QString("superchat"));
    QCOMPARE(superchatItem.value("purchaseAmount").toString(), QString("Rp 50000"));
    QCOMPARE(superchatItem.value("color").toString(), QString("#12abef"));

    const QByteArray member = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/chat/simulate",
            R"({"type":"member","authorName":"New Member","memberTier":"Gold","message":"","milestoneMonths":12})"));
    QVERIFY(member.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject memberItem =
        QJsonDocument::fromJson(responseBody(member)).object()
            .value("item").toObject();
    QCOMPARE(memberItem.value("type").toString(), QString("member"));
    QCOMPARE(memberItem.value("memberTier").toString(), QString("Gold"));
    QCOMPARE(memberItem.value("milestoneMonths").toInt(), 12);
    QVERIFY(memberItem.value("author").toObject().value("isMember").toBool());
    QCOMPARE(
        memberItem.value("message").toString(),
        QString("bergabung sebagai Gold baru"));

    const QByteArray follow = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/chat/simulate",
            R"({"type":"follow","authorName":"New Follower"})"));
    QVERIFY(follow.startsWith("HTTP/1.1 200 OK"));
    const QJsonObject followItem =
        QJsonDocument::fromJson(responseBody(follow)).object()
            .value("item").toObject();
    QCOMPARE(followItem.value("type").toString(), QString("follow"));
    QCOMPARE(followItem.value("message").toString(), QString("baru saja mem-follow live!"));

    const QByteArray unsupported = sendRequest(
        server.port(),
        requestFor(server.port(), "POST", "/api/chat/simulate",
                   R"({"type":"share"})"));
    QVERIFY(unsupported.startsWith("HTTP/1.1 501 Not Implemented"));

    const QByteArray unsafeImage = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/chat/simulate",
            R"json({"type":"gift","giftPictureUrl":"javascript:alert(1)"})json"));
    QVERIFY(unsafeImage.startsWith("HTTP/1.1 400 Bad Request"));
    const QByteArray invalidRepeat = sendRequest(
        server.port(),
        requestFor(
            server.port(),
            "POST",
            "/api/chat/simulate",
            R"({"type":"gift","repeatCount":0})"));
    QVERIFY(invalidRepeat.startsWith("HTTP/1.1 400 Bad Request"));
    QVERIFY(events.count("event: message") >= 6);
    for (const QByteArray &eventType : {
             QByteArray("gift"), QByteArray("superchat"),
             QByteArray("member"), QByteArray("follow")}) {
        const QByteArray eventMarker = QByteArray("\"type\":\"") + eventType + "\"";
        QVERIFY(events.contains(eventMarker));
    }

    const QByteArray cleared = sendRequest(
        server.port(), requestFor(server.port(), "POST", "/api/chat/clear"));
    QVERIFY(cleared.startsWith("HTTP/1.1 200 OK"));
    QTRY_VERIFY_WITH_TIMEOUT(events.contains("event: clear"), 2000);
    const QByteArray emptyRecent = sendRequest(
        server.port(), requestFor(server.port(), "GET", "/api/chat/recent"));
    QVERIFY(emptyRecent.startsWith("HTTP/1.1 200 OK"));
    QCOMPARE(
        QJsonDocument::fromJson(responseBody(emptyRecent))
            .object().value("count").toInt(),
        0);
    client.abort();
}

QTEST_GUILESS_MAIN(LocalCompatibilityServerTest)

#include "local_compatibility_server_test.moc"
