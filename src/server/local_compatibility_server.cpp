#include "local_compatibility_server.h"
#include "hosted_cloud_client.h"

#include <QDateTime>
#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRegularExpression>
#include <QStringList>
#include <QUrl>
#include <QUrlQuery>
#include <QTcpSocket>
#include <QVariantMap>
#include <QUuid>

#include <algorithm>
#include <cmath>
#include <exception>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>

#ifndef JULE_APP_VERSION
#define JULE_APP_VERSION "0.0.1"
#endif

namespace jule {
namespace {

constexpr qsizetype kMaximumHeaderBytes = 16 * 1024;
constexpr qsizetype kMaximumBodyBytes = 32 * 1024;
constexpr qsizetype kMaximumRequestBytes = kMaximumHeaderBytes + kMaximumBodyBytes + 4;
constexpr qsizetype kMaximumQueuedSseBytes = 64 * 1024;
constexpr int kMaximumChatMessages = 80;
constexpr int kMaximumEventStreams = 64;

QByteArray reasonPhrase(int statusCode)
{
    switch (statusCode) {
    case 200: return "OK";
    case 201: return "Created";
    case 204: return "No Content";
    case 308: return "Permanent Redirect";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 409: return "Conflict";
    case 405: return "Method Not Allowed";
    case 413: return "Content Too Large";
    case 415: return "Unsupported Media Type";
    case 431: return "Request Header Fields Too Large";
    case 501: return "Not Implemented";
    case 500: return "Internal Server Error";
    case 503: return "Service Unavailable";
    default: return "Error";
    }
}
QByteArray contentTypeForPath(const QString &path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == "html") return "text/html; charset=utf-8";
    if (suffix == "js") return "text/javascript; charset=utf-8";
    if (suffix == "css") return "text/css; charset=utf-8";
    if (suffix == "json") return "application/json; charset=utf-8";
    if (suffix == "svg") return "image/svg+xml";
    if (suffix == "png") return "image/png";
    if (suffix == "jpg" || suffix == "jpeg") return "image/jpeg";
    if (suffix == "webp") return "image/webp";
    if (suffix == "woff2") return "font/woff2";
    if (suffix == "mp3") return "audio/mpeg";
    if (suffix == "wav") return "audio/wav";
    return "application/octet-stream";
}

QVariantMap playerResultToVariant(
    const labirin::PlayerResult &result,
    int totalPlayers)
{
    QVariantMap payload = {
        {"success", result.success},
        {"reason", result.reason},
        {"moved", result.moved},
        {"finished", result.finished},
        {"rank", result.rank},
        {"moveCount", result.moveCount},
        {"direction", result.direction},
        {"totalPlayers", totalPlayers}
    };
    if (result.player) {
        payload.insert("username", result.player->username);
        payload.insert("x", result.player->x);
        payload.insert("y", result.player->y);
        payload.insert("userId", result.player->userId);
    }
    if (result.finishTime) {
        payload.insert("finishTime", *result.finishTime);
    }
    return payload;
}

} // namespace

LocalCompatibilityServer::LocalCompatibilityServer(
    labirin::LabirinGameEngine &gameEngine,
    QString overlayRoot,
    labirin::LabirinHistoryStore *historyStore,
    SettingsStore *settingsStore,
    AppSettings *settings,
    std::function<void(const AppSettings &)> settingsUpdated,
    QObject *parent)
    : QObject(parent),
      gameEngine_(gameEngine),
      singerAudioPlayer_(windowsSapiTts_),
      historyStore_(historyStore),
      settingsStore_(settingsStore),
      settings_(settings),
      settingsUpdated_(std::move(settingsUpdated)),
      overlayRoot_(QDir::cleanPath(std::move(overlayRoot)))
{
    if (settings_ && !settings_->ttsSettings.isEmpty()) {
        const games::TtsOperation configured =
            ttsEngine_.configureSettings(settings_->ttsSettings);
        if (!configured.success) {
            throw std::runtime_error(
                configured.message.toStdString());
        }
    }
    if (settings_ && !settings_->singerSettings.isEmpty()) {
        const games::SingerOperation configured =
            singerEngine_.configureSettings(settings_->singerSettings);
        if (!configured.success) {
            throw std::runtime_error(
                configured.message.toStdString());
        }
    }
    if (settings_) {
        botChatResponder_.setEnabled(settings_->aiChatResponsesEnabled);
    }

    connect(&server_, &QTcpServer::newConnection,
            this, &LocalCompatibilityServer::acceptConnections);
    connect(&botChatResponder_, &BotChatResponder::replyReady,
            this, &LocalCompatibilityServer::publishBotReply);
    connect(&botChatResponder_, &BotChatResponder::requestFailed,
            this, [](const QString &message) {
        qWarning().noquote() << "AI chat response failed:" << message;
    });
    connect(&storyGenerator_, &games::StoryGenerator::generated,
            this, [this](const QVariantMap &story) {
        QString storyId;
        try {
            if (!storyStore_) {
                throw std::runtime_error("Story storage is unavailable.");
            }
            storyId = storyStore_->save(
                story.value("title").toString(),
                story.value("genre").toString(),
                story.value("text").toString());
            if (!storyEngine_.start(
                    story.value("title").toString(),
                    story.value("genre").toString(),
                    story.value("text").toString())) {
                throw std::runtime_error("Generated Story could not be started.");
            }
        } catch (const std::exception &error) {
            QTcpSocket *socket = pendingStoryGenerationSocket_.data();
            pendingStoryGenerationSocket_.clear();
            qWarning() << "Could not save generated Story:" << error.what();
            if (socket) reject(socket, 503, "story_generation_save_failed");
            return;
        }
        QTcpSocket *socket = pendingStoryGenerationSocket_.data();
        pendingStoryGenerationSocket_.clear();
        if (socket) {
            respondJson(socket, 200, {
                {"success", true},
                {"storyId", storyId},
                {"story", story},
                {"state", storyEngine_.publicState()}
            });
        }
    });
    connect(&storyGenerator_, &games::StoryGenerator::failed,
            this, [this](const QString &message) {
        QTcpSocket *socket = pendingStoryGenerationSocket_.data();
        pendingStoryGenerationSocket_.clear();
        qWarning().noquote() << "Story generation failed:" << message;
        if (socket) {
            respondJson(socket, 502, {
                {"success", false},
                {"reason", "story_generation_failed"},
                {"message", message}
            });
        }
    });
    connect(&gameEngine_, &labirin::LabirinGameEngine::eventOccurred,
            this, [this](const QString &eventName, const QVariantMap &payload) {
        if (eventName == "LABIRIN_POINT_REWARD") {
            applyLabirinPointReward(payload);
        }
        if (votingEngine_ && votingEngine_->isShowingFinalResult()) {
            votingEngine_->dismissFinalResult();
            return;
        }
        publishOverlayState();
    });
    connect(&gameEngine_, &labirin::LabirinGameEngine::pointRewardsBatch,
            this, &LocalCompatibilityServer::applyLabirinPointRewardsBatch);
    connect(&heartbeatTimer_, &QTimer::timeout,
            this, &LocalCompatibilityServer::sendHeartbeat);
    heartbeatTimer_.setInterval(15000);
    connect(&liveBridgeManager_, &LiveBridgeManager::eventReceived,
            this, &LocalCompatibilityServer::handleLiveBridgeEvent);
    connect(&speechTranscriptionManager_, &SpeechTranscriptionManager::captionReceived,
            this, [this](const QVariantMap &caption) {
        publishChatEvent("speech-caption", caption);
    });
    connect(&warzoneEngine_, &games::WarzoneEngine::stateChanged,
            this, &LocalCompatibilityServer::publishOverlayState);
    connect(&warzoneEngine_, &games::WarzoneEngine::pointReward,
            this, [this](const QVariantMap &reward) {
        applyHostedGamePointReward(reward, QStringLiteral("warzone"));
    });
    connect(&ttsEngine_, &games::TtsEngine::stateChanged,
            this, &LocalCompatibilityServer::publishOverlayState);
    connect(&interactionWarEngine_, &games::InteractionWarEngine::eventOccurred,
            this, [this](const QVariantMap &event) {
        publishChatEvent("interaction-war", event);
    });
    connect(&interactionWarEngine_, &games::InteractionWarEngine::storageError,
            this, [](const QString &message) {
        qWarning().noquote() << "Interaction War storage error:" << message;
    });
    connect(&singerEngine_, &games::SingerEngine::stateChanged,
            this, [this] {
        const QVariantMap state = singerEngine_.publicState();
        const QVariant current = state.value("current");
        if (!current.isValid() || current.isNull()) {
            singerAudioPlayer_.stop();
        } else if (state.value("paused").toBool()) {
            singerAudioPlayer_.pause();
        } else {
            singerAudioPlayer_.resume();
        }
        publishOverlayState();
    });
    connect(&singerEngine_, &games::SingerEngine::speechRequested,
            this, [this](const QString &text, const QString &) {
        singerAudioPlayer_.speak(
            text, {}, 1.05, 0.9,
            [this] { singerEngine_.completeCurrent(); });
    });
    connect(&singerAudioPlayer_, &games::SingerAudioPlayer::playbackFailed,
            this, [](const QString &message) {
        qWarning().noquote() << "Singer playback failed:" << message;
    });
}

void LocalCompatibilityServer::handleLiveBridgeEvent(
    const QString &type,
    const QVariantMap &payload)
{
    if (type == "live-status" && !payload.value("connected").toBool()) {
        botChatResponder_.setEnabled(false);
    }
    if (type == "live-session") {
        const QString sessionId = payload.value("videoId").toString();
        if (!sessionId.isEmpty() && sessionId != liveSessionId_) {
            liveSessionId_ = sessionId;
            liveEventCounts_.clear();
            liveLastEventType_.clear();
            liveLastEventAt_ = 0;
            liveViewerCountAvailable_ = false;
        }
        publishChatEvent("live-session", payload);
        return;
    }
    if (type == "live-status" || type == "live-retry" ||
        type == "live-warning" || type == "live-error") {
        if (type == "live-status" && payload.value("connected").toBool()) {
            const QString sessionId =
                payload.value("roomId").toString();
            if (!sessionId.isEmpty() && sessionId != liveSessionId_) {
                liveSessionId_ = sessionId;
                liveEventCounts_.clear();
                liveLastEventType_.clear();
                liveLastEventAt_ = 0;
                liveViewerCountAvailable_ = false;
            }
        }
        publishChatEvent(type.toUtf8(), payload);
        return;
    }
    if (type == "viewer-count") {
        bool validCount = false;
        const qlonglong count =
            payload.value("count").toLongLong(&validCount);
        if (validCount && count >= 0 && count <= 10000000) {
            liveViewerCount_ = count;
            liveViewerCountAvailable_ = true;
            publishChatEvent("viewer-count", payload);
        }
        return;
    }
    const QStringList routedEventTypes = {
        "chat", "gift", "superchat", "member", "follow", "share", "like"
    };
    if (routedEventTypes.contains(type)) {
        const QString platform =
            payload.value("platform").toString().trimmed().toLower();
        if (payload.value("isHistorical").toBool()) {
            const QString authorName =
                payload.value("authorName").toString().trimmed();
            const QVariantMap item{
                {"id", payload.value("eventId").isValid()
                     ? payload.value("eventId")
                     : QUuid::createUuid().toString(QUuid::WithoutBraces)},
                {"platform", platform},
                {"type", type},
                {"author", QVariantMap{
                    {"name", authorName},
                    {"username", authorName},
                    {"platformUserId",
                     payload.value("platformUserId", authorName)}
                }},
                {"message", payload.value("message")},
                {"giftName", payload.value("giftName")},
                {"repeatCount", payload.value("repeatCount", 1)},
                {"coinValue", payload.value("coinValue")},
                {"timestamp", QDateTime::currentMSecsSinceEpoch()}
            };
            chatMessages_.push_back(item);
            if (chatMessages_.size() > kMaximumChatMessages) {
                chatMessages_.remove(0);
            }
            publishChatEvent("message", item);
            singerEngine_.handleLiveEvent(type, payload);
            return;
        }
        const QString eventId = payload.value("eventId").toString();
        if (!rememberLiveCommandEvent(platform, eventId)) {
            return;
        }
        liveLastEventType_ = type;
        liveLastEventAt_ = QDateTime::currentMSecsSinceEpoch();
        liveEventCounts_.insert(
            type, liveEventCounts_.value(type).toInt() + 1);
        QJsonObject chatInput{
            {"type", type},
            {"platform", platform},
            {"authorName", payload.value("authorName").toString()},
            {"message", payload.value("message").toString()}
        };
        static const QStringList chatFields = {
            "platformUserId", "eventId", "isOwner", "isMod", "isMember",
            "amount", "purchaseAmount", "coinValue", "giftType",
            "giftName", "giftIcon", "giftPictureUrl", "color",
            "memberTier", "repeatCount", "level", "milestoneMonths",
            "isGiftRedemption", "count"
        };
        for (const QString &field : chatFields) {
            const QVariant value = field == "memberTier" &&
                    !payload.contains(field)
                ? payload.value("tier")
                : payload.value(field);
            if (value.isValid() && !value.isNull()) {
                chatInput.insert(field, QJsonValue::fromVariant(value));
            }
        }
        serveChatSimulation(
            nullptr,
            QJsonDocument(chatInput).toJson(QJsonDocument::Compact),
            false,
            true);
        singerEngine_.handleLiveEvent(type, payload);
        return;
    }
    if (!type.isEmpty()) {
        liveLastEventType_ = type;
        liveLastEventAt_ = QDateTime::currentMSecsSinceEpoch();
        liveEventCounts_.insert(
            type, liveEventCounts_.value(type).toInt() + 1);
    }
    singerEngine_.handleLiveEvent(type, payload);
    publishChatEvent(type.toUtf8(), payload);
}

bool LocalCompatibilityServer::rememberLiveCommandEvent(
    const QString &platform,
    const QString &eventId)
{
    if (eventId.trimmed().isEmpty()) return true;
    const QString key =
        platform.trimmed().toLower() + QLatin1Char(':') + eventId.trimmed();
    if (processedLiveCommandEventIds_.contains(key)) return false;
    processedLiveCommandEventIds_.insert(key);
    processedLiveCommandEventOrder_.enqueue(key);
    while (processedLiveCommandEventOrder_.size() > 2000) {
        processedLiveCommandEventIds_.remove(
            processedLiveCommandEventOrder_.dequeue());
    }
    return true;
}

bool LocalCompatibilityServer::routeLiveChat(const QVariantMap &payload)
{
    if (payload.value("isHistorical").toBool()) return true;
    const QString platform =
        payload.value("platform").toString().trimmed().toLower();
    if (platform != "tiktok" && platform != "youtube") return false;
    const QString eventId = payload.value("eventId").toString().trimmed();
    if (!rememberLiveCommandEvent(platform, eventId)) return true;

    const QString authorName =
        payload.value("authorName").toString().trimmed();
    const QString platformUserId =
        payload.value("platformUserId").toString().trimmed();
    const QString message = payload.value("message").toString().trimmed();
    if (authorName.isEmpty() || message.isEmpty()) return false;
    const QString command = message.toCaseFolded();
    const auto isJoinCommand = [&command] {
        return command == "join" || command == "!join" ||
            command == "gabung" || command == "!gabung" ||
            command == "masuk" || command == "!masuk";
    };

    if (ttsEngine_.isActive()) return true;
    QVariantMap commandEvent{
        {"platform", platform},
        {"eventId", eventId},
        {"authorName", authorName},
        {"command", message}
    };
    if (interactionWarEngine_.isInteractionWarCommand(message)) {
        QPointer<LocalCompatibilityServer> guardedServer(this);
        processInteractionWarCommand(
            message,
            platform,
            platformUserId,
            authorName.toLower().replace(QRegularExpression("\\s+"), "_"),
            authorName,
            eventId,
            [guardedServer, commandEvent, platform, eventId, authorName](
                const games::InteractionWarOperation &result,
                bool rewardConfirmed) mutable {
                if (!guardedServer) return;
                commandEvent.insert("accepted", result.success);
                commandEvent.insert("rewardConfirmed", rewardConfirmed);
                if (!result.reason.isEmpty()) {
                    commandEvent.insert("reason", result.reason);
                }
                commandEvent.insert("message", result.message);
                if (result.success) {
                    commandEvent.insert("event", result.event);
                }
                guardedServer->publishChatEvent("bot-command", commandEvent);
                if (!result.success && !result.message.isEmpty()) {
                    guardedServer->publishBotReply(
                        platform, eventId, authorName, result.message);
                }
            });
        return true;
    }
    if (warzoneEngine_.isActive()) {
        if (isJoinCommand()) {
            const games::WarzoneOperation joined =
                warzoneEngine_.join(
                    authorName, platform, platformUserId, eventId);
            commandEvent.insert("accepted", joined.success);
            commandEvent.insert("message", joined.message);
            publishChatEvent("bot-command", commandEvent);
            publishOverlayState();
        }
        return true;
    }
    if (siapaEngine_ && siapaEngine_->isActive()) {
        bool handled = true;
        if (isJoinCommand()) {
            const games::SiapaResult joined = siapaEngine_->join(
                authorName,
                platform,
                platformUserId);
            commandEvent.insert("accepted", joined.success);
            commandEvent.insert("message", joined.message);
        } else if (command == "!kiri" || command == "kiri" ||
                   command == "!kanan" || command == "kanan" ||
                   command.startsWith("!pilih") ||
                   QRegularExpression(QStringLiteral("^!?[1-5]$"))
                       .match(command).hasMatch()) {
            const bool accepted =
                siapaEngine_->handlePlayerInput(authorName, command);
            commandEvent.insert("accepted", accepted);
            commandEvent.insert(
                "message",
                accepted ? QStringLiteral("Pilihan Siapa diterima.")
                         : QStringLiteral("Pilihan tidak valid untuk ronde ini."));
        } else {
            handled = false;
        }
        if (handled) {
            publishChatEvent("bot-command", commandEvent);
            publishOverlayState();
        }
        return true;
    }
    if (gameEngine_.isActive()) {
        if (gameEngine_.isLobby() && isJoinCommand()) {
            const labirin::PlayerResult joined = gameEngine_.join(
                authorName,
                {},
                platform,
                platformUserId);
            commandEvent.insert("accepted", joined.success);
            commandEvent.insert("message", joined.reason);
            publishChatEvent("bot-command", commandEvent);
            publishOverlayState();
        } else if (gameEngine_.isPlaying()) {
            static const QHash<QString, QString> movementCommands = {
                {"!atas", "atas"}, {"atas", "atas"}, {"!up", "atas"},
                {"up", "atas"}, {"!w", "atas"}, {"w", "atas"},
                {"!bawah", "bawah"}, {"bawah", "bawah"},
                {"!down", "bawah"}, {"down", "bawah"},
                {"!s", "bawah"}, {"s", "bawah"},
                {"!kiri", "kiri"}, {"kiri", "kiri"},
                {"!left", "kiri"}, {"left", "kiri"},
                {"!a", "kiri"}, {"a", "kiri"},
                {"!kanan", "kanan"}, {"kanan", "kanan"},
                {"!right", "kanan"}, {"right", "kanan"},
                {"!d", "kanan"}, {"d", "kanan"}
            };
            const auto direction = movementCommands.constFind(command);
            if (direction != movementCommands.cend()) {
                const labirin::PlayerResult moved =
                    gameEngine_.movePlayer(authorName, direction.value());
                commandEvent.insert("accepted", moved.success);
                commandEvent.insert("message", moved.reason);
                commandEvent.insert("moved", moved.moved);
                commandEvent.insert("finished", moved.finished);
                publishChatEvent("bot-command", commandEvent);
                publishOverlayState();
            }
        }
        return true;
    }
    if (votingEngine_ && votingEngine_->isActive()) {
        const bool accepted = votingEngine_->castVote(
            authorName,
            message,
            QVariantMap{
                {"platform", platform},
                {"platformUserId", platformUserId},
                {"username", authorName.toLower()
                    .replace(QRegularExpression("\\s+"), "_")},
                {"displayName", authorName}
            });
        commandEvent.insert("accepted", accepted);
        commandEvent.insert("message", accepted
            ? QStringLiteral("Vote diterima.")
            : QStringLiteral("Pilihan tidak cocok dengan opsi voting."));
        publishChatEvent("bot-command", commandEvent);
        publishOverlayState();
        return true;
    }
    if (quizEngine_ && quizEngine_->isActive()) {
        const games::QuizAnswerResult answer =
            quizEngine_->checkAnswer(authorName, message);
        if (answer.correct) {
            commandEvent.insert("accepted", true);
            commandEvent.insert("points", answer.points);
            commandEvent.insert("rank", answer.rank);
            if (!hostedCloudClient_ || platformUserId.isEmpty() ||
                eventId.isEmpty()) {
                commandEvent.insert("rewardConfirmed", false);
                commandEvent.insert(
                    "reason",
                    "live_quiz_reward_identity_or_service_unavailable");
                qWarning().noquote()
                    << "Live Quiz answer accepted without cloud points; "
                       "stable event identity or Hosted API is unavailable.";
            } else {
                const QByteArray idempotencyMaterial = QStringList{
                    platform,
                    platformUserId,
                    QStringLiteral("tebak_kata"),
                    eventId
                }.join(QLatin1Char('\n')).toUtf8();
                const QString idempotencyKey =
                    QStringLiteral("native:tebak-kata:%1")
                        .arg(QString::fromLatin1(
                            QCryptographicHash::hash(
                                idempotencyMaterial,
                                QCryptographicHash::Sha256).toHex()));
                QVariantMap transaction{
                    {"platform", platform},
                    {"platformUserId", platformUserId},
                    {"username", authorName.toLower()
                        .replace(QRegularExpression("\\s+"), "_")},
                    {"displayName", authorName},
                    {"amount", answer.points},
                    {"source", "tebak_kata"},
                    {"description", QStringLiteral(
                        "Jawaban benar Quiz oleh %1").arg(authorName)},
                    {"eventId", eventId},
                    {"idempotencyKey", idempotencyKey}
                };
                QPointer<LocalCompatibilityServer> guardedServer(this);
                hostedCloudClient_->applyPoints(
                    transaction,
                    [guardedServer, commandEvent](
                        bool requestSucceeded,
                        QVariantMap result,
                        QString errorMessage) mutable {
                        if (!guardedServer) return;
                        commandEvent.insert(
                            "rewardConfirmed",
                            requestSucceeded &&
                                (result.value("success").toBool() ||
                                 result.value("duplicate").toBool()));
                        if (!errorMessage.isEmpty()) {
                            commandEvent.insert("rewardError", errorMessage);
                        } else if (!requestSucceeded) {
                            commandEvent.insert(
                                "rewardError",
                                result.value("message").toString());
                        }
                        guardedServer->publishChatEvent(
                            "bot-command", commandEvent);
                    });
            }
            publishChatEvent("bot-command", commandEvent);
        }
        publishOverlayState();
        return true;
    }

    if (message.startsWith(QLatin1Char('!'))) {
        if (command == "!help" || command == "!bantuan") {
            publishBotReply(
                platform,
                eventId,
                authorName,
                QStringLiteral(
                    "Perintah: !join untuk ikut game, !atas/!bawah/!kiri/!kanan "
                    "untuk Labirin, !items untuk katalog item."));
            return true;
        }
        if (throwablesEngine_ && (command == "!items" || command == "!item")) {
            const QVariantList items = throwablesEngine_->listItems(true);
            QStringList summaries;
            for (const QVariant &entry : items) {
                const QVariantMap catalogItem = entry.toMap();
                summaries.push_back(QStringLiteral("%1 %2 (%3 poin)")
                    .arg(catalogItem.value("icon").toString())
                    .arg(catalogItem.value("name").toString())
                    .arg(catalogItem.value("price").toInt()));
            }
            publishBotReply(
                platform,
                eventId,
                authorName,
                items.isEmpty()
                    ? QStringLiteral("Saat ini belum ada item Throwables yang aktif.")
                    : QStringLiteral("Item aktif: %1").arg(
                          summaries.join(QStringLiteral(", "))));
            return true;
        }
    }
    return false;
}

bool LocalCompatibilityServer::maybeGenerateAiReply(
    const QString &platform,
    const QString &userId,
    const QString &userName,
    const QString &message,
    const QString &eventId,
    bool simulation)
{
    if (!settings_ || !settings_->aiChatResponsesEnabled ||
        (!simulation && !liveBridgeManager_.isRunning())) {
        botChatResponder_.setEnabled(false);
        return false;
    }
    botChatResponder_.setEnabled(true);
    QString apiKey;
    if (credentialStore_) {
        try {
            apiKey = credentialStore_->read(
                CredentialId::GeminiApiKey).value_or(QString());
            aiCredentialWarningLogged_ = false;
        } catch (const std::exception &error) {
            if (!aiCredentialWarningLogged_) {
                qWarning() << "Could not read the Gemini chat credential:"
                           << error.what();
                aiCredentialWarningLogged_ = true;
            }
        }
    }
    botChatResponder_.setCredentials(
        apiKey,
        settings_->geminiModel);
    return botChatResponder_.submit(
        platform, userId, userName, message, eventId);
}

void LocalCompatibilityServer::publishBotReply(
    const QString &platform,
    const QString &eventId,
    const QString &userName,
    const QString &message)
{
    const QString cleanMessage = message.trimmed().left(240);
    if (cleanMessage.isEmpty()) return;
    const QString cleanUserName =
        userName.trimmed().isEmpty() ? QStringLiteral("Viewer") : userName.trimmed();
    QVariantMap item{
        {"id", "bot-" + QUuid::createUuid().toString(QUuid::WithoutBraces)},
        {"eventId", eventId},
        {"platform", "jule"},
        {"type", "bot"},
        {"author", QVariantMap{
            {"name", "JULE"},
            {"username", "jule_studio_bot"},
            {"platformUserId", "jule_studio_bot"},
            {"isOwner", false},
            {"isAdmin", false},
            {"isModerator", false},
            {"isBot", true},
            {"replyTo", cleanUserName},
            {"sourcePlatform", platform},
            {"badges", QVariantList{QVariantMap{
                {"type", "bot"},
                {"label", "AI Co-Host"},
                {"icon", "robot"},
                {"color", "#ec4899"}
            }}}
        }},
        {"message", cleanMessage},
        {"isBot", true},
        {"timestamp", QDateTime::currentMSecsSinceEpoch()}
    };
    if (chatMessages_.size() == kMaximumChatMessages) {
        chatMessages_.remove(0);
    }
    chatMessages_.push_back(item);
    publishChatEvent("message", item);
    const games::SingerOperation queued =
        singerEngine_.enqueue("bot", cleanUserName, cleanMessage, 2);
    if (!queued.success && queued.reason != "singer_disabled") {
        qWarning().noquote() << "AI response could not enter Singer queue:"
                             << queued.message;
    }
}

LocalCompatibilityServer::~LocalCompatibilityServer()
{
    close();
}

bool LocalCompatibilityServer::listen(quint16 requestedPort)
{
    if (server_.isListening()) {
        errorString_ = "Local compatibility server is already listening.";
        return false;
    }

    const QString canonicalRoot =
        QDir::fromNativeSeparators(QFileInfo(overlayRoot_).canonicalFilePath());
    if (canonicalRoot.isEmpty() || !QFileInfo(canonicalRoot).isDir()) {
        errorString_ = "OBS overlay asset directory is unavailable.";
        return false;
    }
    overlayRoot_ = canonicalRoot;

    if (!server_.listen(QHostAddress::LocalHost, requestedPort)) {
        errorString_ = server_.errorString();
        return false;
    }
    errorString_.clear();
    heartbeatTimer_.start();
    return true;
}

void LocalCompatibilityServer::close()
{
    heartbeatTimer_.stop();
    singerEngine_.clear();
    server_.close();

    QSet<QTcpSocket *> sockets;
    for (QTcpSocket *socket : requestBuffers_.keys()) {
        sockets.insert(socket);
    }
    sockets.unite(eventStreams_);
    sockets.unite(chatEventStreams_);
    sockets.unite(mediaShareEventStreams_);
    sockets.unite(throwablesEventStreams_);
    requestBuffers_.clear();
    eventStreams_.clear();
    chatEventStreams_.clear();
    mediaShareEventStreams_.clear();
    throwablesEventStreams_.clear();
    for (QTcpSocket *socket : sockets) {
        socket->disconnect(this);
        socket->abort();
        socket->deleteLater();
    }
}

bool LocalCompatibilityServer::isListening() const
{
    return server_.isListening();
}

quint16 LocalCompatibilityServer::port() const
{
    return server_.serverPort();
}

QString LocalCompatibilityServer::errorString() const
{
    return errorString_;
}

void LocalCompatibilityServer::setCredentialStore(CredentialStore *credentialStore)
{
    credentialStore_ = credentialStore;
}

void LocalCompatibilityServer::setSiapaEngine(games::SiapaEngine *siapaEngine)
{
    if (siapaEngine_) {
        disconnect(siapaEngine_, &games::SiapaEngine::stateChanged,
                   this, &LocalCompatibilityServer::publishOverlayState);
        disconnect(siapaEngine_, &games::SiapaEngine::pointReward,
                   this, &LocalCompatibilityServer::applySiapaPointReward);
        disconnect(siapaEngine_, &games::SiapaEngine::pointRewardsBatch,
                   this, &LocalCompatibilityServer::applySiapaPointRewardsBatch);
    }
    siapaEngine_ = siapaEngine;
    if (siapaEngine_) {
        connect(siapaEngine_, &games::SiapaEngine::stateChanged,
                this, &LocalCompatibilityServer::publishOverlayState);
        connect(siapaEngine_, &games::SiapaEngine::pointReward,
                this, &LocalCompatibilityServer::applySiapaPointReward);
        connect(siapaEngine_, &games::SiapaEngine::pointRewardsBatch,
                this, &LocalCompatibilityServer::applySiapaPointRewardsBatch);
    }
}

void LocalCompatibilityServer::setQuizEngine(games::QuizEngine *quizEngine)
{
    if (quizEngine_) {
        disconnect(quizEngine_, &games::QuizEngine::stateChanged,
                   this, &LocalCompatibilityServer::publishOverlayState);
    }
    quizEngine_ = quizEngine;
    if (quizEngine_) {
        connect(quizEngine_, &games::QuizEngine::stateChanged,
                this, &LocalCompatibilityServer::publishOverlayState);
    }
}

void LocalCompatibilityServer::setVotingEngine(games::VotingEngine *votingEngine)
{
    if (votingEngine_) {
        disconnect(votingEngine_, &games::VotingEngine::stateChanged,
                   this, &LocalCompatibilityServer::publishOverlayState);
        QObject::disconnect(votingRewardConnection_);
    }
    votingEngine_ = votingEngine;
    if (votingEngine_) {
        connect(votingEngine_, &games::VotingEngine::stateChanged,
                this, &LocalCompatibilityServer::publishOverlayState);
        votingRewardConnection_ = connect(
                votingEngine_, &games::VotingEngine::pointReward,
                this, [this](const QVariantMap &reward) {
            applyHostedGamePointReward(reward, QStringLiteral("vote"));
        });
    }
}

void LocalCompatibilityServer::setMediaShareEngine(
    games::MediaShareEngine *mediaShareEngine)
{
    if (mediaShareEngine_) {
        disconnect(mediaShareEngine_, &games::MediaShareEngine::stateChanged,
                   this, &LocalCompatibilityServer::publishOverlayState);
        disconnect(mediaShareEngine_, &games::MediaShareEngine::stateChanged,
                   this, &LocalCompatibilityServer::publishMediaShareState);
    }
    mediaShareEngine_ = mediaShareEngine;
    if (mediaShareEngine_) {
        connect(mediaShareEngine_, &games::MediaShareEngine::stateChanged,
                this, &LocalCompatibilityServer::publishOverlayState);
        connect(mediaShareEngine_, &games::MediaShareEngine::stateChanged,
                this, &LocalCompatibilityServer::publishMediaShareState);
    }
}

void LocalCompatibilityServer::setThrowablesEngine(
    games::ThrowablesEngine *throwablesEngine)
{
    if (throwablesEngine_) {
        disconnect(throwablesEngine_, &games::ThrowablesEngine::stateChanged,
                   this, &LocalCompatibilityServer::publishThrowablesState);
        disconnect(throwablesEngine_, &games::ThrowablesEngine::eventDispatched,
                   this, &LocalCompatibilityServer::publishThrowablesEvent);
    }
    QObject::disconnect(throwablesSettingsConnection_);
    throwablesEngine_ = throwablesEngine;
    if (throwablesEngine_) {
        connect(throwablesEngine_, &games::ThrowablesEngine::stateChanged,
                this, &LocalCompatibilityServer::publishThrowablesState);
        connect(throwablesEngine_, &games::ThrowablesEngine::eventDispatched,
                this, &LocalCompatibilityServer::publishThrowablesEvent);
        throwablesSettingsConnection_ =
            connect(throwablesEngine_, &games::ThrowablesEngine::settingsChanged,
                this, [this](const QVariantMap &settings) {
            publishThrowablesSettings(settings);
            publishOverlayState();
        });
    }
}

void LocalCompatibilityServer::setInteractionWarStore(
    games::InteractionWarStore *store)
{
    interactionWarStore_ = store;
    interactionWarEngine_.setStore(store);
}

void LocalCompatibilityServer::setStoryStore(games::StoryStore *store)
{
    storyStore_ = store;
}

void LocalCompatibilityServer::setHostedCloudClient(
    HostedCloudClient *hostedCloudClient)
{
    hostedCloudClient_ = hostedCloudClient;
}

void LocalCompatibilityServer::applyHostedGamePointReward(
    const QVariantMap &reward,
    const QString &game)
{
    const QVariantMap identity = reward.value("identity").toMap();
    const QString platform = identity.value("platform").toString().trimmed().toLower();
    const QString platformUserId =
        identity.value("platformUserId").toString().trimmed();
    const QString username = identity.value("username").toString().trimmed();
    const QString displayName =
        identity.value("displayName").toString().trimmed();
    const QString idempotencyKey =
        reward.value("idempotencyKey").toString().trimmed();
    bool amountValid = false;
    const qlonglong amount = reward.value("amount").toLongLong(&amountValid);
    if ((platform != QStringLiteral("youtube") &&
         platform != QStringLiteral("tiktok") &&
         platform != QStringLiteral("simulasi")) ||
        platformUserId.isEmpty() || platformUserId.size() > 256 ||
        username.isEmpty() || username.size() > 128 ||
        displayName.size() > 128 ||
        !amountValid || amount <= 0 || amount > 1000000000 ||
        idempotencyKey.isEmpty() || idempotencyKey.size() > 200) {
        qWarning().noquote()
            << QStringLiteral("%1 point reward rejected: stable identity or transaction metadata missing.")
                   .arg(game);
        return;
    }
    if (!hostedCloudClient_) {
        qWarning().noquote()
            << QStringLiteral("%1 point reward not sent: JULE Cloud client unavailable.")
                   .arg(game);
        return;
    }

    QVariantMap transaction = identity;
    transaction.insert("amount", amount);
    transaction.insert("source", reward.value("source"));
    transaction.insert("description", reward.value("description"));
    transaction.insert("eventId", reward.value("eventId"));
    transaction.insert("idempotencyKey", idempotencyKey);
    const QPointer<LocalCompatibilityServer> guardedServer(this);
    hostedCloudClient_->applyPoints(
        transaction,
        [guardedServer, game, amount, idempotencyKey](
            bool requestSucceeded,
            QVariantMap result,
            QString errorMessage) {
            if (!guardedServer) return;
            const bool confirmed = requestSucceeded &&
                (result.value("success").toBool() ||
                 result.value("duplicate").toBool());
            if (!confirmed) {
                qWarning().noquote()
                    << QStringLiteral("%1 point reward %2 failed: %3")
                           .arg(game, idempotencyKey,
                                errorMessage.isEmpty()
                                    ? result.value("message").toString()
                                    : errorMessage);
            }
            guardedServer->publishChatEvent("points-reward", {
                {"game", game},
                {"amount", amount},
                {"eventId", idempotencyKey},
                {"confirmed", confirmed},
                {"duplicate", result.value("duplicate").toBool()},
                {"reason", result.value("reason")}
            });
        });
}

void LocalCompatibilityServer::processInteractionWarCommand(
    const QString &command,
    const QString &platform,
    const QString &platformUserId,
    const QString &username,
    const QString &displayName,
    const QString &eventId,
    std::function<void(const games::InteractionWarOperation &, bool)> completion)
{
    const QString actor = displayName.trimmed().isEmpty()
        ? username.trimmed()
        : displayName.trimmed();
    const auto prepared = interactionWarEngine_.prepareCommand(
        command, actor, platform, platformUserId, eventId);
    if (!prepared.success) {
        if (completion) completion(prepared, false);
        return;
    }

    const QVariantMap event = prepared.event;
    const int cost = event.value("cost").toInt();
    if (cost == 0) {
        const auto committed = interactionWarEngine_.commitPreparedCommand(event);
        if (completion) completion(committed, committed.success);
        return;
    }

    const QString normalizedPlatform = platform.trimmed().toLower();
    const QString stablePlatformUserId = platformUserId.trimmed();
    const QString stableEventId = event.value("eventId").toString();
    if (!hostedCloudClient_) {
        const games::InteractionWarOperation unavailable{
            false,
            "points_service_unavailable",
            "Layanan poin JULE Cloud tidak tersedia.",
            {}
        };
        if (completion) completion(unavailable, false);
        return;
    }
    if ((normalizedPlatform != "tiktok" &&
         normalizedPlatform != "youtube" &&
         normalizedPlatform != "simulasi") ||
        stablePlatformUserId.isEmpty() || stableEventId.isEmpty()) {
        const games::InteractionWarOperation invalidIdentity{
            false,
            "stable_points_identity_required",
            "Pembelian Interaction War memerlukan platformUserId dan eventId stabil.",
            {}
        };
        if (completion) completion(invalidIdentity, false);
        return;
    }

    const QByteArray idempotencyMaterial = QStringList{
        normalizedPlatform, stablePlatformUserId, stableEventId
    }.join(QLatin1Char('\n')).toUtf8();
    const QString idempotencyKey =
        QStringLiteral("native:interaction-war:%1").arg(QString::fromLatin1(
            QCryptographicHash::hash(
                idempotencyMaterial, QCryptographicHash::Sha256).toHex()));
    QVariantMap transaction{
        {"platform", normalizedPlatform},
        {"platformUserId", stablePlatformUserId},
        {"username", username.trimmed().isEmpty()
            ? actor.toLower().replace(QRegularExpression("\\s+"), "_")
            : username.trimmed()},
        {"displayName", actor},
        {"amount", -cost},
        {"source", "interaction_war"},
        {"description", QStringLiteral("Interaction War %1").arg(
            event.value("itemType").toString())},
        {"eventId", idempotencyKey},
        {"idempotencyKey", idempotencyKey},
        {"metadata", QVariantMap{
            {"eventId", stableEventId},
            {"itemType", event.value("itemType")},
            {"targetName", event.value("targetName")}
        }}
    };
    QPointer<LocalCompatibilityServer> guardedServer(this);
    hostedCloudClient_->applyPoints(
        transaction,
        [guardedServer, event, transaction, idempotencyKey,
         completion = std::move(completion)](
            bool requestSucceeded,
            QVariantMap result,
            QString errorMessage) mutable {
            if (!guardedServer) return;
            const bool charged = requestSucceeded &&
                (result.value("success").toBool() ||
                 result.value("duplicate").toBool());
            if (!charged) {
                const QString reason = result.value("reason").toString().isEmpty()
                    ? (errorMessage.isEmpty()
                        ? QStringLiteral("points_request_failed")
                        : errorMessage)
                    : result.value("reason").toString();
                if (completion) {
                    completion({
                        false,
                        reason,
                        errorMessage.isEmpty()
                            ? QStringLiteral("Poin Interaction War tidak berhasil dipotong.")
                            : errorMessage,
                        {}
                    }, false);
                }
                return;
            }

            const auto committed =
                guardedServer->interactionWarEngine_.commitPreparedCommand(event);
            if (committed.success) {
                if (completion) completion(committed, true);
                return;
            }
            if (committed.reason == QStringLiteral("duplicate_event")) {
                if (completion) completion(committed, true);
                return;
            }

            QVariantMap refund = transaction;
            refund.insert("amount", -transaction.value("amount").toInt());
            refund.insert("source", "interaction_war_refund");
            refund.insert(
                "description",
                QStringLiteral("Refund Interaction War %1").arg(
                    event.value("itemType").toString()));
            refund.insert("eventId", idempotencyKey + QStringLiteral(":refund"));
            refund.insert("idempotencyKey", idempotencyKey + QStringLiteral(":refund"));
            guardedServer->hostedCloudClient_->applyPoints(
                refund,
                [completion = std::move(completion), committed](
                    bool refundRequestSucceeded,
                    QVariantMap refundResult,
                    QString refundError) mutable {
                    const bool refundConfirmed = refundRequestSucceeded &&
                        (refundResult.value("success").toBool() ||
                         refundResult.value("duplicate").toBool());
                    games::InteractionWarOperation failure = committed;
                    if (!refundConfirmed) {
                        failure.message =
                            QStringLiteral("Event gagal disimpan dan refund poin belum terkonfirmasi: %1")
                                .arg(refundError);
                    } else {
                        failure.message =
                            QStringLiteral("Event gagal disimpan; poin sudah dikembalikan.");
                    }
                    if (completion) completion(failure, false);
                });
        });
}

void LocalCompatibilityServer::applyLabirinPointReward(const QVariantMap &reward)
{
    const QVariantMap identity = reward.value("identity").toMap();
    const QString idempotencyKey =
        reward.value("idempotencyKey").toString().trimmed();
    bool pointsOk = false;
    const qlonglong points = reward.value("points").toLongLong(&pointsOk);
    if (!pointsOk || points <= 0 || points > 1000000000 ||
        identity.value("platform").toString().isEmpty() ||
        identity.value("platformUserId").toString().isEmpty() ||
        identity.value("username").toString().isEmpty() ||
        idempotencyKey.isEmpty()) {
        qWarning().noquote() << "Labirin points reward rejected: invalid reward payload.";
        return;
    }
    if (!hostedCloudClient_) {
        qWarning().noquote()
            << "Labirin points reward not sent: JULE Cloud client unavailable.";
        return;
    }

    QVariantMap transaction = identity;
    transaction.insert("amount", points);
    transaction.insert("source", "labirin");
    transaction.insert("description", reward.value("reason").toString());
    transaction.insert("eventId", idempotencyKey);
    transaction.insert("idempotencyKey", idempotencyKey);
    hostedCloudClient_->applyPoints(
        transaction,
        [idempotencyKey](bool requestSucceeded,
                         QVariantMap result,
                         QString errorMessage) {
            if (requestSucceeded &&
                (result.value("success").toBool() ||
                 result.value("duplicate").toBool())) {
                return;
            }
            const QString reason = result.value("reason").toString();
            qWarning().noquote()
                << QStringLiteral("Labirin points reward %1 failed: %2")
                       .arg(idempotencyKey,
                            errorMessage.isEmpty() ? reason : errorMessage);
        });
}

void LocalCompatibilityServer::applyLabirinPointRewardsBatch(
    const QVariantList &rewards)
{
    if (!hostedCloudClient_ || rewards.isEmpty() || rewards.size() > 50) {
        qWarning().noquote()
            << "Labirin points batch not sent: cloud client unavailable or invalid batch size.";
        return;
    }

    QVariantList transactions;
    transactions.reserve(rewards.size());
    for (const QVariant &entry : rewards) {
        const QVariantMap reward = entry.toMap();
        const QVariantMap identity = reward.value("identity").toMap();
        const QString idempotencyKey =
            reward.value("idempotencyKey").toString().trimmed();
        bool pointsOk = false;
        const qlonglong points = reward.value("points").toLongLong(&pointsOk);
        if (!pointsOk || points <= 0 || points > 1000000000 ||
            identity.value("platform").toString().isEmpty() ||
            identity.value("platformUserId").toString().isEmpty() ||
            identity.value("username").toString().isEmpty() ||
            idempotencyKey.isEmpty() || idempotencyKey.size() > 200) {
            qWarning().noquote()
                << "Labirin points batch rejected: invalid reward payload.";
            return;
        }
        QVariantMap transaction = identity;
        transaction.insert("amount", points);
        transaction.insert("source", "labirin");
        transaction.insert("description", reward.value("reason").toString());
        transaction.insert("eventId", idempotencyKey);
        transaction.insert("idempotencyKey", idempotencyKey);
        transactions.push_back(transaction);
    }

    hostedCloudClient_->applyPointsBatch(
        transactions,
        [](bool requestSucceeded,
           QVariantMap result,
           QString errorMessage) {
            if (requestSucceeded) {
                for (const QVariant &entry : result.value("results").toList()) {
                    const QVariantMap transaction = entry.toMap();
                    if (!transaction.value("success").toBool() &&
                        !transaction.value("duplicate").toBool()) {
                        qWarning().noquote()
                            << QStringLiteral("Labirin batch points transaction failed: %1")
                                   .arg(transaction.value("reason").toString());
                    }
                }
                return;
            }
            qWarning().noquote()
                << "Labirin points batch request failed:"
                << errorMessage;
        });
}

void LocalCompatibilityServer::applySiapaPointReward(const QVariantMap &reward)
{
    const QVariantMap identity = reward.value("identity").toMap();
    const QString eventId = reward.value("eventId").toString().trimmed();
    bool pointsOk = false;
    const qlonglong points = reward.value("points").toLongLong(&pointsOk);
    if (!pointsOk || points <= 0 || points > 1000000000 ||
        identity.value("platform").toString().isEmpty() ||
        identity.value("platformUserId").toString().isEmpty() ||
        identity.value("username").toString().isEmpty() ||
        eventId.isEmpty() || eventId.size() > 200) {
        qWarning().noquote() << "Siapa points reward rejected: invalid reward payload.";
        return;
    }
    if (!hostedCloudClient_) {
        qWarning().noquote()
            << "Siapa points reward not sent: JULE Cloud client unavailable.";
        return;
    }

    QVariantMap transaction = identity;
    transaction.insert("amount", points);
    transaction.insert("source", "siapa");
    transaction.insert("description", reward.value("reason").toString());
    transaction.insert("eventId", eventId);
    transaction.insert(
        "idempotencyKey", reward.value("idempotencyKey", eventId));
    hostedCloudClient_->applyPoints(
        transaction,
        [eventId](bool requestSucceeded,
                  QVariantMap result,
                  QString errorMessage) {
            if (requestSucceeded &&
                (result.value("success").toBool() ||
                 result.value("duplicate").toBool())) {
                return;
            }
            const QString reason = result.value("reason").toString();
            qWarning().noquote()
                << QStringLiteral("Siapa points reward %1 failed: %2")
                       .arg(eventId,
                            errorMessage.isEmpty() ? reason : errorMessage);
        });
}

void LocalCompatibilityServer::applyTtsPointReward(
    const QVariantMap &identity,
    const games::TtsAnswerResult &answer,
    const QString &eventId,
    std::function<void(bool, QVariantMap, QString)> completion)
{
    const QString platform = identity.value("platform").toString().trimmed().toLower();
    const QString platformUserId =
        identity.value("platformUserId").toString().trimmed();
    const QString username = identity.value("username").toString().trimmed();
    const QString displayName =
        identity.value("displayName").toString().trimmed();
    const QString stableEventId = eventId.trimmed();
    if ((platform != QStringLiteral("tiktok") &&
         platform != QStringLiteral("youtube")) ||
        platformUserId.isEmpty() || platformUserId.size() > 256 ||
        username.isEmpty() || username.size() > 128 ||
        displayName.size() > 128 ||
        stableEventId.isEmpty() || stableEventId.size() > 200 ||
        answer.sessionId.isEmpty() || answer.sessionId.size() > 128 ||
        answer.wordId.isEmpty() ||
        answer.round < 1 || answer.points <= 0 ||
        answer.points > 1000000000) {
        qWarning().noquote()
            << "TTS points reward not sent: stable live identity or answer metadata is unavailable.";
        if (completion) {
            completion(
                false,
                {{"reason", "stable_live_identity_required"}},
                QStringLiteral("Identitas live stabil tidak tersedia."));
        }
        return;
    }
    if (!hostedCloudClient_) {
        qWarning().noquote()
            << "TTS points reward not sent: JULE Cloud client unavailable.";
        if (completion) {
            completion(
                false,
                {{"reason", "points_service_unavailable"}},
                QStringLiteral("Layanan JULE Cloud tidak tersedia."));
        }
        return;
    }

    const QByteArray idempotencyMaterial = QStringList{
        platform,
        platformUserId,
        answer.sessionId,
        QString::number(answer.round),
        answer.wordId
    }.join(QLatin1Char('\n')).toUtf8();
    const QString idempotencyKey =
        QStringLiteral("native:tts:%1").arg(QString::fromLatin1(
            QCryptographicHash::hash(
                idempotencyMaterial,
                QCryptographicHash::Sha256).toHex()));
    QVariantMap transaction = identity;
    transaction.insert("amount", answer.points);
    transaction.insert("source", "tts");
    transaction.insert(
        "description",
        QStringLiteral("JULE TTS round %1: %2")
            .arg(answer.round)
            .arg(answer.theme));
    transaction.insert("metadata", QVariantMap{
        {"sessionId", answer.sessionId},
        {"round", answer.round},
        {"wordId", answer.wordId},
        {"chatEventId", stableEventId}
    });
    transaction.insert("eventId", idempotencyKey);
    transaction.insert("idempotencyKey", idempotencyKey);
    hostedCloudClient_->applyPoints(
        transaction,
        [idempotencyKey, completion = std::move(completion)](
            bool requestSucceeded,
            QVariantMap result,
            QString errorMessage) mutable {
            const bool rewardSucceeded = requestSucceeded &&
                (result.value("success").toBool() ||
                 result.value("duplicate").toBool());
            if (rewardSucceeded) {
                if (completion) {
                    completion(true, std::move(result), {});
                }
                return;
            }
            QString reason = result.value("reason").toString();
            if (reason.isEmpty()) {
                reason = QStringLiteral("points_request_failed");
            }
            qWarning().noquote()
                << QStringLiteral("TTS points reward %1 failed: %2")
                       .arg(idempotencyKey,
                            errorMessage.isEmpty() ? reason : errorMessage);
            if (completion) {
                completion(false, std::move(result), std::move(errorMessage));
            }
        });
}

void LocalCompatibilityServer::acceptConnections()
{
    while (server_.hasPendingConnections()) {
        QTcpSocket *socket = server_.nextPendingConnection();
        if (!socket) {
            continue;
        }
        if (!socket->peerAddress().isLoopback()) {
            respond(socket, 403, "application/json; charset=utf-8",
                    R"({"success":false,"reason":"loopback_only"})");
            continue;
        }

        requestBuffers_.insert(socket, {});
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
            receiveRequest(socket);
        });
        connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
            requestBuffers_.remove(socket);
            eventStreams_.remove(socket);
            chatEventStreams_.remove(socket);
            mediaShareEventStreams_.remove(socket);
            throwablesEventStreams_.remove(socket);
            socket->deleteLater();
        });
    }
}

void LocalCompatibilityServer::receiveRequest(QTcpSocket *socket)
{
    if (!requestBuffers_.contains(socket) ||
        eventStreams_.contains(socket) ||
        chatEventStreams_.contains(socket) ||
        mediaShareEventStreams_.contains(socket) ||
        throwablesEventStreams_.contains(socket)) {
        return;
    }

    QByteArray buffer = requestBuffers_.value(socket);
    buffer.append(socket->readAll());
    if (buffer.size() > kMaximumRequestBytes) {
        requestBuffers_.remove(socket);
        reject(socket, 413, "request_too_large");
        return;
    }

    HttpRequest request;
    int requiredBytes = 0;
    if (!parseRequest(buffer, request, requiredBytes)) {
        if (requiredBytes < 0) {
            requestBuffers_.remove(socket);
            const int statusCode = requiredBytes == -2 ? 431
                : requiredBytes == -3 ? 413 : 400;
            reject(socket, statusCode, "invalid_http_request");
            return;
        }
        requestBuffers_[socket] = std::move(buffer);
        return;
    }

    requestBuffers_.remove(socket);
    if (!validateHost(request)) {
        reject(socket, 403, "invalid_host");
        return;
    }
    dispatch(socket, request);
}

bool LocalCompatibilityServer::parseRequest(
    const QByteArray &buffer,
    HttpRequest &request,
    int &requiredBytes)
{
    requiredBytes = 0;
    const qsizetype headerEnd = buffer.indexOf("\r\n\r\n");
    if (headerEnd < 0) {
        if (buffer.size() > kMaximumHeaderBytes) {
            requiredBytes = -2;
        }
        return false;
    }
    if (headerEnd > kMaximumHeaderBytes) {
        requiredBytes = -2;
        return false;
    }

    const QList<QByteArray> lines = buffer.first(headerEnd).split('\n');
    if (lines.isEmpty()) {
        requiredBytes = -1;
        return false;
    }

    const QList<QByteArray> requestLine = lines.front().trimmed().split(' ');
    if (requestLine.size() != 3 ||
        (requestLine[2] != "HTTP/1.0" && requestLine[2] != "HTTP/1.1")) {
        requiredBytes = -1;
        return false;
    }
    request.method = requestLine[0].toUpper();
    request.target = requestLine[1];
    request.version = requestLine[2];

    for (qsizetype index = 1; index < lines.size(); ++index) {
        const QByteArray line = lines[index].trimmed();
        if (line.isEmpty()) {
            continue;
        }
        const qsizetype colon = line.indexOf(':');
        if (colon <= 0) {
            requiredBytes = -1;
            return false;
        }
        const QByteArray name = line.first(colon).trimmed().toLower();
        const QByteArray value = line.sliced(colon + 1).trimmed();
        if (name.isEmpty() || request.headers.contains(name)) {
            requiredBytes = -1;
            return false;
        }
        request.headers.insert(name, value);
    }

    if (request.headers.contains("transfer-encoding")) {
        requiredBytes = -1;
        return false;
    }

    qint64 contentLength = 0;
    if (request.headers.contains("content-length")) {
        bool validLength = false;
        contentLength = request.headers.value("content-length").toLongLong(&validLength);
        if (!validLength || contentLength < 0 ||
            contentLength > kMaximumBodyBytes) {
            requiredBytes = contentLength > kMaximumBodyBytes ? -3 : -1;
            return false;
        }
    }
    if (contentLength > 0 && request.method != "POST" && request.method != "PUT" &&
        request.method != "DELETE") {
        requiredBytes = -1;
        return false;
    }

    const qint64 totalBytes = headerEnd + 4 + contentLength;
    if (buffer.size() < totalBytes) {
        requiredBytes = static_cast<int>(totalBytes);
        return false;
    }
    if (buffer.size() != totalBytes) {
        requiredBytes = -1;
        return false;
    }

    request.body = buffer.mid(headerEnd + 4, contentLength);
    return true;
}

bool LocalCompatibilityServer::validateHost(const HttpRequest &request) const
{
    const QByteArray host = request.headers.value("host").toLower();
    if (host.isEmpty()) {
        return request.version == "HTTP/1.0";
    }
    const QByteArray expectedAddress =
        QByteArray("127.0.0.1:") + QByteArray::number(server_.serverPort());
    const QByteArray expectedLocalhost =
        QByteArray("localhost:") + QByteArray::number(server_.serverPort());
    return host == expectedAddress || host == expectedLocalhost;
}

bool LocalCompatibilityServer::validateOrigin(const HttpRequest &request) const
{
    const QByteArray originValue = request.headers.value("origin");
    if (originValue.isEmpty()) {
        return true;
    }

    const QUrl origin = QUrl::fromEncoded(originValue, QUrl::StrictMode);
    const QString host = origin.host().toLower();
    const bool localHost = host == "localhost" || host == "127.0.0.1";
    return origin.isValid() &&
        origin.scheme() == "http" &&
        localHost &&
        origin.port(-1) == server_.serverPort();
}

void LocalCompatibilityServer::dispatch(
    QTcpSocket *socket,
    const HttpRequest &request)
{
    if (request.method != "GET" && request.method != "HEAD" &&
        request.method != "POST" && request.method != "PUT" &&
        request.method != "DELETE") {
        respond(socket, 405, "application/json; charset=utf-8",
                R"({"success":false,"reason":"method_not_allowed"})");
        return;
    }

    const QUrl url = QUrl::fromEncoded(request.target, QUrl::StrictMode);
    if (!url.isValid() || !url.isRelative() || !url.scheme().isEmpty() ||
        !url.host().isEmpty()) {
        reject(socket, 400, "invalid_request_target");
        return;
    }
    const qsizetype queryStart = request.target.indexOf('?');
    const QByteArray encodedPath = queryStart < 0
        ? request.target
        : request.target.first(queryStart);
    const QString decodedRawPath = QUrl::fromPercentEncoding(encodedPath);
    for (const QString &segment : decodedRawPath.split(QLatin1Char('/'))) {
        if (segment == "." || segment == "..") {
            reject(socket, 400, "invalid_request_path");
            return;
        }
    }

    const QString path = url.path(QUrl::FullyDecoded);
    if (path.contains(QLatin1Char('\\')) || path.contains(QChar::Null)) {
        reject(socket, 400, "invalid_request_path");
        return;
    }
    for (const QString &segment : path.split(QLatin1Char('/'))) {
        if (segment == "." || segment == "..") {
            reject(socket, 400, "invalid_request_path");
            return;
        }
    }

    if (request.method == "POST" || request.method == "PUT" ||
        request.method == "DELETE") {
        if (!validateOrigin(request)) {
            reject(socket, 403, "cross_origin_request");
            return;
        }
    }

    if (request.method == "DELETE") {
        if (path == "/api/throwables/positions") {
            if (!throwablesEngine_) {
                reject(socket, 503, "throwables_unavailable");
                return;
            }
            const QJsonDocument document = QJsonDocument::fromJson(request.body);
            if (!document.isObject()) {
                reject(socket, 400, "invalid_json_body");
                return;
            }
            const auto result =
                throwablesEngine_->removePlayerPosition(document.object().toVariantMap());
            QVariantMap response = {{"success", result.success}};
            if (result.success) {
                response.insert("removed", result.value.value("removed"));
            } else {
                response.insert("reason", result.reason);
            }
            respondJson(socket, result.statusCode, response);
            return;
        }
        const QString throwablePrefix = QStringLiteral("/api/throwables/items/");
        if (path.startsWith(throwablePrefix)) {
            if (!throwablesEngine_) {
                reject(socket, 503, "throwables_unavailable");
                return;
            }
            const auto result =
                throwablesEngine_->deleteItem(path.mid(throwablePrefix.size()));
            QVariantMap response = {{"success", result.success}};
            if (result.success) {
                response.insert("id", result.value.value("id"));
            } else {
                response.insert("reason", result.reason);
            }
            respondJson(socket, result.statusCode, response);
            return;
        }
        const QString prefix = QStringLiteral("/api/mediashare/queue/");
        if (path.startsWith(prefix)) {
            serveMediaShareRemove(socket, path.mid(prefix.size()));
            return;
        }
        respondJson(socket, 404, {{"success", false}, {"reason", "not_found"}});
        return;
    }

    if (request.method == "POST") {
        if (path == "/api/speech/start") {
            if (!credentialStore_) {
                reject(socket, 503, "credential_store_unavailable");
                return;
            }
            const auto apiKey =
                credentialStore_->read(CredentialId::DeepgramApiKey);
            if (!apiKey) {
                reject(socket, 409, "deepgram_api_key_required");
                return;
            }
            const QJsonDocument document = QJsonDocument::fromJson(request.body);
            const QString language = document.isObject()
                ? document.object().value("language").toString("id")
                : QString("id");
            const bool started =
                speechTranscriptionManager_.start(*apiKey, language);
            respondJson(socket, started ? 200 : 409, {
                {"success", started},
                {"state", speechTranscriptionManager_.state()}
            });
            return;
        }
        if (path == "/api/speech/stop") {
            speechTranscriptionManager_.stop();
            respondJson(socket, 200, {
                {"success", true},
                {"state", speechTranscriptionManager_.state()}
            });
            return;
        }
        if (path == "/api/singer/settings") {
            const QJsonDocument document = QJsonDocument::fromJson(request.body);
            if (!document.isObject() ||
                document.object().size() != 1 ||
                !document.object().value("settings").isObject()) {
                reject(socket, 400, "invalid_singer_settings");
                return;
            }
            if (!settingsStore_ || !settings_) {
                reject(socket, 503, "singer_settings_storage_unavailable");
                return;
            }

            const QVariantMap previousSettings = singerEngine_.settings();
            const QVariantMap requestedSettings =
                document.object().value("settings").toObject().toVariantMap();
            const games::SingerOperation configured =
                singerEngine_.configureSettings(requestedSettings);
            if (!configured.success) {
                respondJson(socket, 400, {
                    {"success", false},
                    {"reason", configured.reason},
                    {"message", configured.message},
                    {"settings", previousSettings}
                });
                return;
            }

            AppSettings updatedSettings = *settings_;
            updatedSettings.singerSettings = singerEngine_.settings();
            try {
                settingsStore_->save(updatedSettings);
            } catch (const std::exception &) {
                const games::SingerOperation rollback =
                    singerEngine_.configureSettings(previousSettings);
                respondJson(socket, 500, {
                    {"success", false},
                    {"reason", rollback.success
                         ? QStringLiteral("singer_settings_save_failed")
                         : QStringLiteral("singer_settings_rollback_failed")},
                    {"message", rollback.success
                         ? QStringLiteral("Pengaturan Singer gagal disimpan.")
                         : QStringLiteral("Pengaturan Singer gagal disimpan dan runtime tidak dapat dipulihkan.")}
                });
                return;
            }
            *settings_ = updatedSettings;
            if (settingsUpdated_) settingsUpdated_(updatedSettings);
            respondJson(socket, 200, {
                {"success", true},
                {"settings", singerEngine_.settings()},
                {"state", singerEngine_.publicState()}
            });
            return;
        }
        if (path == "/api/singer/action") {
            const QJsonDocument document = QJsonDocument::fromJson(request.body);
            if (!document.isObject()) {
                reject(socket, 400, "invalid_json");
                return;
            }
            const QJsonObject input = document.object();
            const QString action =
                input.value("action").toString().trimmed().toLower();
            games::SingerOperation result;
            if (action == "enqueue") {
                result = singerEngine_.enqueue(
                    input.value("type").toString(),
                    input.value("user").toString(),
                    input.value("text").toString(),
                    input.value("priority").toInt(2));
            } else if (action == "clear") {
                result = singerEngine_.clear();
            } else if (action == "skip") {
                result = singerEngine_.skipCurrent();
            } else if (action == "pause") {
                result = singerEngine_.pause();
            } else if (action == "resume") {
                result = singerEngine_.resume();
            } else {
                reject(socket, 400, "invalid_singer_action");
                return;
            }
            respondJson(socket, result.success ? 200 : 409, {
                {"success", result.success},
                {"reason", result.reason},
                {"message", result.message},
                {"state", singerEngine_.publicState()}
            });
            return;
        }
        if (path == "/api/interaction-war/action") {
            const QJsonDocument document = QJsonDocument::fromJson(request.body);
            if (!document.isObject()) {
                reject(socket, 400, "invalid_json");
                return;
            }
            const QJsonObject input = document.object();
            const QString username =
                input.value("username").toString().trimmed();
            const QString actor = input.value("actor").toString().trimmed();
            QPointer<QTcpSocket> guardedSocket(socket);
            QPointer<LocalCompatibilityServer> guardedServer(this);
            processInteractionWarCommand(
                input.value("command").toString(),
                input.value("platform").toString(),
                input.value("platformUserId").toString(),
                username.isEmpty() ? actor : username,
                actor.isEmpty() ? username : actor,
                input.value("eventId").toString(),
                [guardedSocket, guardedServer](
                    const games::InteractionWarOperation &result,
                    bool rewardConfirmed) {
                    if (!guardedSocket || !guardedServer) return;
                    const int status = result.success
                        ? 200
                        : result.reason == "points_service_unavailable"
                            ? 503
                            : 409;
                    guardedServer->respondJson(guardedSocket.data(), status, {
                        {"success", result.success},
                        {"reason", result.reason},
                        {"message", result.message},
                        {"rewardConfirmed", rewardConfirmed},
                        {"event", result.event}
                    });
                });
            return;
        }
        if (path == "/api/interaction-war/settings") {
            const QJsonDocument document = QJsonDocument::fromJson(request.body);
            if (!document.isObject() ||
                !document.object().value("settings").isObject()) {
                reject(socket, 400, "invalid_interaction_war_settings");
                return;
            }
            const auto result = interactionWarEngine_.configureSettings(
                document.object().value("settings").toObject().toVariantMap());
            respondJson(socket, result.success ? 200 : 400, {
                {"success", result.success},
                {"reason", result.reason},
                {"message", result.message},
                {"settings", interactionWarEngine_.publicState()}
            });
            return;
        }
        if (path == "/api/story/action") {
            const QJsonDocument document = QJsonDocument::fromJson(request.body);
            if (!document.isObject()) {
                reject(socket, 400, "invalid_json");
                return;
            }
            const QJsonObject input = document.object();
            const QString action =
                input.value("action").toString().trimmed().toLower();
            bool success = false;
            QString storyId;
            if (action == "generate") {
                if (!storyStore_) {
                    reject(socket, 503, "story_storage_unavailable");
                    return;
                }
                if (storyGenerator_.isRunning() ||
                    !pendingStoryGenerationSocket_.isNull()) {
                    reject(socket, 409, "story_generation_already_running");
                    return;
                }
                if (!credentialStore_) {
                    reject(socket, 503, "gemini_credential_unavailable");
                    return;
                }
                std::optional<QString> apiKey;
                try {
                    apiKey = credentialStore_->read(CredentialId::GeminiApiKey);
                } catch (const std::exception &error) {
                    qWarning() << "Could not read the Story Gemini credential:"
                               << error.what();
                    reject(socket, 503, "gemini_credential_unavailable");
                    return;
                }
                if (!apiKey || apiKey->trimmed().isEmpty()) {
                    reject(socket, 409, "gemini_api_key_required");
                    return;
                }
                pendingStoryGenerationSocket_ = socket;
                storyGenerator_.generate(
                    input.value("topic").toString(),
                    *apiKey,
                    settings_
                        ? settings_->geminiModel
                        : QStringLiteral("gemini-3.5-flash-lite"));
                return;
            } else if (action == "start") {
                success = storyEngine_.start(
                    input.value("title").toString(),
                    input.value("genre").toString(),
                    input.value("text").toString());
            } else if (action == "save") {
                if (!storyStore_) {
                    reject(socket, 503, "story_storage_unavailable");
                    return;
                }
                try {
                    storyId = storyStore_->save(
                        input.value("title").toString(),
                        input.value("genre").toString(),
                        input.value("text").toString());
                    success = true;
                } catch (const std::exception &error) {
                    qWarning() << "Could not save Story:" << error.what();
                    reject(socket, 400, "story_save_failed");
                    return;
                }
            } else if (action == "load") {
                if (!storyStore_) {
                    reject(socket, 503, "story_storage_unavailable");
                    return;
                }
                try {
                    const QVariantMap story =
                        storyStore_->load(input.value("storyId").toString());
                    if (!story.isEmpty()) {
                        success = storyEngine_.start(
                            story.value("title").toString(),
                            story.value("genre").toString(),
                            story.value("text").toString());
                        storyId = story.value("id").toString();
                    }
                } catch (const std::exception &error) {
                    qWarning() << "Could not load Story:" << error.what();
                    reject(socket, 503, "story_load_failed");
                    return;
                }
            } else if (action == "stop") {
                storyEngine_.stop();
                success = true;
            }
            QVariantMap response{
                {"success", success},
                {"state", storyEngine_.publicState()}
            };
            if (!storyId.isEmpty()) response.insert("storyId", storyId);
            respondJson(socket, success ? 200 : 400, response);
            return;
        }
        if (path == "/api/warzone/action") {
            const QJsonDocument document = QJsonDocument::fromJson(request.body);
            if (!document.isObject()) {
                reject(socket, 400, "invalid_json");
                return;
            }
            const QJsonObject input = document.object();
            const QString action =
                input.value("action").toString().trimmed().toLower();
            games::WarzoneOperation result;
            if (action == "start") {
                result = warzoneEngine_.start(input.value("initiator").toString());
            } else if (action == "join") {
                result = warzoneEngine_.join(
                    input.value("username").toString(),
                    input.value("platform").toString(),
                    input.value("platformUserId").toString(),
                    input.value("eventId").toString());
            } else if (action == "stop") {
                result = warzoneEngine_.stop(input.value("username").toString());
            } else if (action == "reset") {
                result = warzoneEngine_.reset();
            } else {
                reject(socket, 400, "invalid_warzone_action");
                return;
            }
            respondJson(socket, result.success ? 200 : 409, {
                {"success", result.success},
                {"reason", result.reason},
                {"message", result.message},
                {"state", warzoneEngine_.publicState()}
            });
            return;
        }
        if (path == "/api/tts/settings") {
            const QJsonDocument document = QJsonDocument::fromJson(request.body);
            if (!document.isObject() ||
                !document.object().value("settings").isObject()) {
                reject(socket, 400, "invalid_tts_settings");
                return;
            }
            if (!settingsStore_ || !settings_) {
                reject(socket, 503, "tts_settings_storage_unavailable");
                return;
            }

            const QVariantMap requestedSettings =
                document.object().value("settings").toObject().toVariantMap();
            const QVariantMap previousTtsSettings = ttsEngine_.settings();
            const games::TtsOperation configured =
                ttsEngine_.configureSettings(requestedSettings);
            if (!configured.success) {
                respondJson(socket,
                    configured.reason == "tts_settings_active" ? 409 : 400,
                    {
                        {"success", false},
                        {"reason", configured.reason},
                        {"message", configured.message},
                        {"settings", previousTtsSettings}
                    });
                return;
            }

            AppSettings updatedSettings = *settings_;
            updatedSettings.ttsSettings = ttsEngine_.settings();
            try {
                settingsStore_->save(updatedSettings);
            } catch (const std::exception &) {
                const games::TtsOperation rollback =
                    ttsEngine_.configureSettings(previousTtsSettings);
                respondJson(socket, 500, {
                    {"success", false},
                    {"reason", rollback.success
                         ? QStringLiteral("tts_settings_save_failed")
                         : QStringLiteral("tts_settings_rollback_failed")},
                    {"message", rollback.success
                         ? QStringLiteral("Pengaturan TTS gagal disimpan.")
                         : QStringLiteral("Pengaturan gagal disimpan dan konfigurasi runtime tidak dapat dipulihkan.")}
                });
                return;
            }
            *settings_ = updatedSettings;
            if (settingsUpdated_) settingsUpdated_(updatedSettings);
            respondJson(socket, 200, {
                {"success", true},
                {"settings", ttsEngine_.settings()}
            });
            return;
        }
        if (path == "/api/tts/action") {
            const QJsonDocument document = QJsonDocument::fromJson(request.body);
            if (!document.isObject()) {
                reject(socket, 400, "invalid_json");
                return;
            }
            const QJsonObject input = document.object();
            const QString action =
                input.value("action").toString().trimmed().toLower();
            games::TtsOperation result;
            if (action == "start") {
                if (!ttsEngine_.isActive()) {
                    std::optional<QString> geminiApiKey;
                    try {
                        if (credentialStore_) {
                            geminiApiKey = credentialStore_->read(
                                CredentialId::GeminiApiKey);
                        }
                    } catch (const std::exception &error) {
                        qWarning() << "Could not read the TTS Gemini credential:"
                                   << error.what();
                        respondJson(socket, 503, {
                            {"success", false},
                            {"reason", QStringLiteral(
                                "tts_gemini_credential_unavailable")},
                            {"message", QStringLiteral(
                                "Kredensial Gemini TTS tidak dapat dibaca dari Windows Credential Manager.")}
                        });
                        return;
                    }
                    ttsEngine_.setGeminiCredentials(
                        geminiApiKey.value_or(QString()),
                        settings_
                            ? settings_->geminiModel
                            : QStringLiteral("gemini-3.5-flash-lite"));
                }
                const QString theme = input.value("theme").toString().trimmed();
                result = theme.isEmpty()
                    ? ttsEngine_.startThemeSession()
                    : ttsEngine_.start(theme);
            } else if (action == "reset") {
                result = ttsEngine_.reset();
            } else if (action == "stop") {
                result = ttsEngine_.stop();
            } else if (action == "pause") {
                result = ttsEngine_.pause();
            } else if (action == "resume") {
                result = ttsEngine_.resume();
            } else if (action == "next") {
                result = ttsEngine_.nextRound();
            } else if (action == "regenerate") {
                result = ttsEngine_.regenerateRound();
            } else if (action == "select-theme") {
                result = ttsEngine_.selectTheme(input.value("theme").toString());
            } else {
                reject(socket, 400, "invalid_tts_action");
                return;
            }
            respondJson(socket, result.success ? 200 : 409, {
                {"success", result.success},
                {"reason", result.reason},
                {"message", result.message},
                {"state", ttsEngine_.publicState()}
            });
            return;
        }
        if (path == "/api/live/start" || path == "/api/bot/start") {
            const QJsonDocument document = QJsonDocument::fromJson(request.body);
            if (!document.isObject()) {
                reject(socket, 400, "invalid_json");
                return;
            }
            const QJsonObject input = document.object();
            const QString platform =
                input.value("platform").toString().trimmed().toLower();
            const QString target =
                input.value(platform == "tiktok" ? "username" : "live")
                    .toString().trimmed();
            const bool started = liveBridgeManager_.start(platform, target);
            if (started) {
                liveSessionId_.clear();
                liveEventCounts_.clear();
                liveLastEventType_.clear();
                liveLastEventAt_ = 0;
                liveViewerCountAvailable_ = false;
            }
            respondJson(socket, started ? 200 : 400, {
                {"success", started},
                {"platform", platform},
                {"message", started
                     ? "Live bridge started."
                     : "Live bridge could not start."}
            });
            return;
        }
        if (path == "/api/live/stop" || path == "/api/bot/stop") {
            liveBridgeManager_.stop();
            botChatResponder_.setEnabled(false);
            liveSessionId_.clear();
            liveEventCounts_.clear();
            liveLastEventType_.clear();
            liveLastEventAt_ = 0;
            liveViewerCountAvailable_ = false;
            respondJson(socket, 200, {
                {"success", true}, {"message", "Live bridge stopped."}
            });
            return;
        }
        if (path == "/api/tts/sapi/synthesize") {
            const QJsonDocument document = QJsonDocument::fromJson(request.body);
            if (!document.isObject()) {
                reject(socket, 400, "invalid_json");
                return;
            }
            const QJsonObject input = document.object();
            const QString text = input.value("text").toString().trimmed();
            if (text.isEmpty() || text.size() > 2000) {
                reject(socket, 400, "invalid_tts_text");
                return;
            }
            const QString voice =
                input.value("voice").toString().trimmed();
            bool rateOk = false;
            double rate = input.value("rate").toVariant().toDouble(&rateOk);
            if (!rateOk) {
                rate = 1.0;
            }
            bool volumeOk = false;
            double volume = input.value("volume").toVariant().toDouble(&volumeOk);
            if (!volumeOk) {
                volume = 1.0;
            }
            QPointer<QTcpSocket> guardedSocket(socket);
            QPointer<LocalCompatibilityServer> guardedServer(this);
            windowsSapiTts_.synthesize(
                text, voice, rate, volume,
                [guardedServer, guardedSocket](bool success,
                                               const QByteArray &wav,
                                               const QString &error) {
                    if (!guardedServer || !guardedSocket) {
                        return;
                    }
                    if (!success) {
                        guardedServer->respondJson(
                            guardedSocket.data(), 503,
                            {{"success", false}, {"message", error}});
                        return;
                    }
                    guardedServer->respondJson(
                        guardedSocket.data(), 200,
                        {
                            {"success", true},
                            {"contentType", "audio/wav"},
                            {"audioBase64", QString::fromLatin1(wav.toBase64())}
                        });
                });
            return;
        }
        if (path == "/api/throwables/settings" || path == "/api/throwables/items" ||
            path == "/api/throwables/test" ||
            path == "/api/throwables/items/reset" ||
            path == "/api/throwables/positions") {
            if (!throwablesEngine_) {
                reject(socket, 503, "throwables_unavailable");
                return;
            }
            games::ThrowablesResult result;
            if (path == "/api/throwables/settings") {
                const QJsonDocument document = QJsonDocument::fromJson(request.body);
                if (!document.isObject()) {
                    reject(socket, 400, "invalid_json_body");
                    return;
                }
                result = throwablesEngine_->saveSettings(document.object().toVariantMap());
            } else if (path == "/api/throwables/positions") {
                const QJsonDocument document = QJsonDocument::fromJson(request.body);
                if (!document.isObject()) {
                    reject(socket, 400, "invalid_json_body");
                    return;
                }
                result = throwablesEngine_->savePlayerPosition(
                    document.object().toVariantMap());
            } else if (path == "/api/throwables/items/reset") {
                result = throwablesEngine_->resetItems();
            } else if (path == "/api/throwables/test") {
                const QJsonDocument document = QJsonDocument::fromJson(request.body);
                if (!request.body.isEmpty() && !document.isObject()) {
                    reject(socket, 400, "invalid_json_body");
                    return;
                }
                result = throwablesEngine_->triggerTestThrow(
                    document.isObject() ? document.object().toVariantMap() : QVariantMap{});
            } else {
                const QJsonDocument document = QJsonDocument::fromJson(request.body);
                if (!document.isObject()) {
                    reject(socket, 400, "invalid_json_body");
                    return;
                }
                result = throwablesEngine_->createItem(document.object().toVariantMap());
            }
            QVariantMap response = {{"success", result.success}};
            if (result.success) {
                for (const QString &key : QStringList{
                         "item", "items", "settings", "event", "message", "position"}) {
                    if (result.value.contains(key)) response.insert(key, result.value.value(key));
                }
            } else {
                response.insert("reason", result.reason);
            }
            respondJson(socket, result.statusCode, response);
            return;
        }
        if (path == "/api/config") {
            serveConfig(socket, request.body, false);
            return;
        }
        if (path == "/api/bot/ai-response") {
            const QJsonDocument document = QJsonDocument::fromJson(request.body);
            if (!document.isObject() ||
                document.object().size() != 1 ||
                !document.object().value("enabled").isBool()) {
                reject(socket, 400, "invalid_ai_chat_setting");
                return;
            }
            if (!settingsStore_ || !settings_) {
                reject(socket, 503, "ai_chat_settings_storage_unavailable");
                return;
            }
            AppSettings updated = *settings_;
            updated.aiChatResponsesEnabled =
                document.object().value("enabled").toBool();
            try {
                settingsStore_->save(updated);
            } catch (const std::exception &) {
                reject(socket, 500, "ai_chat_settings_save_failed");
                return;
            }
            *settings_ = updated;
            botChatResponder_.setEnabled(updated.aiChatResponsesEnabled);
            if (settingsUpdated_) settingsUpdated_(updated);
            respondJson(socket, 200, {
                {"success", true},
                {"enabled", updated.aiChatResponsesEnabled}
            });
            return;
        }
        if (path == "/api/chat/simulate" || path == "/overlay/chat/simulate") {
            serveChatSimulation(socket, request.body);
            return;
        }
        if (path == "/api/bot/simulate-chat") {
            serveChatSimulation(socket, request.body, true);
            return;
        }
        if (path == "/api/chat/clear" || path == "/overlay/chat/clear") {
            chatMessages_.clear();
            const qint64 timestamp = QDateTime::currentMSecsSinceEpoch();
            publishChatEvent("clear", {{"timestamp", timestamp}});
            respondJson(socket, 200, {
                {"success", true},
                {"message", "Pesan overlay chat berhasil dibersihkan."}
            });
            return;
        }
        if (path == "/api/labirin/action") {
            serveLabirinAction(socket, request.body);
            return;
        }
        if (path == "/api/siapa/action") {
            serveSiapaAction(socket, request.body);
            return;
        }
        if (path == "/api/voting/action") {
            serveVotingAction(socket, request.body);
            return;
        }
        if (path == "/api/quiz/action") {
            serveQuizAction(socket, request.body);
            return;
        }
        if (path == "/api/mediashare/submit") {
            serveMediaShareSubmit(socket, request.body);
            return;
        }
        if (path.startsWith("/api/mediashare/control/")) {
            serveMediaShareControl(
                socket,
                path.mid(QStringLiteral("/api/mediashare/control/").size()));
            return;
        }
        respondJson(socket, 404, {{"success", false}, {"reason", "not_found"}});
        return;
    }

    if (request.method == "PUT") {
        const QString prefix = QStringLiteral("/api/throwables/items/");
        if (path.startsWith(prefix)) {
            if (!throwablesEngine_) {
                reject(socket, 503, "throwables_unavailable");
                return;
            }
            const QJsonDocument document = QJsonDocument::fromJson(request.body);
            if (!document.isObject()) {
                reject(socket, 400, "invalid_json_body");
                return;
            }
            const auto result = throwablesEngine_->updateItem(
                path.mid(prefix.size()), document.object().toVariantMap());
            QVariantMap response = {{"success", result.success}};
            if (result.success) {
                response.insert("item", result.value.value("item"));
            } else {
                response.insert("reason", result.reason);
            }
            respondJson(socket, result.statusCode, response);
            return;
        }
        respondJson(socket, 404, {{"success", false}, {"reason", "not_found"}});
        return;
    }

    const bool headOnly = request.method == "HEAD";
    if (path == "/api/speech/state") {
        respondJson(socket, 200, speechTranscriptionManager_.state(), headOnly);
        return;
    }
    if (path == "/api/singer/state") {
        respondJson(socket, 200, singerEngine_.publicState(), headOnly);
        return;
    }
    if (path == "/api/interaction-war/state") {
        respondJson(socket, 200, interactionWarEngine_.publicState(), headOnly);
        return;
    }
    if (path == "/api/interaction-war/history") {
        bool validLimit = false;
        const QString value = QUrlQuery(url).queryItemValue("limit");
        const int limit = value.isEmpty() ? 50 : value.toInt(&validLimit);
        if ((!value.isEmpty() && !validLimit) || limit < 1 || limit > 500) {
            reject(socket, 400, "invalid_interaction_war_history_limit");
            return;
        }
        try {
            respondJson(socket, 200, {
                {"success", true},
                {"history", interactionWarEngine_.history(limit)}
            }, headOnly);
        } catch (const std::exception &error) {
            qWarning() << "Could not read Interaction War history:" << error.what();
            reject(socket, 503, "interaction_war_history_unavailable");
        }
        return;
    }
    if (path == "/api/story/state") {
        respondJson(socket, 200, storyEngine_.publicState(), headOnly);
        return;
    }
    if (path == "/api/story/stories") {
        if (!storyStore_) {
            reject(socket, 503, "story_storage_unavailable");
            return;
        }
        bool validLimit = false;
        const QString value = QUrlQuery(url).queryItemValue("limit");
        const int limit = value.isEmpty() ? 50 : value.toInt(&validLimit);
        if ((!value.isEmpty() && !validLimit) || limit < 1 || limit > 200) {
            reject(socket, 400, "invalid_story_list_limit");
            return;
        }
        try {
            respondJson(socket, 200, {
                {"success", true},
                {"stories", storyStore_->list(limit)}
            }, headOnly);
        } catch (const std::exception &error) {
            qWarning() << "Could not list saved stories:" << error.what();
            reject(socket, 503, "story_storage_unavailable");
        }
        return;
    }
    if (path == "/api/warzone/state") {
        respondJson(socket, 200, warzoneEngine_.publicState(), headOnly);
        return;
    }
    if (path == "/api/tts/state") {
        respondJson(socket, 200, ttsEngine_.publicState(), headOnly);
        return;
    }
    if (path == "/api/live/state") {
        serveLiveState(socket, headOnly);
        return;
    }
    if (path == "/api/bot/state" || path == "/api/bot/status") {
        respondJson(socket, 200, {
            {"running", liveBridgeManager_.isRunning()},
            {"lifecycleState", liveBridgeManager_.status()},
            {"platform", liveBridgeManager_.platform()},
            {"aiResponsesEnabled",
             settings_ && settings_->aiChatResponsesEnabled}
        }, headOnly);
        return;
    }
    if (path == "/api/bot/ai-response") {
        respondJson(socket, 200, {
            {"success", true},
            {"enabled", settings_ && settings_->aiChatResponsesEnabled}
        }, headOnly);
        return;
    }
    if (path == "/api/tts/sapi/voices") {
        QPointer<QTcpSocket> guardedSocket(socket);
        QPointer<LocalCompatibilityServer> guardedServer(this);
        windowsSapiTts_.getVoices(
            [guardedServer, guardedSocket, headOnly](
                bool success, const QVariantList &voices, const QString &error) {
                if (!guardedServer || !guardedSocket) {
                    return;
                }
                if (!success) {
                    guardedServer->respondJson(
                        guardedSocket.data(), 503,
                        {{"success", false}, {"message", error}}, headOnly);
                    return;
                }
                guardedServer->respondJson(
                    guardedSocket.data(), 200,
                    {
                        {"success", true},
                        {"available", true},
                        {"voices", voices}
                    }, headOnly);
            });
        return;
    }
    if (path == "/api/throwables/state") {
        if (!throwablesEngine_) {
            reject(socket, 503, "throwables_unavailable");
            return;
        }
        respondJson(socket, 200, throwablesEngine_->publicState(), headOnly);
        return;
    }
    if (path == "/api/throwables/items") {
        if (!throwablesEngine_) {
            reject(socket, 503, "throwables_unavailable");
            return;
        }
        const QString enabled = QUrlQuery(url).queryItemValue("enabled");
        respondJson(socket, 200, {
            {"success", true},
            {"items", throwablesEngine_->listItems(enabled == "true" || enabled == "1")}
        }, headOnly);
        return;
    }
    if (path == "/api/throwables/players") {
        if (!throwablesEngine_) {
            reject(socket, 503, "throwables_unavailable");
            return;
        }
        respondJson(socket, 200, {
            {"success", true},
            {"players", throwablesEngine_->activePlayers()},
            {"customPositions", throwablesEngine_->customPositions()}
        }, headOnly);
        return;
    }
    if (path == "/api/throwables/history") {
        if (!throwablesEngine_) {
            reject(socket, 503, "throwables_unavailable");
            return;
        }
        const QUrlQuery query(url);
        const QString limitValue = query.queryItemValue("limit");
        bool validLimit = false;
        const int requestedLimit = limitValue.toInt(&validLimit);
        const int parsedLimit = limitValue.isEmpty() || !validLimit ? 50 : requestedLimit;
        const QString includeTestsValue = query.queryItemValue("includeTests");
        const bool includeTests = includeTestsValue != "false" && includeTestsValue != "0";
        const QVariantList history = throwablesEngine_->historyEntries(
            std::clamp(parsedLimit, 1, 200),
            query.queryItemValue("platform"),
            query.queryItemValue("itemId"),
            query.queryItemValue("search"),
            includeTests);
        respondJson(socket, 200, {
            {"success", true},
            {"history", history},
            {"stats", throwablesEngine_->historyStats()}
        }, headOnly);
        return;
    }
    if (path == "/api/throwables/stream") {
        if (!throwablesEngine_) {
            reject(socket, 503, "throwables_unavailable");
            return;
        }
        if (headOnly) {
            respondJson(socket, 405, {
                {"success", false}, {"reason", "method_not_allowed"}
            }, true);
        } else {
            openThrowablesEventStream(socket);
        }
        return;
    }
    if (path == "/api/config") {
        serveConfig(socket, {}, true, headOnly);
        return;
    }
    if (path == "/api/mediashare/stream") {
        if (!mediaShareEngine_) {
            reject(socket, 503, "mediashare_unavailable");
            return;
        }
        if (headOnly) {
            respondJson(socket, 405, {
                {"success", false}, {"reason", "method_not_allowed"}
            });
            return;
        }
        openMediaShareEventStream(socket);
        return;
    }
    if (path == "/api/mediashare/state") {
        if (!mediaShareEngine_) {
            reject(socket, 503, "mediashare_unavailable");
            return;
        }
        respondJson(socket, 200, mediaShareEngine_->publicState(), headOnly);
        return;
    }
    if (path == "/api/mediashare/history") {
        if (!mediaShareEngine_) {
            reject(socket, 503, "mediashare_unavailable");
            return;
        }
        const QUrlQuery query(url);
        const QString limitValue = query.queryItemValue("limit");
        const QString offsetValue = query.queryItemValue("offset");
        bool validLimit = limitValue.isEmpty();
        bool validOffset = offsetValue.isEmpty();
        const int limit = limitValue.isEmpty() ? 50 : limitValue.toInt(&validLimit);
        const int offset = offsetValue.isEmpty() ? 0 : offsetValue.toInt(&validOffset);
        if (!validLimit || !validOffset || limit < 1 || limit > 100 ||
            offset < 0 || offset > 10000) {
            reject(socket, 400, "invalid_mediashare_history_pagination");
            return;
        }
        const QVariantList history =
            mediaShareEngine_->publicState().value("history").toList();
        const int historySize = static_cast<int>(history.size());
        const int start = std::min(offset, historySize);
        const int count = std::min(limit, historySize - start);
        QVariantList page;
        page.reserve(count);
        for (int index = start; index < start + count; ++index) {
            page.push_back(history.at(index));
        }
        respondJson(socket, 200, {
            {"success", true},
            {"count", history.size()},
            {"limit", limit},
            {"offset", offset},
            {"history", page}
        }, headOnly);
        return;
    }
    if (path == "/api/chat/recent" || path == "/overlay/chat/recent") {
        const QString limitValue = QUrlQuery(url).queryItemValue("limit");
        bool validLimit = false;
        const int parsedLimit = limitValue.toInt(&validLimit);
        const QVariantList messages = recentChatMessages(validLimit ? parsedLimit : 40);
        respondJson(socket, 200, {
            {"success", true},
            {"count", messages.size()},
            {"messages", messages}
        }, headOnly);
        return;
    }
    if (path == "/api/chat/stream" ||
        path == "/overlay/chat/stream" ||
        path == "/overlay/chat/events") {
        if (headOnly) {
            respondJson(socket, 405, {
                {"success", false},
                {"reason", "method_not_allowed"}
            }, true);
        } else {
            openChatEventStream(socket);
        }
        return;
    }
    if (path == "/api/health") {
        respondJson(socket, 503, {
            {"status", "degraded"},
            {"version", JULE_APP_VERSION},
            {"persistentDataService", QVariantMap{{"state", "unavailable"}}},
            {"botRunning", liveBridgeManager_.isRunning()},
            {"nativeRuntime", true}
        }, headOnly);
        return;
    }
    if (path == "/api/labirin/state" ||
        path == "/state/overlay.json" ||
        path == "/overlay/state/overlay.json" ||
        path == "/api/overlay") {
        try {
            respondJson(socket, 200, currentOverlayState(), headOnly);
        } catch (const std::exception &) {
            reject(socket, 503, "labirin_history_unavailable");
        }
        return;
    }
    if (path == "/api/labirin/leaderboard") {
        if (!historyStore_) {
            reject(socket, 503, "labirin_history_unavailable");
            return;
        }
        const QString limitValue = QUrlQuery(url).queryItemValue("limit");
        bool validLimit = false;
        const int parsedLimit = limitValue.toInt(&validLimit);
        const int limit = validLimit && parsedLimit != 0
            ? std::clamp(parsedLimit, 1, 100)
            : 10;
        QVariantList leaderboard;
        try {
            leaderboard = historyStore_->leaderboard(limit);
        } catch (const std::exception &) {
            reject(socket, 503, "labirin_history_unavailable");
            return;
        }
        respondJson(socket, 200, {
            {"success", true},
            {"leaderboard", leaderboard}
        }, headOnly);
        return;
    }
    if (path == "/api/siapa/leaderboard") {
        if (!siapaEngine_ || !siapaEngine_->hasHistoryStore()) {
            reject(socket, 503, "siapa_history_unavailable");
            return;
        }
        const QString limitValue = QUrlQuery(url).queryItemValue("limit");
        bool validLimit = false;
        const int parsedLimit = limitValue.toInt(&validLimit);
        const int limit = validLimit && parsedLimit != 0
            ? std::clamp(parsedLimit, 1, 100)
            : 10;
        const QString sortBy = QUrlQuery(url).queryItemValue("sort");
        try {
            respondJson(socket, 200, {
                {"success", true},
                {"leaderboard", siapaEngine_->leaderboard(limit, sortBy)}
            }, headOnly);
        } catch (const std::exception &) {
            reject(socket, 503, "siapa_history_unavailable");
        }
        return;
    }
    const QString siapaPlayerStatsPrefix = QStringLiteral("/api/siapa/stats/");
    if (path.startsWith(siapaPlayerStatsPrefix)) {
        const QString username = path.mid(siapaPlayerStatsPrefix.size());
        if (username.isEmpty() || username.contains(QLatin1Char('/'))) {
            reject(socket, 400, "username_required");
            return;
        }
        if (!siapaEngine_ || !siapaEngine_->hasHistoryStore()) {
            reject(socket, 503, "siapa_history_unavailable");
            return;
        }
        try {
            respondJson(socket, 200, {
                {"success", true},
                {"stats", siapaEngine_->playerStats(username)}
            }, headOnly);
        } catch (const std::exception &) {
            reject(socket, 503, "siapa_history_unavailable");
        }
        return;
    }
    const QString playerStatsPrefix = QStringLiteral("/api/labirin/stats/");
    if (path.startsWith(playerStatsPrefix)) {
        const QString username = path.mid(playerStatsPrefix.size());
        if (username.isEmpty() || username.contains(QLatin1Char('/'))) {
            reject(socket, 400, "username_required");
            return;
        }
        if (!historyStore_) {
            reject(socket, 503, "labirin_history_unavailable");
            return;
        }
        try {
            const auto stats = historyStore_->playerStats(username);
            respondJson(socket, 200, {
                {"success", true},
                {"stats", stats ? QVariant(*stats) : QVariant()}
            }, headOnly);
        } catch (const std::exception &) {
            reject(socket, 503, "labirin_history_unavailable");
        }
        return;
    }
    if (path == "/api/realtime/monitor" && !headOnly) {
        openEventStream(socket, url);
        return;
    }
    if (path == "/overlay" || path.startsWith("/overlay/")) {
        serveStaticFile(socket, request, path);
        return;
    }

    respondJson(socket, 404, {
        {"success", false},
        {"reason", "not_found"}
    }, headOnly);
}

void LocalCompatibilityServer::serveStaticFile(
    QTcpSocket *socket,
    const HttpRequest &request,
    const QString &path)
{
    QString relativePath = path.mid(QStringLiteral("/overlay").size());
    while (relativePath.startsWith(QLatin1Char('/'))) {
        relativePath.remove(0, 1);
    }
    if (relativePath.isEmpty()) {
        relativePath = "index.html";
    }

    const QString candidate = QDir(overlayRoot_).filePath(relativePath);
    const QString canonicalFile =
        QDir::fromNativeSeparators(QFileInfo(candidate).canonicalFilePath());
    QString rootPrefix = QDir::fromNativeSeparators(overlayRoot_);
    if (!rootPrefix.endsWith(QLatin1Char('/'))) {
        rootPrefix += QLatin1Char('/');
    }
    if (canonicalFile.isEmpty() ||
        !canonicalFile.startsWith(rootPrefix, Qt::CaseInsensitive) ||
        !QFileInfo(canonicalFile).isFile()) {
        respondJson(socket, 404, {
            {"success", false},
            {"reason", "asset_not_found"}
        }, request.method == "HEAD");
        return;
    }

    QFile file(canonicalFile);
    if (!file.open(QIODevice::ReadOnly)) {
        respondJson(socket, 500, {
            {"success", false},
            {"reason", "asset_read_failed"}
        }, request.method == "HEAD");
        return;
    }
    const QByteArray contents = file.readAll();
    respond(socket, 200, contentTypeForPath(canonicalFile), contents, request.method == "HEAD");
}

void LocalCompatibilityServer::applySiapaPointRewardsBatch(
    const QVariantList &rewards)
{
    if (!hostedCloudClient_ || rewards.isEmpty() || rewards.size() > 50) {
        qWarning().noquote()
            << "Siapa points batch not sent: cloud client unavailable or invalid batch size.";
        return;
    }

    QVariantList transactions;
    transactions.reserve(rewards.size());
    for (const QVariant &entry : rewards) {
        const QVariantMap reward = entry.toMap();
        const QVariantMap identity = reward.value("identity").toMap();
        const QString eventId = reward.value("eventId").toString().trimmed();
        bool pointsOk = false;
        const qlonglong points = reward.value("points").toLongLong(&pointsOk);
        if (!pointsOk || points <= 0 || points > 1000000000 ||
            identity.value("platform").toString().isEmpty() ||
            identity.value("platformUserId").toString().isEmpty() ||
            identity.value("username").toString().isEmpty() ||
            eventId.isEmpty() || eventId.size() > 200) {
            qWarning().noquote()
                << "Siapa points batch rejected: invalid reward payload.";
            return;
        }

        QVariantMap transaction = identity;
        transaction.insert("amount", points);
        transaction.insert("source", "siapa");
        transaction.insert("description", reward.value("reason").toString());
        transaction.insert("eventId", eventId);
        transaction.insert(
            "idempotencyKey",
            reward.value("idempotencyKey", eventId));
        transactions.push_back(transaction);
    }

    hostedCloudClient_->applyPointsBatch(
        transactions,
        [](bool requestSucceeded,
           QVariantMap result,
           QString errorMessage) {
            if (requestSucceeded) {
                const QVariantList results =
                    result.value("results").toList();
                for (const QVariant &entry : results) {
                    const QVariantMap transaction = entry.toMap();
                    if (!transaction.value("success").toBool() &&
                        !transaction.value("duplicate").toBool()) {
                        qWarning().noquote()
                            << QStringLiteral("Siapa batch points transaction failed: %1")
                                   .arg(transaction.value("reason").toString());
                    }
                }
                return;
            }
            qWarning().noquote()
                << "Siapa points batch request failed:"
                << errorMessage;
        });
}

void LocalCompatibilityServer::serveLabirinAction(
    QTcpSocket *socket,
    const QByteArray &body)
{
    const QJsonDocument document = QJsonDocument::fromJson(body);
    if (!document.isObject()) {
        respondJson(socket, 400, {
            {"success", false},
            {"reason", "invalid_json"}
        });
        return;
    }

    const QJsonObject input = document.object();
    const QString action = input.value("action").toString().trimmed();
    const QString username = input.value("username").toString().trimmed();
    QVariantMap result;

    if (action == "start") {
        if ((siapaEngine_ && siapaEngine_->isActive()) ||
            (quizEngine_ && quizEngine_->hasVisibleState()) ||
            (votingEngine_ &&
             (votingEngine_->isActive() || votingEngine_->isShowingFinalResult()))) {
            reject(socket, 409, "another_game_active");
            return;
        }
        int size = 21;
        const QJsonValue sizeValue = input.value("size");
        if (!sizeValue.isUndefined()) {
            bool validSize = false;
            if (sizeValue.isDouble()) {
                const double number = sizeValue.toDouble();
                validSize = number == static_cast<int>(number);
                size = validSize ? static_cast<int>(number) : 0;
            } else if (sizeValue.isString()) {
                size = sizeValue.toString().toInt(&validSize);
            }
            if (!validSize) {
                respondJson(socket, 400, {
                    {"success", false},
                    {"reason", "invalid_size"}
                });
                return;
            }
        }

        const auto operation = gameEngine_.start(
            username.isEmpty() ? QStringLiteral("Dashboard") : username,
            size);
        result = {
            {"success", operation.success},
            {"reason", operation.reason},
            {"message", operation.message}
        };
    } else if (action == "stop") {
        const auto operation = gameEngine_.stop(
            username.isEmpty() ? QStringLiteral("Dashboard") : username);
        result = {
            {"success", operation.success},
            {"reason", operation.reason},
            {"message", operation.message}
        };
    } else if (action == "reset") {
        const auto operation = gameEngine_.reset();
        result = {
            {"success", operation.success},
            {"reason", operation.reason},
            {"message", operation.message}
        };
    } else if (action == "join") {
        if (username.isEmpty()) {
            respondJson(socket, 400, {
                {"success", false},
                {"reason", "username_required"}
            });
            return;
        }
        result = playerResultToVariant(
            gameEngine_.join(
                username,
                {},
                input.value("platform").toString(),
                input.value("platformUserId").toString()),
            gameEngine_.players().count());
    } else if (action == "move") {
        const QString direction = input.value("direction").toString().trimmed();
        if (username.isEmpty() || direction.isEmpty()) {
            respondJson(socket, 400, {
                {"success", false},
                {"reason", "username_and_direction_required"}
            });
            return;
        }
        result = playerResultToVariant(
            gameEngine_.movePlayer(username, direction),
            gameEngine_.players().count());
    } else {
        respondJson(socket, 400, {
            {"success", false},
            {"reason", action.isEmpty() ? "action_required" : "unknown_action"}
        });
        return;
    }

    respondJson(socket, 200, result);
}

void LocalCompatibilityServer::serveVotingAction(
    QTcpSocket *socket,
    const QByteArray &body)
{
    if (!votingEngine_) {
        reject(socket, 503, "voting_unavailable");
        return;
    }

    const QJsonDocument document = QJsonDocument::fromJson(body);
    if (!document.isObject()) {
        reject(socket, 400, "invalid_json");
        return;
    }
    const QJsonObject input = document.object();
    for (const QString &key : input.keys()) {
        if (key != "action" && key != "options") {
            reject(socket, 400, "unsupported_voting_field");
            return;
        }
    }
    if (!input.value("action").isString()) {
        reject(socket, 400, "invalid_voting_action");
        return;
    }

    const QString action = input.value("action").toString();
    if (action == "start") {
        if (gameEngine_.isActive() ||
            (siapaEngine_ && siapaEngine_->isActive())) {
            reject(socket, 409, "another_game_active");
            return;
        }
        if (quizEngine_ && quizEngine_->hasVisibleState()) {
            reject(socket, 409, "another_game_active");
            return;
        }
        if (votingEngine_->isActive()) {
            reject(socket, 409, "voting_already_active");
            return;
        }
        if (!input.value("options").isString()) {
            reject(socket, 400, "invalid_voting_options");
            return;
        }
        const games::VotingResult result =
            votingEngine_->start(input.value("options").toString());
        if (!result.success) {
            reject(socket, 400, "invalid_voting_options");
            return;
        }
        respondJson(socket, 200, {
            {"success", true},
            {"options", result.options}
        });
        return;
    }
    if (action == "stop") {
        if (!input.value("options").isUndefined()) {
            reject(socket, 400, "unsupported_voting_field");
            return;
        }
        const games::VotingResult result = votingEngine_->stop();
        if (!result.success) {
            reject(socket, 409, "voting_not_active");
            return;
        }
        respondJson(socket, 200, {
            {"success", true},
            {"message", result.message},
            {"totalVotes", result.totalVotes},
            {"winners", result.winners}
        });
        return;
    }
    reject(socket, 400, "invalid_voting_action");
}

void LocalCompatibilityServer::serveMediaShareSubmit(
    QTcpSocket *socket,
    const QByteArray &body)
{
    if (!mediaShareEngine_) {
        reject(socket, 503, "mediashare_unavailable");
        return;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        reject(socket, 400, "invalid_mediashare_request");
        return;
    }
    const QJsonObject input = document.object();
    for (const QString &key : input.keys()) {
        if (key != "url" && key != "username" &&
            key != "message" && key != "durationSeconds") {
            reject(socket, 400, "unsupported_mediashare_field");
            return;
        }
    }
    if (!input.value("durationSeconds").isDouble()) {
        reject(socket, 400, "invalid_mediashare_duration");
        return;
    }
    const double duration = input.value("durationSeconds").toDouble();
    if (!std::isfinite(duration) || std::floor(duration) != duration) {
        reject(socket, 400, "invalid_mediashare_duration");
        return;
    }
    const games::MediaShareResult result = mediaShareEngine_->submit(
        input.value("url").toString(),
        input.value("username").toString(),
        input.value("message").toString(),
        static_cast<int>(duration));
    if (!result.success) {
        const int status = result.reason == QStringLiteral("queue_full") ? 409
            : result.reason == QStringLiteral("storage_error") ? 503
            : 400;
        respondJson(socket, status, {
            {"success", false},
            {"reason", result.reason},
            {"message", result.message}
        });
        return;
    }
    respondJson(socket, 201, {
        {"success", true},
        {"message", result.message},
        {"item", result.item},
        {"state", mediaShareEngine_->publicState()}
    });
}

void LocalCompatibilityServer::serveMediaShareControl(
    QTcpSocket *socket,
    const QString &action)
{
    if (!mediaShareEngine_) {
        reject(socket, 503, "mediashare_unavailable");
        return;
    }
    const QVariantMap result = mediaShareEngine_->control(action);
    if (!result.value("success").toBool()) {
        const QString reason = result.value("reason").toString();
        const int status = reason == QStringLiteral("unknown_action") ? 400
            : reason == QStringLiteral("storage_error") ? 503
            : 409;
        respondJson(socket, status, result);
        return;
    }
    respondJson(socket, 200, result);
}

void LocalCompatibilityServer::serveMediaShareRemove(
    QTcpSocket *socket,
    const QString &id)
{
    if (!mediaShareEngine_) {
        reject(socket, 503, "mediashare_unavailable");
        return;
    }
    static const QRegularExpression uuidExpression(
        QStringLiteral("^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$"));
    if (!uuidExpression.match(id).hasMatch()) {
        reject(socket, 400, "invalid_mediashare_item_id");
        return;
    }
    if (!mediaShareEngine_->removeQueuedItem(id)) {
        if (!mediaShareEngine_->publicState().value("storageError").toString().isEmpty()) {
            reject(socket, 503, "mediashare_storage_error");
            return;
        }
        reject(socket, 404, "mediashare_item_not_found");
        return;
    }
    respondJson(socket, 200, {
        {"success", true},
        {"state", mediaShareEngine_->publicState()}
    });
}

void LocalCompatibilityServer::serveSiapaAction(
    QTcpSocket *socket,
    const QByteArray &body)
{
    if (!siapaEngine_) {
        reject(socket, 503, "siapa_unavailable");
        return;
    }

    const QJsonDocument document = QJsonDocument::fromJson(body);
    if (!document.isObject()) {
        reject(socket, 400, "invalid_json");
        return;
    }
    const QJsonObject input = document.object();
    if (!input.value("action").isString()) {
        reject(socket, 400, "invalid_siapa_action");
        return;
    }

    const QString action = input.value("action").toString();
    if (action == "start") {
        QStringList allowedKeys = {
            "action", "initiator", "username", "lobbySeconds", "seconds"
        };
        for (const QString &key : input.keys()) {
            if (!allowedKeys.contains(key)) {
                reject(socket, 400, "unsupported_siapa_field");
                return;
            }
        }
        if (siapaEngine_->isActive()) {
            reject(socket, 409, "siapa_already_active");
            return;
        }
        if (gameEngine_.isActive() ||
            (votingEngine_ &&
             (votingEngine_->isActive() || votingEngine_->isShowingFinalResult())) ||
            (quizEngine_ && quizEngine_->hasVisibleState())) {
            reject(socket, 409, "another_game_active");
            return;
        }
        if (!input.value("lobbySeconds").isUndefined() &&
            !input.value("seconds").isUndefined()) {
            reject(socket, 400, "duplicate_siapa_lobby_seconds");
            return;
        }
        int lobbySeconds = 20;
        const QJsonValue seconds = input.value("lobbySeconds").isUndefined()
            ? input.value("seconds")
            : input.value("lobbySeconds");
        if (!seconds.isUndefined()) {
            if (!seconds.isDouble() || seconds.toInt(-1) < 10 ||
                seconds.toInt(-1) > 300) {
                reject(socket, 400, "invalid_siapa_lobby_seconds");
                return;
            }
            lobbySeconds = seconds.toInt();
        }
        if ((!input.value("initiator").isUndefined() &&
             !input.value("initiator").isString()) ||
            (!input.value("username").isUndefined() &&
             !input.value("username").isString())) {
            reject(socket, 400, "invalid_siapa_initiator");
            return;
        }
        const QString initiator = input.value("initiator").isUndefined()
            ? input.value("username").toString(QStringLiteral("Local operator"))
            : input.value("initiator").toString();
        const games::SiapaResult result = siapaEngine_->startLobby(
            initiator, lobbySeconds);
        respondJson(socket, 200, {
            {"success", result.success},
            {"message", result.message}
        });
        return;
    }
    if (action == "join") {
        QStringList allowedKeys = {
            "action", "username", "platform", "platformUserId"
        };
        for (const QString &key : input.keys()) {
            if (!allowedKeys.contains(key)) {
                reject(socket, 400, "unsupported_siapa_field");
                return;
            }
        }
        if (!input.value("username").isString() ||
            input.value("username").toString().trimmed().isEmpty()) {
            reject(socket, 400, "username_required");
            return;
        }
        if ((!input.value("platform").isUndefined() &&
             !input.value("platform").isString()) ||
            (!input.value("platformUserId").isUndefined() &&
             (!input.value("platformUserId").isString() ||
              input.value("platformUserId").toString().trimmed().isEmpty() ||
              input.value("platformUserId").toString().size() > 128))) {
            reject(socket, 400, "invalid_player_identity");
            return;
        }
        const QString platform = input.value("platform")
            .toString(QStringLiteral("youtube")).trimmed().toLower();
        if (platform != "youtube" && platform != "tiktok" &&
            platform != "simulasi") {
            reject(socket, 400, "unsupported_points_platform");
            return;
        }
        const games::SiapaResult result =
            siapaEngine_->join(
                input.value("username").toString(),
                platform,
                input.value("platformUserId").toString());
        respondJson(socket, 200, {
            {"success", result.success},
            {"message", result.message}
        });
        return;
    }
    if (action == "input") {
        const QJsonValue choice = input.value("choice");
        if (input.size() != 3 || !input.value("username").isString() ||
            input.value("username").toString().trimmed().isEmpty() ||
            (!choice.isString() && !choice.isDouble())) {
            reject(socket, 400, "username_and_choice_required");
            return;
        }
        const QString choiceText = choice.isString()
            ? choice.toString()
            : QString::number(choice.toInt(-1));
        const bool accepted = siapaEngine_->handlePlayerInput(
            input.value("username").toString(), choiceText);
        respondJson(socket, 200, {
            {"success", accepted}
        });
        return;
    }
    if (action == "stop" || action == "reset") {
        const QStringList allowedKeys = {"action", "username"};
        for (const QString &key : input.keys()) {
            if (!allowedKeys.contains(key)) {
                reject(socket, 400, "unsupported_siapa_field");
                return;
            }
        }
        if (!input.value("username").isUndefined() &&
            !input.value("username").isString()) {
            reject(socket, 400, "unsupported_siapa_field");
            return;
        }
        const games::SiapaResult result = action == "stop"
            ? siapaEngine_->stop(input.value("username").toString())
            : siapaEngine_->reset();
        if (!result.success) {
            reject(socket, 409, "siapa_not_active");
            return;
        }
        respondJson(socket, 200, {
            {"success", true},
            {"message", result.message}
        });
        return;
    }
    reject(socket, 400, "invalid_siapa_action");
}

void LocalCompatibilityServer::serveQuizAction(
    QTcpSocket *socket,
    const QByteArray &body)
{
    if (!quizEngine_) {
        reject(socket, 503, "quiz_unavailable");
        return;
    }

    const QJsonDocument document = QJsonDocument::fromJson(body);
    if (!document.isObject()) {
        reject(socket, 400, "invalid_json");
        return;
    }
    const QJsonObject input = document.object();
    for (const QString &key : input.keys()) {
        if (key != "action" && key != "questions") {
            reject(socket, 400, "unsupported_quiz_field");
            return;
        }
    }
    if (!input.value("action").isString()) {
        reject(socket, 400, "invalid_quiz_action");
        return;
    }

    const QString action = input.value("action").toString();
    if (action == "start") {
        if (quizEngine_->isActive()) {
            reject(socket, 409, "quiz_already_active");
            return;
        }
        if (gameEngine_.isActive() ||
            (votingEngine_ &&
             (votingEngine_->isActive() || votingEngine_->isShowingFinalResult())) ||
            (siapaEngine_ && siapaEngine_->isActive())) {
            reject(socket, 409, "another_game_active");
            return;
        }
        if (!input.value("questions").isArray()) {
            reject(socket, 400, "invalid_quiz_questions");
            return;
        }
        const games::QuizOperationResult result =
            quizEngine_->start(input.value("questions").toArray().toVariantList());
        if (!result.success) {
            reject(socket, 400, "invalid_quiz_questions");
            return;
        }
        respondJson(socket, 200, {
            {"success", true},
            {"message", "Game tebak kata dimulai."}
        });
        return;
    }
    if (action == "stop") {
        if (!input.value("questions").isUndefined()) {
            reject(socket, 400, "unsupported_quiz_field");
            return;
        }
        const games::QuizOperationResult result = quizEngine_->stop();
        if (!result.success) {
            reject(socket, 409, "quiz_not_active");
            return;
        }
        respondJson(socket, 200, {
            {"success", true},
            {"message", result.message}
        });
        return;
    }
    reject(socket, 400, "invalid_quiz_action");
}

void LocalCompatibilityServer::serveLiveState(
    QTcpSocket *socket,
    bool headOnly)
{
    QVariant viewerCount;
    if (liveViewerCountAvailable_) {
        viewerCount = liveViewerCount_;
    }
    respondJson(socket, 200, {
        {"success", true},
        {"running", liveBridgeManager_.isRunning()},
        {"platform", liveBridgeManager_.platform()},
        {"status", liveBridgeManager_.status()},
        {"error", liveBridgeManager_.lastError()},
        {"sessionId", liveSessionId_},
        {"viewerCount", viewerCount},
        {"lastEventType", liveLastEventType_},
        {"lastEventAt", liveLastEventAt_},
        {"eventCounts", liveEventCounts_}
    }, headOnly);
}

void LocalCompatibilityServer::serveChatSimulation(
    QTcpSocket *socket,
    const QByteArray &body,
    bool botRoute,
    bool liveEvent)
{
    const QJsonDocument document = QJsonDocument::fromJson(body);
    if (!document.isObject()) {
        reject(socket, 400, "invalid_json");
        return;
    }

    const QJsonObject input = document.object();
    if (botRoute) {
        const QStringList botRouteKeys = {"authorName", "message"};
        for (const QString &key : input.keys()) {
            if (!botRouteKeys.contains(key)) {
                reject(socket, 400, "unsupported_chat_field");
                return;
            }
        }
    }
    const QJsonValue typeValue = input.value("type");
    QString type = typeValue.isUndefined()
        ? QStringLiteral("chat")
        : typeValue.toString();
    if (!typeValue.isUndefined() && !typeValue.isString()) {
        reject(socket, 400, "invalid_chat_type");
        return;
    }
    if (botRoute) {
        if (!typeValue.isUndefined() && type != "chat") {
            reject(socket, 400, "invalid_chat_type");
            return;
        }
        type = "chat";
    }
    QStringList supportedTypes = {
        "chat", "bot", "gift", "superchat", "member", "follow"
    };
    if (liveEvent) {
        supportedTypes << "share" << "like";
    }
    if (!supportedTypes.contains(type)) {
        reject(socket, 501, "unsupported_chat_event_type");
        return;
    }
    QStringList allowedKeys = {
        "platform", "type", "authorName", "message",
        "platformUserId", "eventId",
        "isOwner", "isMod", "isMember", "amount", "purchaseAmount",
        "coinValue", "giftType", "giftName", "giftIcon", "giftPictureUrl",
        "color", "memberTier", "repeatCount", "level", "milestoneMonths",
        "isGiftRedemption"
    };
    if (liveEvent) {
        allowedKeys << "count";
    }
    for (const QString &key : input.keys()) {
        if (!allowedKeys.contains(key)) {
            reject(socket, 400, "unsupported_chat_field");
            return;
        }
    }

    QString platform = "youtube";
    if (!input.value("platform").isUndefined()) {
        if (!input.value("platform").isString()) {
            reject(socket, 400, "invalid_platform");
            return;
        }
        platform = input.value("platform").toString().trimmed().toLower();
    }
    const QStringList supportedPlatforms = {
        "youtube", "tiktok", "twitch", "kick", "jule", "simulasi"
    };
    if (!supportedPlatforms.contains(platform)) {
        reject(socket, 400, "unsupported_platform");
        return;
    }
    if (botRoute) {
        platform = "simulasi";
    }

    QString authorName = "Streamer";
    if (!input.value("authorName").isUndefined()) {
        if (!input.value("authorName").isString()) {
            reject(socket, 400, "invalid_author_name");
            return;
        }
        authorName = input.value("authorName").toString().trimmed();
    }
    QString message = "Halo semuanya! Selamat datang di live stream!";
    const bool messageProvided = !input.value("message").isUndefined();
    if (!input.value("message").isUndefined()) {
        if (!input.value("message").isString()) {
            reject(socket, 400, "invalid_message");
            return;
        }
        message = input.value("message").toString().trimmed();
    }
    if (authorName.isEmpty() || authorName.size() > 128 ||
        message.size() > 1000 ||
        (message.isEmpty() && (type == "chat" || type == "bot"))) {
        reject(socket, 400, "invalid_chat_payload");
        return;
    }
    QString platformUserId;
    if (!input.value("platformUserId").isUndefined()) {
        if (!input.value("platformUserId").isString()) {
            reject(socket, 400, "invalid_platform_user_id");
            return;
        }
        platformUserId = input.value("platformUserId").toString().trimmed();
        if (platformUserId.isEmpty() || platformUserId.size() > 128) {
            reject(socket, 400, "invalid_platform_user_id");
            return;
        }
    }
    QString chatEventId;
    if (!input.value("eventId").isUndefined()) {
        if (!input.value("eventId").isString()) {
            reject(socket, 400, "invalid_event_id");
            return;
        }
        chatEventId = input.value("eventId").toString().trimmed();
        static const QRegularExpression eventIdPattern(
            QStringLiteral("^[A-Za-z0-9._:-]{1,128}$"));
        if (!eventIdPattern.match(chatEventId).hasMatch()) {
            reject(socket, 400, "invalid_event_id");
            return;
        }
    }
    const auto containsControl = [](const QString &value) {
        return std::any_of(value.cbegin(), value.cend(), [](QChar character) {
            return character.isNull() || character.category() == QChar::Other_Control;
        });
    };
    if (containsControl(authorName) || containsControl(message) ||
        containsControl(platformUserId) || containsControl(chatEventId)) {
        reject(socket, 400, "invalid_chat_payload");
        return;
    }

    const auto readFlag = [&input](const char *key, bool &value) {
        const QJsonValue flag = input.value(QString::fromLatin1(key));
        if (flag.isUndefined()) {
            return true;
        }
        if (!flag.isBool()) {
            return false;
        }
        value = flag.toBool();
        return true;
    };
    bool isOwner = false;
    bool isMod = false;
    bool isMember = false;
    if (!readFlag("isOwner", isOwner) ||
        !readFlag("isMod", isMod) ||
        !readFlag("isMember", isMember)) {
        reject(socket, 400, "invalid_chat_badge");
        return;
    }
    if (botRoute) {
        isOwner = false;
        isMod = false;
    }

    QVariant amount;
    bool amountIsString = false;
    const QJsonValue amountInput = input.value("amount");
    if (!amountInput.isUndefined() && !amountInput.isNull()) {
        if (amountInput.isString()) {
            const QString purchaseText = amountInput.toString().trimmed();
            if (purchaseText.size() > 128 || containsControl(purchaseText)) {
                reject(socket, 400, "invalid_chat_amount");
                return;
            }
            amount = purchaseText;
            amountIsString = true;
        } else if (amountInput.isDouble()) {
            const double numericAmount = amountInput.toDouble();
            if (!std::isfinite(numericAmount) || numericAmount < 0 ||
                numericAmount > 1000000000) {
                reject(socket, 400, "invalid_chat_amount");
                return;
            }
            amount = numericAmount;
        } else {
            reject(socket, 400, "invalid_chat_amount");
            return;
        }
    }

    QString purchaseAmount;
    if (!input.value("purchaseAmount").isUndefined() &&
        !input.value("purchaseAmount").isNull()) {
        if (!input.value("purchaseAmount").isString()) {
            reject(socket, 400, "invalid_purchase_amount");
            return;
        }
        purchaseAmount = input.value("purchaseAmount").toString().trimmed();
        if (purchaseAmount.size() > 128 || containsControl(purchaseAmount)) {
            reject(socket, 400, "invalid_purchase_amount");
            return;
        }
    }

    double coinValue = 0;
    const QJsonValue coinInput = input.value("coinValue");
    if (!coinInput.isUndefined() && !coinInput.isNull()) {
        bool validCoin = false;
        if (coinInput.isDouble()) {
            coinValue = coinInput.toDouble();
            validCoin = true;
        } else if (coinInput.isString()) {
            coinValue = coinInput.toString().toDouble(&validCoin);
        }
        if (!validCoin || !std::isfinite(coinValue) ||
            coinValue < 0 || coinValue > 1000000000) {
            reject(socket, 400, "invalid_coin_value");
            return;
        }
    } else if (amountInput.isDouble()) {
        coinValue = amountInput.toDouble();
    }

    QString giftType;
    QString giftName;
    QString giftIcon;
    QString giftPictureUrl;
    QString colorInput;
    QString memberTier;
    const auto readOptionalText = [&input](
        const char *key,
        QString &target,
        int maximumLength) {
        const QJsonValue value = input.value(QString::fromLatin1(key));
        if (value.isUndefined() || value.isNull()) {
            return true;
        }
        if (!value.isString()) {
            return false;
        }
        target = value.toString().trimmed();
        if (target.size() > maximumLength) {
            return false;
        }
        for (const QChar character : target) {
            if (character.isNull() || character.category() == QChar::Other_Control) {
                return false;
            }
        }
        return true;
    };
    if (!readOptionalText("giftType", giftType, 32) ||
        !readOptionalText("giftName", giftName, 128) ||
        !readOptionalText("giftIcon", giftIcon, 128) ||
        !readOptionalText("giftPictureUrl", giftPictureUrl, 2048) ||
        !readOptionalText("color", colorInput, 32) ||
        !readOptionalText("memberTier", memberTier, 128)) {
        reject(socket, 400, "invalid_chat_event_field");
        return;
    }
    if (!giftType.isEmpty() && giftType != "gift" && giftType != "superchat") {
        reject(socket, 400, "invalid_gift_type");
        return;
    }
    if (!colorInput.isEmpty() &&
        !QRegularExpression(QStringLiteral("^#[0-9A-Fa-f]{6}$"))
             .match(colorInput).hasMatch()) {
        reject(socket, 400, "invalid_chat_color");
        return;
    }
    if (!giftPictureUrl.isEmpty()) {
        const QUrl imageUrl(giftPictureUrl, QUrl::StrictMode);
        if (!imageUrl.isValid() || imageUrl.scheme() != "https" ||
            imageUrl.host().isEmpty() || !imageUrl.userInfo().isEmpty()) {
            reject(socket, 400, "invalid_gift_picture_url");
            return;
        }
    }

    const auto readInteger = [&input](
        const char *key,
        int &target,
        int minimum,
        int maximum) {
        const QJsonValue value = input.value(QString::fromLatin1(key));
        if (value.isUndefined() || value.isNull()) {
            return true;
        }
        bool validInteger = false;
        int parsedValue = 0;
        if (value.isDouble()) {
            const double number = value.toDouble();
            validInteger = std::isfinite(number) &&
                number >= minimum && number <= maximum && std::floor(number) == number;
            if (validInteger) {
                parsedValue = static_cast<int>(number);
            }
        } else if (value.isString()) {
            parsedValue = value.toString().toInt(&validInteger);
            validInteger = validInteger && parsedValue >= minimum && parsedValue <= maximum;
        }
        if (!validInteger) {
            return false;
        }
        target = parsedValue;
        return true;
    };
    int repeatCount = 1;
    int level = 0;
    int milestoneMonths = 0;
    int likeCount = 1;
    const bool hasMilestoneMonths = !input.value("milestoneMonths").isUndefined() &&
        !input.value("milestoneMonths").isNull();
    if (!readInteger("repeatCount", repeatCount, 1, 100000) ||
        !readInteger("level", level, 0, 1000000) ||
        !readInteger("milestoneMonths", milestoneMonths, 0, 1200) ||
        !readInteger("count", likeCount, 1, 10000000)) {
        reject(socket, 400, "invalid_chat_event_number");
        return;
    }
    bool isGiftRedemption = false;
    if (!readFlag("isGiftRedemption", isGiftRedemption)) {
        reject(socket, 400, "invalid_chat_event_flag");
        return;
    }

    if (type == "bot") {
        platform = "jule";
        authorName = "JULE";
        isOwner = false;
        isMod = true;
        isMember = false;
    }

    const bool amountTriggersSuperchat = type == "chat" && amount.isValid() &&
        (amountIsString ? !amount.toString().isEmpty() : amount.toDouble() > 0);
    const bool giftLike = type == "gift" || type == "superchat" || amountTriggersSuperchat;
    const bool resolvedSuperchat = type == "superchat" ||
        (type == "gift" && giftType == "superchat") || amountTriggersSuperchat;
    QString eventType = type;
    QString eventMessage = message;
    QVariant eventAmount = amount;
    QVariant eventGiftType;
    QVariant eventPurchaseAmount;
    QVariant eventCoinValue;
    const QVariant normalizedColor = colorInput.isEmpty()
        ? QVariant()
        : QVariant(colorInput);
    QVariant eventGiftName;
    QVariant eventGiftIcon;
    QVariant eventGiftPictureUrl;
    QVariant eventMemberTier;
    QVariant eventMilestoneMonths;
    if (giftLike) {
        eventType = resolvedSuperchat ? "superchat" : "gift";
        const QString resolvedGiftType = resolvedSuperchat ? "superchat" : "gift";
        const double resolvedCoins = coinValue > 0
            ? coinValue
            : (!amountIsString && amount.isValid() && amount.toDouble() > 0
                   ? amount.toDouble()
                   : 50.0);
        QString resolvedPurchaseAmount = purchaseAmount;
        if (resolvedPurchaseAmount.isEmpty() && amountIsString) {
            resolvedPurchaseAmount = amount.toString();
        }
        if (resolvedPurchaseAmount.isEmpty()) {
            resolvedPurchaseAmount = QStringLiteral("%1 koin")
                .arg(QString::number(resolvedCoins, 'g', 12));
        }
        const QString resolvedGiftName = giftName.isEmpty()
            ? (resolvedSuperchat ? QStringLiteral("Super Chat") : QStringLiteral("Mawar"))
            : giftName;
        eventAmount = resolvedCoins;
        eventGiftType = resolvedGiftType;
        eventPurchaseAmount = resolvedPurchaseAmount;
        eventCoinValue = resolvedCoins;
        eventGiftName = resolvedGiftName;
        eventGiftIcon = !giftIcon.isEmpty()
            ? QVariant(giftIcon)
            : (resolvedSuperchat ? QVariant(QStringLiteral("💬")) : QVariant());
        eventGiftPictureUrl = giftPictureUrl.isEmpty()
            ? QVariant()
            : QVariant(giftPictureUrl);
        if (!messageProvided || message.isEmpty()) {
            eventMessage = resolvedSuperchat
                ? QStringLiteral("mengirim Super Chat (%1)").arg(resolvedPurchaseAmount)
                : QStringLiteral("mengirim %1!").arg(resolvedGiftName);
        }
    } else if (type == "member") {
        eventMemberTier = memberTier.isEmpty()
            ? QVariant(QStringLiteral("Channel Member"))
            : QVariant(memberTier);
        if (hasMilestoneMonths) {
            eventMilestoneMonths = milestoneMonths;
        }
        isMember = true;
        if (message.isEmpty()) {
            eventMessage = QStringLiteral("bergabung sebagai %1 baru")
                .arg(eventMemberTier.toString());
        }
    } else if (type == "follow") {
        eventMessage = QStringLiteral("baru saja mem-follow live!");
    } else if (type == "share") {
        eventMessage = QStringLiteral("baru saja membagikan live!");
    } else if (type == "like") {
        eventMessage = QStringLiteral("mengirim %1 like!").arg(likeCount);
    }

    const bool hasLevel = !input.value("level").isUndefined() &&
        !input.value("level").isNull();
    const QVariant levelValue = hasLevel ? QVariant(level) : QVariant();
    const QString username = type == "bot"
        ? QStringLiteral("jule_studio_bot")
        : QString(authorName).toLower().replace(QRegularExpression("\\s+"), "_")
            .remove(QRegularExpression("^@+"));
    const QString effectivePlatformUserId = platformUserId.isEmpty()
        ? username
        : platformUserId;
    const QStringList palette = {
        "#ef4444", "#f97316", "#f59e0b", "#10b981",
        "#06b6d4", "#3b82f6", "#6366f1", "#8b5cf6",
        "#ec4899", "#14b8a6", "#e11d48", "#0284c7"
    };
    quint32 colorHash = 0;
    for (const QChar character : authorName) {
        colorHash = character.unicode() + ((colorHash << 5) - colorHash);
    }
    const QString authorColor = type == "bot"
        ? QStringLiteral("#ec4899")
        : palette.at(static_cast<qsizetype>(colorHash % palette.size()));

    QVariantList badges;
    if (type == "bot") {
        badges.push_back(QVariantMap{
            {"type", "bot"}, {"label", "AI Co-Host"}, {"icon", "🤖"}, {"color", authorColor}
        });
    } else {
        if (isOwner) {
            badges.push_back(QVariantMap{
                {"type", "owner"}, {"label", "Owner"}, {"icon", "👑"}, {"color", "#f59e0b"}
            });
        }
        if (isMod) {
            badges.push_back(QVariantMap{
                {"type", "mod"}, {"label", "Mod"}, {"icon", "🛡️"}, {"color", "#3b82f6"}
            });
        }
        if (isMember) {
            badges.push_back(QVariantMap{
                {"type", "member"}, {"label", "Member"}, {"icon", "⭐"}, {"color", "#10b981"}
            });
        }
    }

    QVariant channelId;
    if (platform == "youtube" && (giftLike || type == "member")) {
        channelId = "UC-" + username;
    }
    const qint64 timestamp = QDateTime::currentMSecsSinceEpoch();
    const QVariantMap item = {
        {"id", "msg-" + QUuid::createUuid().toString(QUuid::WithoutBraces)},
        {"platform", platform},
        {"type", eventType},
        {"author", QVariantMap{
            {"name", authorName},
            {"username", username},
            {"platformUserId", effectivePlatformUserId},
            {"channelId", channelId},
            {"uniqueId", username},
            {"avatar", QVariant()},
            {"color", authorColor},
            {"isOwner", isOwner},
            {"isAdmin", isMod},
            {"isModerator", isMod},
            {"isMember", isMember},
            {"level", levelValue},
            {"badges", badges}
        }},
        {"message", eventMessage},
        {"amount", eventAmount},
        {"giftType", eventGiftType},
        {"purchaseAmount", eventPurchaseAmount},
        {"coinValue", eventCoinValue},
        {"currency", QVariant()},
        {"numericAmount", QVariant()},
        {"color", normalizedColor},
        {"giftName", eventGiftName},
        {"giftIcon", eventGiftIcon},
        {"giftPictureUrl", eventGiftPictureUrl},
        {"likeCount", type == "like" ? QVariant(likeCount) : QVariant()},
        {"totalLikes", QVariant()},
        {"shareType", QVariant()},
        {"memberTier", eventMemberTier},
        {"milestoneMonths", eventMilestoneMonths},
        {"isGiftRedemption", isGiftRedemption},
        {"repeatCount", repeatCount},
        {"timestamp", timestamp},
        {"isBot", type == "bot" || platform == "jule"}
    };

    games::QuizAnswerResult quizAnswer;
    games::TtsAnswerResult ttsAnswer;
    QVariantMap quizRewardUnavailable;
    QVariantMap ttsRewardIdentity;
    QString ttsRewardEventId;
    QVariantMap ttsAction;
    QVariantMap siapaAction;
    QVariantMap labirinAction;
    bool gameProcessed = false;
    bool hostedTtsRewardRequested = false;
    if (chatMessages_.size() == kMaximumChatMessages) {
        chatMessages_.remove(0);
    }
    chatMessages_.push_back(item);
    if (type == "chat" &&
        interactionWarEngine_.isInteractionWarCommand(message)) {
        publishChatEvent("message", item);
        QPointer<QTcpSocket> guardedSocket(socket);
        QPointer<LocalCompatibilityServer> guardedServer(this);
        processInteractionWarCommand(
            message,
            platform,
            platformUserId,
            username,
            authorName,
            chatEventId,
            [guardedSocket, guardedServer, item, botRoute](
                const games::InteractionWarOperation &result,
                bool rewardConfirmed) {
                if (!guardedServer) return;
                const QVariantMap commandEvent{
                    {"platform", item.value("platform")},
                    {"eventId", item.value("id")},
                    {"authorName", item.value("author").toMap().value("name")},
                    {"command", item.value("message")},
                    {"accepted", result.success},
                    {"rewardConfirmed", rewardConfirmed},
                    {"reason", result.reason},
                    {"message", result.message},
                    {"event", result.event}
                };
                guardedServer->publishChatEvent("bot-command", commandEvent);
                QVariantMap response{
                    {"success", result.success},
                    {"interactionWar", commandEvent},
                    {"item", item}
                };
                if (botRoute) response.insert("botProcessed", true);
                if (guardedSocket) {
                    const int status = result.success
                        ? 200
                        : result.reason == "points_service_unavailable"
                            ? 503
                            : 409;
                    guardedServer->respondJson(
                        guardedSocket.data(), status, response);
                } else if (!result.success && !result.message.isEmpty()) {
                    const QVariantMap author = item.value("author").toMap();
                    guardedServer->publishBotReply(
                        item.value("platform").toString(),
                        item.value("id").toString(),
                        author.value("name").toString(),
                        result.message);
                }
            });
        return;
    }
    if (throwablesEngine_) {
        throwablesEngine_->observePlayer(
            platform, effectivePlatformUserId, username, authorName, eventType);
    }
    QVariantMap warzoneAction;
    if (eventType == "chat" && warzoneEngine_.isActive()) {
        const QString command = message.trimmed().toLower();
        if (command == "!join" || command == "!gabung" || command == "!masuk") {
            const games::WarzoneOperation joined =
                warzoneEngine_.join(
                    authorName,
                    platform,
                    effectivePlatformUserId,
                    chatEventId.isEmpty() ? item.value("id").toString() : chatEventId);
            warzoneAction = {
                {"accepted", joined.success},
                {"message", joined.message}
            };
            if (joined.success) gameProcessed = true;
        }
    } else if (eventType == "chat" && siapaEngine_ && siapaEngine_->isActive()) {
        gameProcessed = true;
        const QString command = message.trimmed().toLower();
        if (command == "!join" || command == "!gabung" || command == "!masuk") {
            const games::SiapaResult joined = siapaEngine_->join(
                authorName,
                platform,
                effectivePlatformUserId);
            siapaAction = QVariantMap{
                {"accepted", joined.success},
                {"message", joined.message}
            };
        } else if (command == "!kiri" || command == "!kanan" ||
                   command.startsWith("!pilih")) {
            const bool accepted = siapaEngine_->handlePlayerInput(authorName, command);
            siapaAction = QVariantMap{
                {"accepted", accepted},
                {"message", accepted
                     ? QStringLiteral("Pilihan Siapa diterima.")
                     : QStringLiteral("Pilihan tidak valid untuk ronde ini.")}
            };
        }
    } else if (eventType == "chat" && gameEngine_.isActive()) {
        gameProcessed = true;
        const QString command = message.trimmed().toLower();
        if (gameEngine_.isLobby()) {
            if (command == "join" || command == "!join" ||
                command == "gabung" || command == "!gabung" ||
                command == "masuk" || command == "!masuk") {
                const labirin::PlayerResult joined = gameEngine_.join(
                    authorName,
                    {},
                    platform,
                    effectivePlatformUserId);
                labirinAction = {
                    {"accepted", joined.success},
                    {"message", joined.reason}
                };
            }
        } else if (gameEngine_.isPlaying()) {
            static const QHash<QString, QString> movementCommands = {
                {"!atas", "atas"}, {"atas", "atas"}, {"!up", "atas"},
                {"up", "atas"}, {"!w", "atas"}, {"w", "atas"},
                {"!bawah", "bawah"}, {"bawah", "bawah"}, {"!down", "bawah"},
                {"down", "bawah"}, {"!s", "bawah"}, {"s", "bawah"},
                {"!kiri", "kiri"}, {"kiri", "kiri"}, {"!left", "kiri"},
                {"left", "kiri"}, {"!a", "kiri"}, {"a", "kiri"},
                {"!kanan", "kanan"}, {"kanan", "kanan"}, {"!right", "kanan"},
                {"right", "kanan"}, {"!d", "kanan"}, {"d", "kanan"}
            };
            const auto direction = movementCommands.constFind(command);
            if (direction != movementCommands.cend()) {
                const labirin::PlayerResult movement =
                    gameEngine_.movePlayer(authorName, direction.value());
                labirinAction = {
                    {"accepted", movement.success},
                    {"message", movement.reason},
                    {"moved", movement.moved},
                    {"finished", movement.finished}
                };
            }
        }
    } else if (eventType == "chat" && votingEngine_ && votingEngine_->isActive()) {
        gameProcessed = true;
        const QVariantMap voterIdentity{
                {"platform", platform},
                {"platformUserId", effectivePlatformUserId},
                {"username", username},
                {"displayName", authorName}
            };
        votingEngine_->castVote(authorName, message, voterIdentity);
    } else if (eventType == "chat" && quizEngine_ && quizEngine_->isActive()) {
        gameProcessed = true;
        quizAnswer = quizEngine_->checkAnswer(authorName, message);
    } else if (eventType == "chat" && ttsEngine_.isActive()) {
        const QString ttsStatus =
            ttsEngine_.publicState().value("status").toString();
        const QString userKey =
            platform + QLatin1Char(':') + effectivePlatformUserId;
        if (ttsStatus == "theme_collecting") {
            const bool accepted = ttsEngine_.suggestTheme(
                userKey, authorName, platform, message);
            gameProcessed = accepted;
            ttsAction = {{"type", "theme_suggestion"}, {"accepted", accepted}};
        } else if (ttsStatus == "voting") {
            const bool accepted =
                ttsEngine_.castThemeVote(userKey, message);
            gameProcessed = accepted;
            ttsAction = {{"type", "theme_vote"}, {"accepted", accepted}};
        } else {
            const bool cloudRewardRequired = !botRoute &&
                (platform == QStringLiteral("youtube") ||
                 platform == QStringLiteral("tiktok"));
            ttsAnswer = cloudRewardRequired
                ? ttsEngine_.prepareChatAnswer(authorName, message)
                : ttsEngine_.processChatAnswer(authorName, message);
            if (ttsAnswer.correct) {
                if (cloudRewardRequired) {
                    hostedTtsRewardRequested = true;
                    ttsRewardIdentity = {
                        {"platform", platform},
                        {"platformUserId", platformUserId},
                        {"username", username},
                        {"displayName", authorName}
                    };
                    ttsRewardEventId = chatEventId;
                } else {
                    gameProcessed = true;
                }
            }
        }
    }

    QVariantMap throwablesCommand;
    QVariantMap hostedBalanceIdentity;
    QVariantMap hostedThrowIdentity;
    QVariantMap hostedQuizIdentity;
    QString hostedThrowReservationId;
    QString hostedThrowTransactionId;
    QString hostedThrowEventId;
    QString hostedThrowDescription;
    QString hostedThrowIdempotencyKey;
    QString hostedQuizEventId;
    QString hostedQuizIdempotencyKey;
    int hostedThrowPrice = 0;
    bool hostedQuizRewardRequested = false;
    bool hostedBalanceRequested = false;
    bool hostedThrowRequested = false;
    if (quizAnswer.correct) {
        const QString quizPointsPlatform = platform;
        const QString quizPointsUserId = platformUserId.isEmpty() &&
                quizPointsPlatform == QStringLiteral("simulasi")
            ? username
            : platformUserId;
        if (!hostedCloudClient_) {
            quizRewardUnavailable = {
                {"success", false},
                {"reason", "points_service_unavailable"},
                {"message", "Hadiah poin Quiz belum dikirim karena layanan JULE Cloud tidak tersedia."}
            };
        } else if (quizPointsPlatform != QStringLiteral("youtube") &&
                   quizPointsPlatform != QStringLiteral("tiktok") &&
                   quizPointsPlatform != QStringLiteral("simulasi")) {
            quizRewardUnavailable = {
                {"success", false},
                {"reason", "unsupported_points_platform"},
                {"message", "Hadiah poin Quiz hanya mendukung TikTok, YouTube, dan simulasi."}
            };
        } else if (quizPointsUserId.isEmpty()) {
            quizRewardUnavailable = {
                {"success", false},
                {"reason", "platform_user_id_required"},
                {"message", "Hadiah poin Quiz memerlukan platformUserId stabil."}
            };
        } else {
            hostedQuizRewardRequested = true;
            hostedQuizIdentity = {
                {"platform", quizPointsPlatform},
                {"platformUserId", quizPointsUserId},
                {"username", username},
                {"displayName", authorName}
            };
            hostedQuizEventId = chatEventId.isEmpty()
                ? item.value("id").toString()
                : chatEventId;
            const QByteArray idempotencyMaterial = QStringList{
                quizPointsPlatform,
                quizPointsUserId,
                QStringLiteral("tebak_kata"),
                hostedQuizEventId
            }.join(QLatin1Char('\n')).toUtf8();
            hostedQuizIdempotencyKey =
                QStringLiteral("native:tebak-kata:%1")
                    .arg(QString::fromLatin1(
                        QCryptographicHash::hash(
                            idempotencyMaterial,
                            QCryptographicHash::Sha256).toHex()));
        }
    }
    if (!botRoute && eventType == "chat" && throwablesEngine_) {
        const QStringList commandParts = message.split(
            QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        const QString verb = commandParts.isEmpty()
            ? QString() : commandParts.first().toLower();
        const auto findItem = [this](const QString &query) {
            for (const QVariant &entry : throwablesEngine_->listItems()) {
                const QVariantMap catalogItem = entry.toMap();
                if (catalogItem.value("id").toString().compare(query, Qt::CaseInsensitive) == 0 ||
                    catalogItem.value("name").toString().compare(query, Qt::CaseInsensitive) == 0) {
                    return catalogItem;
                }
            }
            return QVariantMap{};
        };
        if (verb == "!item" || verb == "!items") {
            const QVariantList items = throwablesEngine_->listItems(true);
            QStringList summaries;
            for (const QVariant &entry : items) {
                const QVariantMap catalogItem = entry.toMap();
                summaries.push_back(QStringLiteral("%1 %2 (%3 poin)")
                    .arg(catalogItem.value("icon").toString())
                    .arg(catalogItem.value("name").toString())
                    .arg(catalogItem.value("price").toInt()));
            }
            throwablesCommand = {
                {"handled", true},
                {"success", !items.isEmpty()},
                {"items", items},
                {"message", items.isEmpty()
                    ? QStringLiteral("Saat ini belum ada item Throwables yang aktif.")
                    : QStringLiteral("Daftar Item Throwables Aktif: %1")
                          .arg(summaries.join(QStringLiteral(" • ")))}
            };
        } else if (verb == "!iteminfo") {
            const QString query = commandParts.mid(1).join(QLatin1Char(' ')).trimmed();
            if (query.isEmpty()) {
                throwablesCommand = {
                    {"handled", true}, {"success", false},
                    {"reason", "missing_item_name"},
                    {"message", "Gunakan: !iteminfo <nama_item> (contoh: !iteminfo sandal)."}
                };
            } else {
                const QVariantMap selectedItem = findItem(query);
                if (selectedItem.isEmpty()) {
                    throwablesCommand = {
                        {"handled", true}, {"success", false},
                        {"reason", "item_not_found"},
                        {"message", QStringLiteral(
                            "Item \"%1\" tidak ditemukan. Ketik !item untuk melihat daftar item.")
                                .arg(query)}
                    };
                } else {
                    const double cooldown = selectedItem.value("cooldownMs").toInt() / 1000.0;
                    const double duration = selectedItem.value("durationMs").toInt() / 1000.0;
                    const QString status = selectedItem.value("enabled").toBool()
                        ? QStringLiteral("Aktif") : QStringLiteral("Nonaktif");
                    const QString effect = selectedItem.value("description").toString().isEmpty()
                        ? selectedItem.value("impactAnimation").toString()
                        : selectedItem.value("description").toString();
                    const QString infoMessage = QStringLiteral(
                        "%1 %2 (%3) | Harga: %4 poin | Cooldown: %5d | Durasi: %6d | Status: %7 | Efek: %8")
                        .arg(selectedItem.value("icon").toString())
                        .arg(selectedItem.value("name").toString())
                        .arg(selectedItem.value("id").toString())
                        .arg(selectedItem.value("price").toInt())
                        .arg(QString::number(cooldown, 'f', 1))
                        .arg(QString::number(duration, 'f', 1))
                        .arg(status)
                        .arg(effect);
                    throwablesCommand = {
                        {"handled", true}, {"success", true},
                        {"item", selectedItem},
                        {"message", infoMessage}
                    };
                }
            }
        } else if (verb == "!lempar") {
            const QString help = QStringLiteral(
                "Panduan Throwables: ketik !lempar @username nama_item (contoh: !lempar @budi sandal). Untuk username sama lintas platform pakai tt:@user atau yt:@user. Perintah lain: !item, !iteminfo <item>, !saldo.");
            if (!throwablesEngine_->settings().value("enabled").toBool()) {
                throwablesCommand = {
                    {"handled", true}, {"success", false},
                    {"reason", "system_disabled"},
                    {"message", "Fitur Throwables sedang dinonaktifkan oleh streamer."}
                };
            } else if (commandParts.size() == 1 ||
                       (commandParts.size() == 2 &&
                        QStringList{"help", "panduan", "bantuan", "?"}
                            .contains(commandParts.at(1).toLower()))) {
                throwablesCommand = {
                    {"handled", true}, {"success", true},
                    {"reason", "help"}, {"message", help}
                };
            } else if (commandParts.size() < 3) {
                throwablesCommand = {
                    {"handled", true}, {"success", false},
                    {"reason", "invalid_syntax"},
                    {"message", QStringLiteral("Format !lempar kurang lengkap. %1").arg(help)}
                };
            } else {
                QString rawTarget = commandParts.at(1);
                QString itemQuery = commandParts.mid(2).join(QLatin1Char(' ')).trimmed();
                const QRegularExpression targetPattern(
                    QStringLiteral("^(?:@|tt:|tiktok:|yt:|youtube:|simulasi:)"),
                    QRegularExpression::CaseInsensitiveOption);
                if (!targetPattern.match(commandParts.at(1)).hasMatch() &&
                    targetPattern.match(commandParts.at(2)).hasMatch() &&
                    !findItem(commandParts.at(1)).isEmpty()) {
                    rawTarget = commandParts.at(2);
                    itemQuery = commandParts.at(1);
                    const QString remaining = commandParts.mid(3).join(QLatin1Char(' ')).trimmed();
                    if (!remaining.isEmpty()) {
                        itemQuery += QLatin1Char(' ');
                        itemQuery += remaining;
                    }
                }
                const QVariantMap selectedItem = findItem(itemQuery);
                if (selectedItem.isEmpty()) {
                    throwablesCommand = {
                        {"handled", true}, {"success", false},
                        {"reason", "item_not_found"},
                        {"message", QStringLiteral(
                            "Item \"%1\" tidak ditemukan. Ketik !item untuk melihat daftar item.")
                                .arg(itemQuery)}
                    };
                } else if (!selectedItem.value("enabled").toBool()) {
                    throwablesCommand = {
                        {"handled", true}, {"success", false},
                        {"reason", "item_disabled"},
                        {"message", QStringLiteral("Item %1 %2 sedang dinonaktifkan.")
                            .arg(selectedItem.value("icon").toString(),
                                 selectedItem.value("name").toString())}
                    };
                } else {
                    const QVariantMap resolution = throwablesEngine_->resolveActivePlayer(
                        rawTarget, platform, effectivePlatformUserId);
                    const QString resolutionStatus = resolution.value("status").toString();
                    if (resolutionStatus == "invalid_target") {
                        throwablesCommand = {
                            {"handled", true}, {"success", false},
                            {"reason", "invalid_target"},
                            {"message", "Target tidak valid. Sebutkan @username target."}
                        };
                    } else if (resolutionStatus == "not_found") {
                        throwablesCommand = {
                            {"handled", true}, {"success", false},
                            {"reason", "target_not_found"},
                            {"message", QStringLiteral(
                                "Target \"%1\" belum terdeteksi di roster simulasi native.")
                                    .arg(resolution.value("query").toString())}
                        };
                    } else if (resolutionStatus == "ambiguous") {
                        QStringList hints;
                        for (const QVariant &entry : resolution.value("candidates").toList()) {
                            const QString candidatePlatform =
                                entry.toMap().value("platform").toString();
                            const QString prefix = candidatePlatform == "tiktok" ? "tt"
                                : candidatePlatform == "youtube" ? "yt" : candidatePlatform;
                            hints.push_back(QStringLiteral("%1:@%2")
                                .arg(prefix, entry.toMap().value("username").toString()));
                        }
                        throwablesCommand = {
                            {"handled", true}, {"success", false},
                            {"reason", "ambiguous_target"},
                            {"candidates", resolution.value("candidates")},
                            {"message", QStringLiteral(
                                "Target ditemukan di beberapa platform. Spesifikkan: %1")
                                    .arg(hints.join(QStringLiteral(" atau ")))}
                        };
                    } else if (resolutionStatus == "self_throw") {
                        throwablesCommand = {
                            {"handled", true}, {"success", false},
                            {"reason", "self_throw"},
                            {"message", QStringLiteral(
                                "@%1 tidak bisa melempar item ke diri sendiri.")
                                    .arg(username)}
                        };
                    } else if (resolutionStatus == "found") {
                        const QVariantMap target = resolution.value("player").toMap();
                        const QString pointsPlatform = platform;
                        const QString pointsUserId = platformUserId.isEmpty() &&
                                pointsPlatform == QStringLiteral("simulasi")
                            ? username
                            : platformUserId;
                        if (!hostedCloudClient_) {
                            throwablesCommand = {
                                {"handled", true}, {"success", false},
                                {"reason", "points_service_unavailable"},
                                {"target", target}, {"item", selectedItem},
                                {"message", "Layanan points JULE Cloud belum tersedia."}
                            };
                        } else if ((pointsPlatform != QStringLiteral("youtube") &&
                                    pointsPlatform != QStringLiteral("tiktok") &&
                                    pointsPlatform != QStringLiteral("simulasi")) ||
                                   pointsUserId.isEmpty()) {
                            throwablesCommand = {
                                {"handled", true}, {"success", false},
                                {"reason", "platform_user_id_required"},
                                {"target", target}, {"item", selectedItem},
                                {"message", "Lemparan cloud memerlukan ID platform stabil pada event chat."}
                            };
                        } else if (selectedItem.value("price").toInt() > 0 &&
                                   chatEventId.isEmpty()) {
                            throwablesCommand = {
                                {"handled", true}, {"success", false},
                                {"reason", "event_id_required"},
                                {"target", target}, {"item", selectedItem},
                                {"message", "Lemparan berbayar memerlukan eventId stabil agar transaksi tidak terduplikasi."}
                            };
                        } else {
                            const QString throwEventId = chatEventId.isEmpty()
                                ? item.value("id").toString()
                                : chatEventId;
                            const QVariantMap sender = {
                                {"platform", pointsPlatform},
                                {"platformUserId", pointsUserId},
                                {"username", username},
                                {"displayName", authorName}
                            };
                            const games::ThrowablesResult reservation =
                                throwablesEngine_->reservePaidThrow(
                                    sender,
                                    target,
                                    selectedItem.value("id").toString(),
                                    throwEventId);
                            if (!reservation.success) {
                                const QString reason = reservation.reason;
                                QString messageForViewer =
                                    QStringLiteral("Lemparan belum diproses (%1).")
                                        .arg(reason);
                                if (reason == QStringLiteral("queue_full")) {
                                    messageForViewer =
                                        QStringLiteral("Antrean lemparan penuh; poin belum dipotong.");
                                } else if (reason == QStringLiteral("cooldown_active")) {
                                    const int seconds = std::max(
                                        1,
                                        static_cast<int>(std::ceil(
                                            reservation.value.value("remainingMs").toDouble() /
                                            1000.0)));
                                    messageForViewer = QStringLiteral(
                                        "Item masih cooldown untuk @%1 (%2 detik).")
                                        .arg(username).arg(seconds);
                                } else if (reason == QStringLiteral("duplicate_event")) {
                                    messageForViewer =
                                        QStringLiteral("Perintah lempar duplikat diabaikan.");
                                } else if (reason == QStringLiteral("system_disabled")) {
                                    messageForViewer =
                                        QStringLiteral("Fitur Throwables sedang dinonaktifkan.");
                                } else if (reason == QStringLiteral("persistence_unavailable")) {
                                    messageForViewer =
                                        QStringLiteral("Riwayat Throwables tidak tersedia; poin belum dipotong.");
                                }
                                throwablesCommand = {
                                    {"handled", true}, {"success", false},
                                    {"reason", reason}, {"target", target},
                                    {"item", selectedItem},
                                    {"message", messageForViewer}
                                };
                            } else {
                                hostedThrowRequested = true;
                                hostedThrowIdentity = sender;
                                hostedThrowReservationId =
                                    reservation.value.value("reservationId").toString();
                                hostedThrowTransactionId =
                                    reservation.value.value("transactionId").toString();
                                hostedThrowEventId =
                                    reservation.value.value("eventId").toString();
                                hostedThrowPrice = selectedItem.value("price").toInt();
                                hostedThrowDescription = QStringLiteral("Lempar %1 ke @%2")
                                    .arg(selectedItem.value("name").toString(),
                                         target.value("username").toString());
                                const QByteArray idempotencyMaterial = QStringList{
                                    pointsPlatform,
                                    pointsUserId,
                                    QStringLiteral("throwables"),
                                    throwEventId
                                }.join(QLatin1Char('\n')).toUtf8();
                                hostedThrowIdempotencyKey =
                                    QStringLiteral("native:throwables:%1")
                                        .arg(QString::fromLatin1(
                                            QCryptographicHash::hash(
                                                idempotencyMaterial,
                                                QCryptographicHash::Sha256).toHex()));
                            }
                        }
                    } else {
                        throwablesCommand = {
                            {"handled", true}, {"success", false},
                            {"reason", "target_resolution_failed"},
                            {"message", "Target tidak dapat diverifikasi."}
                        };
                    }
                }
            }
        } else if (verb == "!saldo") {
            const QString pointsPlatform = platform;
            const QString pointsUserId = platformUserId.isEmpty() &&
                    pointsPlatform == QStringLiteral("simulasi")
                ? username
                : platformUserId;
            if (!hostedCloudClient_) {
                throwablesCommand = {
                    {"handled", true}, {"success", false},
                    {"reason", "points_service_unavailable"},
                    {"message", "Layanan saldo JULE Cloud belum tersedia."}
                };
            } else if (pointsPlatform != QStringLiteral("youtube") &&
                       pointsPlatform != QStringLiteral("tiktok") &&
                       pointsPlatform != QStringLiteral("simulasi")) {
                throwablesCommand = {
                    {"handled", true}, {"success", false},
                    {"reason", "unsupported_points_platform"},
                    {"message", "Saldo cloud hanya tersedia untuk TikTok, YouTube, dan simulasi."}
                };
            } else if (pointsUserId.isEmpty()) {
                throwablesCommand = {
                    {"handled", true}, {"success", false},
                    {"reason", "platform_user_id_required"},
                    {"message", "Saldo cloud memerlukan platformUserId stabil pada event chat."}
                };
            } else {
                hostedBalanceRequested = true;
                hostedBalanceIdentity = {
                    {"platform", pointsPlatform},
                    {"platformUserId", pointsUserId},
                    {"username", username},
                    {"displayName", authorName}
                };
            }
        }
    }

    publishChatEvent("message", item);
    const bool interactiveGameActive =
        gameEngine_.isActive() ||
        (siapaEngine_ && siapaEngine_->isActive()) ||
        (quizEngine_ && quizEngine_->isActive()) ||
        (votingEngine_ && votingEngine_->isActive()) ||
        warzoneEngine_.isActive() ||
        ttsEngine_.isActive();
    const bool aiResponseScheduled =
        eventType == "chat" && !gameProcessed && !interactiveGameActive &&
        maybeGenerateAiReply(
            platform,
            effectivePlatformUserId,
            authorName,
            message,
            chatEventId.isEmpty() ? item.value("id").toString() : chatEventId,
            true);
    QVariantMap response = {
        {"success", true},
        {"message", botRoute && gameProcessed
             ? "Pesan simulasi diproses oleh game lokal."
             : botRoute && aiResponseScheduled
             ? "Respons AI sedang diproses."
             : botRoute
             ? "Pesan simulasi diterbitkan; tidak ada command atau respons AI yang diproses."
             : "Pesan simulasi berhasil dikirim ke live chat overlay!"},
        {"item", item}
    };
    if (quizAnswer.correct) {
        response.insert("quizAnswer", QVariantMap{
            {"correct", true},
            {"user", quizAnswer.user},
            {"points", quizAnswer.points},
            {"rank", quizAnswer.rank}
        });
    }
    if (ttsAnswer.correct && !hostedTtsRewardRequested) {
        response.insert("ttsAnswer", QVariantMap{
            {"correct", true},
            {"user", ttsAnswer.username},
            {"answer", ttsAnswer.answer},
            {"points", ttsAnswer.points}
        });
    }
    if (!ttsAction.isEmpty()) {
        response.insert("ttsAction", ttsAction);
    }
    if (!siapaAction.isEmpty()) {
        response.insert("siapaAction", siapaAction);
    }
    if (!labirinAction.isEmpty()) {
        response.insert("labirinAction", labirinAction);
    }
    if (!warzoneAction.isEmpty()) {
        response.insert("warzoneAction", warzoneAction);
    }
    if (!throwablesCommand.isEmpty()) {
        response.insert("throwablesCommand", throwablesCommand);
    }
    if (!quizRewardUnavailable.isEmpty()) {
        quizRewardUnavailable.insert("points", quizAnswer.points);
        quizRewardUnavailable.insert("rank", quizAnswer.rank);
        response.insert("quizReward", quizRewardUnavailable);
    }
    if (botRoute) {
        response.insert("botProcessed", gameProcessed || aiResponseScheduled);
        response.insert("aiResponsePending", aiResponseScheduled);
    }
    if (hostedTtsRewardRequested) {
        QPointer<QTcpSocket> guardedSocket(socket);
        QPointer<LocalCompatibilityServer> guardedServer(this);
        const QString chatItemId = item.value("id").toString();
        applyTtsPointReward(
            ttsRewardIdentity,
            ttsAnswer,
            ttsRewardEventId,
            [guardedServer,
             guardedSocket,
             response,
             ttsAnswer,
             chatItemId](
                bool rewardSucceeded,
                QVariantMap rewardResult,
                QString errorMessage) mutable {
                if (!guardedServer) {
                    return;
                }
                const bool answerCommitted = rewardSucceeded &&
                    guardedServer->ttsEngine_.commitChatAnswer(ttsAnswer);
                if (!answerCommitted) {
                    guardedServer->ttsEngine_.cancelChatAnswer(ttsAnswer);
                }

                QVariantMap payload = response;
                QVariantMap reward = {
                    {"success", answerCommitted},
                    {"points", ttsAnswer.points}
                };
                if (answerCommitted) {
                    reward.insert(
                        "duplicate", rewardResult.value("duplicate").toBool());
                    payload.insert("message",
                        QStringLiteral("Jawaban TTS benar; hadiah poin telah dikonfirmasi."));
                    payload.insert("ttsAnswer", QVariantMap{
                        {"correct", true},
                        {"user", ttsAnswer.username},
                        {"answer", ttsAnswer.answer},
                        {"points", ttsAnswer.points}
                    });
                    QVariantMap item = payload.value("item").toMap();
                    item.insert("ttsAnswer", QVariantMap{
                        {"answer", ttsAnswer.answer},
                        {"points", ttsAnswer.points}
                    });
                    payload.insert("item", item);
                    const auto chatItem = std::find_if(
                        guardedServer->chatMessages_.begin(),
                        guardedServer->chatMessages_.end(),
                        [&chatItemId](const QVariantMap &entry) {
                            return entry.value("id").toString() == chatItemId;
                        });
                    if (chatItem != guardedServer->chatMessages_.end()) {
                        *chatItem = item;
                    }
                } else {
                    const QString reason = rewardResult.value("reason").toString()
                        .isEmpty()
                            ? QStringLiteral("points_reward_failed")
                            : rewardResult.value("reason").toString();
                    reward.insert("reason", reason);
                    reward.insert(
                        "message",
                        errorMessage.isEmpty()
                            ? QStringLiteral("Jawaban belum dikonfirmasi; hadiah poin gagal.")
                            : errorMessage);
                    payload.insert(
                        "message",
                        QStringLiteral("Jawaban TTS belum diterima karena hadiah poin tidak terkonfirmasi."));
                }
                payload.insert("ttsReward", reward);
                guardedServer->publishChatEvent(
                    "message", payload.value("item").toMap());
                if (guardedSocket) {
                    guardedServer->respondJson(
                        guardedSocket.data(), 200, payload);
                }
            });
        return;
    }
    if (hostedBalanceRequested) {
        QPointer<QTcpSocket> guardedSocket(socket);
        QPointer<LocalCompatibilityServer> guardedServer(this);
        hostedCloudClient_->getPoints(
            hostedBalanceIdentity,
            [guardedServer, guardedSocket, response, username, platform](
                bool requestSucceeded,
                QVariantMap result,
                QString errorMessage) mutable {
                if (!guardedServer) {
                    return;
                }

                QVariantMap command = {
                    {"handled", true},
                    {"success", requestSucceeded}
                };
                if (!requestSucceeded) {
                    command.insert("reason", "points_request_failed");
                    command.insert("message", errorMessage);
                } else {
                    const qlonglong points =
                        result.value("points").toLongLong();
                    command.insert("balance", points);
                    command.insert("level", result.value("level"));
                    command.insert("message", QStringLiteral(
                        "Saldo poin @%1 (%2): %3 poin.")
                            .arg(username, platform.toUpper())
                            .arg(points));
                }
                response.insert("throwablesCommand", command);
                if (guardedSocket) {
                    guardedServer->respondJson(
                        guardedSocket.data(), 200, response);
                    return;
                }
                const QVariantMap item = response.value("item").toMap();
                const QVariantMap author = item.value("author").toMap();
                guardedServer->publishBotReply(
                    item.value("platform").toString(),
                    item.value("id").toString(),
                    author.value("name").toString(),
                    command.value("message").toString());
            });
        return;
    }
    if (hostedThrowRequested) {
        QPointer<QTcpSocket> guardedSocket(socket);
        QPointer<LocalCompatibilityServer> guardedServer(this);
        const auto finishResponse =
            [guardedServer, guardedSocket, response](QVariantMap command) {
                if (!guardedServer) {
                    return;
                }
                QVariantMap payload = response;
                payload.insert("throwablesCommand", command);
                if (guardedSocket) {
                    guardedServer->respondJson(
                        guardedSocket.data(), 200, payload);
                    return;
                }
                const QVariantMap item = response.value("item").toMap();
                const QVariantMap author = item.value("author").toMap();
                guardedServer->publishBotReply(
                    item.value("platform").toString(),
                    item.value("id").toString(),
                    author.value("name").toString(),
                    command.value("message").toString());
            };
        const auto refundCharge = [
            guardedServer,
            finishResponse,
            hostedThrowIdentity,
            hostedThrowPrice,
            hostedThrowTransactionId,
            hostedThrowEventId,
            hostedThrowDescription,
            hostedThrowIdempotencyKey
        ](const QString &failureReason, const QString &failureMessage) {
            if (hostedThrowPrice <= 0) {
                finishResponse({
                    {"handled", true}, {"success", false},
                    {"reason", failureReason}, {"message", failureMessage}
                });
                return;
            }
            if (!guardedServer || !guardedServer->hostedCloudClient_) {
                finishResponse({
                    {"handled", true}, {"success", false},
                    {"reason", "refund_not_confirmed"},
                    {"message", "Transaksi gagal setelah poin terpotong; pengembalian belum terkonfirmasi."}
                });
                return;
            }

            const QString refundEventId =
                hostedThrowEventId + QStringLiteral(":refund");
            const QByteArray refundMaterial =
                (hostedThrowIdempotencyKey + QStringLiteral(":refund")).toUtf8();
            const QString refundIdempotencyKey =
                QStringLiteral("native:throwables-refund:%1")
                    .arg(QString::fromLatin1(
                        QCryptographicHash::hash(
                            refundMaterial, QCryptographicHash::Sha256).toHex()));
            QVariantMap refundTransaction = hostedThrowIdentity;
            refundTransaction.insert("amount", hostedThrowPrice);
            refundTransaction.insert("source", "throwables_refund");
            refundTransaction.insert(
                "description", QStringLiteral("Refund lemparan %1")
                                   .arg(hostedThrowDescription));
            refundTransaction.insert("idempotencyKey", refundIdempotencyKey);
            refundTransaction.insert("eventId", refundEventId);
            guardedServer->hostedCloudClient_->applyPoints(
                refundTransaction,
                [finishResponse, failureReason, failureMessage](
                    bool refundRequestSucceeded,
                    QVariantMap refundResult,
                    QString refundError) {
                    const bool refundSucceeded = refundRequestSucceeded &&
                        refundResult.value("success").toBool();
                    finishResponse({
                        {"handled", true}, {"success", false},
                        {"reason", refundSucceeded
                            ? failureReason
                            : QStringLiteral("refund_not_confirmed")},
                        {"refundConfirmed", refundSucceeded},
                        {"message", refundSucceeded
                            ? QStringLiteral("%1 Poin telah dikembalikan.")
                                  .arg(failureMessage)
                            : QStringLiteral(
                                  "%1 Pengembalian poin belum terkonfirmasi; hubungi streamer.")
                                  .arg(failureMessage + QLatin1Char(' ') + refundError)}
                    });
                });
        };
        const HostedCloudClient::PointOperationCallback pointResult =
            [
                guardedServer,
                hostedThrowReservationId,
                hostedThrowIdentity,
                hostedThrowPrice,
                refundCharge,
                finishResponse
            ](bool requestSucceeded,
              QVariantMap result,
              QString errorMessage) mutable {
                if (!guardedServer || !guardedServer->throwablesEngine_) {
                    return;
                }
                if (!requestSucceeded) {
                    guardedServer->throwablesEngine_->cancelPaidThrow(
                        hostedThrowReservationId);
                    const int httpStatus =
                        result.value("httpStatus").toInt();
                    const bool transactionStatusUnknown =
                        hostedThrowPrice > 0 &&
                        (httpStatus == 0 || httpStatus == 408 || httpStatus >= 500);
                    finishResponse({
                        {"handled", true}, {"success", false},
                        {"reason", transactionStatusUnknown
                            ? QStringLiteral("transaction_status_unknown")
                            : QStringLiteral("points_request_failed")},
                        {"message", transactionStatusUnknown
                            ? QStringLiteral(
                                  "Status potongan poin belum terkonfirmasi. Cek saldo dan ulangi hanya dengan eventId yang sama.")
                            : errorMessage}
                    });
                    return;
                }
                if (hostedThrowPrice > 0 &&
                    !result.value("success").toBool()) {
                    guardedServer->throwablesEngine_->cancelPaidThrow(
                        hostedThrowReservationId);
                    const QString reason =
                        result.value("reason").toString().isEmpty()
                            ? QStringLiteral("transaction_failed")
                            : result.value("reason").toString();
                    bool balanceOk = false;
                    const qlonglong balance =
                        result.value("points").toLongLong(&balanceOk);
                    QString message;
                    if (reason == QStringLiteral("insufficient_balance")) {
                        message = balanceOk
                            ? QStringLiteral(
                                  "Saldo @%1 tidak cukup. Butuh %2 poin, saldo saat ini %3 poin.")
                                  .arg(hostedThrowIdentity.value("username").toString())
                                  .arg(hostedThrowPrice)
                                  .arg(balance)
                            : QStringLiteral(
                                  "Saldo tidak cukup untuk item ini; dibutuhkan %1 poin.")
                                  .arg(hostedThrowPrice);
                    } else {
                        message = QStringLiteral(
                            "Transaksi poin gagal (%1); lemparan dibatalkan.")
                                      .arg(reason);
                    }
                    QVariantMap command = {
                        {"handled", true}, {"success", false},
                        {"reason", reason}, {"required", hostedThrowPrice},
                        {"message", message}
                    };
                    if (balanceOk) {
                        command.insert("balance", balance);
                    }
                    finishResponse(command);
                    return;
                }

                bool balanceOk = false;
                const qlonglong balance = result.value("points").toLongLong(&balanceOk);
                if (!balanceOk || balance < 0) {
                    guardedServer->throwablesEngine_->cancelPaidThrow(
                        hostedThrowReservationId);
                    refundCharge(
                        QStringLiteral("invalid_points_response"),
                        QStringLiteral("Saldo transaksi tidak valid."));
                    return;
                }
                const games::ThrowablesResult committed =
                    guardedServer->throwablesEngine_->completePaidThrow(
                        hostedThrowReservationId, balance);
                if (!committed.success) {
                    guardedServer->throwablesEngine_->cancelPaidThrow(
                        hostedThrowReservationId);
                    refundCharge(
                        committed.reason,
                        QStringLiteral("Lemparan tidak dapat dimasukkan ke antrean."));
                    return;
                }
                QVariantMap command = {
                    {"handled", true}, {"success", true},
                    {"event", committed.value.value("event")},
                    {"pointsSpent", committed.value.value("pointsSpent")},
                    {"balanceAfter", committed.value.value("balanceAfter")},
                    {"message", committed.value.value("message")}
                };
                finishResponse(command);
            };

        if (hostedThrowPrice > 0) {
            QVariantMap transaction = hostedThrowIdentity;
            transaction.insert("amount", -hostedThrowPrice);
            transaction.insert("source", "throwables");
            transaction.insert(
                "description", hostedThrowDescription);
            transaction.insert("idempotencyKey", hostedThrowIdempotencyKey);
            transaction.insert("eventId", hostedThrowEventId);
            transaction.insert("metadata", QVariantMap{
                {"native", true},
                {"throwTransactionId", hostedThrowTransactionId}
            });
            hostedCloudClient_->applyPoints(transaction, pointResult);
        } else {
            hostedCloudClient_->getPoints(hostedThrowIdentity, pointResult);
        }
        return;
    }
    if (hostedQuizRewardRequested) {
        QPointer<QTcpSocket> guardedSocket(socket);
        QPointer<LocalCompatibilityServer> guardedServer(this);
        QVariantMap transaction = hostedQuizIdentity;
        transaction.insert("amount", quizAnswer.points);
        transaction.insert("source", "tebak_kata");
        transaction.insert(
            "description",
            QStringLiteral("Juara %1 Tebak Kata").arg(quizAnswer.rank));
        transaction.insert("idempotencyKey", hostedQuizIdempotencyKey);
        transaction.insert("eventId", hostedQuizEventId);
        hostedCloudClient_->applyPoints(
            transaction,
            [guardedServer, guardedSocket, response, quizAnswer](
                bool requestSucceeded,
                QVariantMap result,
                QString errorMessage) mutable {
                if (!guardedServer) {
                    return;
                }

                const bool duplicate = result.value("duplicate").toBool();
                const bool rewardSucceeded = requestSucceeded &&
                    (result.value("success").toBool() || duplicate);
                QVariantMap reward = {
                    {"success", rewardSucceeded},
                    {"points", quizAnswer.points},
                    {"rank", quizAnswer.rank}
                };
                if (!rewardSucceeded) {
                    const int httpStatus = result.value("httpStatus").toInt();
                    const bool transactionStatusUnknown = !requestSucceeded &&
                        (httpStatus == 0 || httpStatus == 408 || httpStatus >= 500);
                    QString reason;
                    QString message;
                    if (transactionStatusUnknown) {
                        reason = QStringLiteral("transaction_status_unknown");
                        message = QStringLiteral(
                            "Status hadiah poin Quiz belum terkonfirmasi. Periksa saldo sebelum melakukan penyesuaian manual.");
                    } else {
                        reason = result.value("reason").toString();
                        if (reason.isEmpty()) {
                            reason = QStringLiteral("points_request_failed");
                        }
                        message = errorMessage.isEmpty()
                            ? QStringLiteral("Hadiah poin Quiz gagal disimpan (%1).")
                                  .arg(reason)
                            : errorMessage;
                    }
                    reward.insert("reason", reason);
                    reward.insert("message", message);
                } else {
                    reward.insert("duplicate", duplicate);
                    reward.insert("balance", result.value("points"));
                    reward.insert(
                        "message",
                        QStringLiteral("Hadiah Quiz +%1 poin berhasil disimpan.")
                            .arg(quizAnswer.points));
                }
                QVariantMap payload = response;
                payload.insert("quizReward", reward);
                if (guardedSocket) {
                    guardedServer->respondJson(
                        guardedSocket.data(), 200, payload);
                    return;
                }
                const QVariantMap item = response.value("item").toMap();
                const QVariantMap author = item.value("author").toMap();
                const QString rewardMessage =
                    reward.value("message").toString();
                guardedServer->publishBotReply(
                    item.value("platform").toString(),
                    item.value("id").toString(),
                    author.value("name").toString(),
                    rewardMessage.isEmpty()
                        ? QStringLiteral("Jawaban Quiz diterima.")
                        : rewardMessage);
            });
        return;
    }
    respondJson(socket, 200, response);
}

QVariantList LocalCompatibilityServer::recentChatMessages(int limit) const
{
    const int count = std::min(
        static_cast<int>(chatMessages_.size()),
        std::clamp(limit, 1, kMaximumChatMessages));
    QVariantList messages;
    messages.reserve(count);
    const int first = chatMessages_.size() - count;
    for (int index = first; index < static_cast<int>(chatMessages_.size()); ++index) {
        messages.push_back(chatMessages_[index]);
    }
    return messages;
}

void LocalCompatibilityServer::publishChatEvent(
    const QByteArray &eventName,
    const QVariantMap &payload)
{
    const auto clients = chatEventStreams_.values();
    for (QTcpSocket *socket : clients) {
        if (!socket || socket->state() != QAbstractSocket::ConnectedState) {
            chatEventStreams_.remove(socket);
            continue;
        }
        if (socket->bytesToWrite() > kMaximumQueuedSseBytes) {
            socket->disconnectFromHost();
            continue;
        }
        sendSse(socket, eventName, payload);
    }
}

void LocalCompatibilityServer::publishMediaShareState()
{
    if (!mediaShareEngine_) {
        return;
    }
    const auto clients = mediaShareEventStreams_.values();
    for (QTcpSocket *socket : clients) {
        if (!socket || socket->state() != QAbstractSocket::ConnectedState) {
            mediaShareEventStreams_.remove(socket);
            continue;
        }
        if (socket->bytesToWrite() > kMaximumQueuedSseBytes) {
            socket->disconnectFromHost();
            continue;
        }
        sendSse(socket, "mediashare-state", mediaShareEngine_->publicState());
    }
}

void LocalCompatibilityServer::publishThrowablesState()
{
    if (!throwablesEngine_) {
        return;
    }
    const auto clients = throwablesEventStreams_.values();
    for (QTcpSocket *socket : clients) {
        if (!socket || socket->state() != QAbstractSocket::ConnectedState) {
            throwablesEventStreams_.remove(socket);
            continue;
        }
        if (socket->bytesToWrite() > kMaximumQueuedSseBytes) {
            socket->disconnectFromHost();
            continue;
        }
        sendSse(socket, "throwable-state", throwablesEngine_->publicState());
    }
}

void LocalCompatibilityServer::publishThrowablesSettings(const QVariantMap &settings)
{
    const auto clients = throwablesEventStreams_.values();
    for (QTcpSocket *socket : clients) {
        if (!socket || socket->state() != QAbstractSocket::ConnectedState) {
            throwablesEventStreams_.remove(socket);
            continue;
        }
        if (socket->bytesToWrite() > kMaximumQueuedSseBytes) {
            socket->disconnectFromHost();
            continue;
        }
        sendSse(socket, "throwable-settings", settings);
    }
}

void LocalCompatibilityServer::publishThrowablesEvent(const QVariantMap &event)
{
    const auto clients = throwablesEventStreams_.values();
    for (QTcpSocket *socket : clients) {
        if (!socket || socket->state() != QAbstractSocket::ConnectedState) {
            throwablesEventStreams_.remove(socket);
            continue;
        }
        if (socket->bytesToWrite() > kMaximumQueuedSseBytes) {
            socket->disconnectFromHost();
            continue;
        }
        sendSse(socket, "throwable", event);
    }
}

void LocalCompatibilityServer::openThrowablesEventStream(QTcpSocket *socket)
{
    if (eventStreams_.size() + chatEventStreams_.size() +
            mediaShareEventStreams_.size() + throwablesEventStreams_.size() >=
        kMaximumEventStreams) {
        respondJson(socket, 503, {
            {"success", false},
            {"reason", "too_many_throwable_event_streams"}
        });
        return;
    }
    throwablesEventStreams_.insert(socket);
    socket->write(
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: text/event-stream; charset=utf-8\r\n"
        "Cache-Control: no-cache, no-transform\r\n"
        "Connection: keep-alive\r\n"
        "X-Accel-Buffering: no\r\n"
        "X-Content-Type-Options: nosniff\r\n\r\n");
    socket->flush();
    sendSse(socket, "throwable-init", {
        {"settings", throwablesEngine_->settings()},
        {"queue", throwablesEngine_->publicState().value("queue")},
        {"platforms", throwablesEngine_->platformSnapshot()}
    });
}

void LocalCompatibilityServer::openChatEventStream(QTcpSocket *socket)
{
    if (eventStreams_.size() + chatEventStreams_.size() +
            mediaShareEventStreams_.size() + throwablesEventStreams_.size() >=
        kMaximumEventStreams) {
        respondJson(socket, 503, {
            {"success", false},
            {"reason", "too_many_chat_event_streams"}
        });
        return;
    }

    const QVariantMap initialPayload = {
        {"type", "init"},
        {"messages", recentChatMessages(30)},
        {"serverTime", QDateTime::currentMSecsSinceEpoch()}
    };
    chatEventStreams_.insert(socket);
    socket->write(
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: text/event-stream; charset=utf-8\r\n"
        "Cache-Control: no-cache, no-transform\r\n"
        "Connection: keep-alive\r\n"
        "X-Accel-Buffering: no\r\n"
        "X-Content-Type-Options: nosniff\r\n\r\n");
    socket->flush();
    sendSse(socket, "init", initialPayload);
}

void LocalCompatibilityServer::openMediaShareEventStream(QTcpSocket *socket)
{
    if (!mediaShareEngine_) {
        reject(socket, 503, "mediashare_unavailable");
        return;
    }
    if (eventStreams_.size() + chatEventStreams_.size() +
            mediaShareEventStreams_.size() + throwablesEventStreams_.size() >=
        kMaximumEventStreams) {
        respondJson(socket, 503, {
            {"success", false},
            {"reason", "too_many_mediashare_event_streams"}
        });
        return;
    }

    mediaShareEventStreams_.insert(socket);
    socket->write(
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: text/event-stream; charset=utf-8\r\n"
        "Cache-Control: no-cache, no-transform\r\n"
        "Connection: keep-alive\r\n"
        "X-Accel-Buffering: no\r\n"
        "X-Content-Type-Options: nosniff\r\n\r\n");
    socket->flush();
    sendSse(socket, "mediashare-init", mediaShareEngine_->publicState());
}

void LocalCompatibilityServer::serveConfig(
    QTcpSocket *socket,
    const QByteArray &body,
    bool readOnly,
    bool headOnly)
{
    if (!settingsStore_ || !settings_) {
        respondJson(socket, 503, {
            {"success", false},
            {"reason", "settings_unavailable"}
        }, headOnly);
        return;
    }

    const bool secureStorageAvailable =
        credentialStore_ && credentialStore_->isAvailable();
    const auto publicConfig = [this, secureStorageAvailable] {
        const QString maskedCredential = QStringLiteral("••••••••");
        const bool geminiKeySet = secureStorageAvailable &&
            credentialStore_->read(CredentialId::GeminiApiKey).has_value();
        const bool deepgramKeySet = secureStorageAvailable &&
            credentialStore_->read(CredentialId::DeepgramApiKey).has_value();
        const bool tiktokKeySet = secureStorageAvailable &&
            credentialStore_->read(CredentialId::TikTokApiKey).has_value();
        return QVariantMap{
            {"secureStorageAvailable", secureStorageAvailable},
            {"geminiKey", geminiKeySet ? maskedCredential : ""},
            {"geminiApiKey", geminiKeySet ? maskedCredential : ""},
            {"geminiKeySet", geminiKeySet},
            {"geminiMasked", geminiKeySet ? maskedCredential : ""},
            {"deepgramApiKey", deepgramKeySet ? maskedCredential : ""},
            {"deepgramApiKeySet", deepgramKeySet},
            {"tiktokApiKey", tiktokKeySet ? maskedCredential : ""},
            {"tiktokApiKeySet", tiktokKeySet},
            {"ytChannelLiveId", settings_->ytChannelLiveId},
            {"ytChannelLiveOwner", settings_->ytChannelLiveOwner},
            {"channelId", settings_->ytChannelLiveId},
            {"ytChannelId", settings_->ytChannelLiveId},
            {"ytTargetGoal", QString::number(settings_->ytTargetGoal)},
            {"tiktokUsername", settings_->tiktokUsername},
            {"model", settings_->geminiModel},
            {"geminiModel", settings_->geminiModel},
            {"aiChatResponsesEnabled", settings_->aiChatResponsesEnabled},
            {"geminiTtsVoice", settings_->geminiTtsVoice},
            {"voiceSpeed", settings_->voiceSpeed}
        };
    };

    if (readOnly) {
        try {
            respondJson(socket, 200, publicConfig(), headOnly);
        } catch (const std::exception &) {
            reject(socket, 503, "secure_storage_read_failed");
        }
        return;
    }

    const QJsonDocument document = QJsonDocument::fromJson(body);
    if (!document.isObject()) {
        reject(socket, 400, "invalid_json");
        return;
    }
    const QJsonObject input = document.object();
    const QStringList allowedKeys = {
        "tiktokUsername", "tiktokUser",
        "ytChannelLiveId", "channelId", "ytChannelId",
        "ytChannelLiveOwner", "ytOwnerId", "ytTargetGoal",
        "aiChatResponsesEnabled", "model", "geminiModel",
        "geminiTtsVoice", "voiceSpeed",
        "geminiApiKey", "geminiKey", "deepgramApiKey", "tiktokApiKey",
        "clearDeepgramApiKey"
    };
    for (const QString &key : input.keys()) {
        if (!allowedKeys.contains(key)) {
            reject(socket, 400, "unsupported_config_field");
            return;
        }
    }

    QVector<CredentialChange> credentialChanges;
    const auto isMaskedCredential = [](const QString &value) {
        return value.contains(QStringLiteral("••••")) ||
            value == QStringLiteral("...") ||
            value == QStringLiteral("Terpasang");
    };
    const auto collectCredential = [&input, &credentialChanges, &isMaskedCredential](
        const QStringList &keys,
        CredentialId id) {
        bool found = false;
        QString selected;
        for (const QString &key : keys) {
            const QJsonValue value = input.value(key);
            if (value.isUndefined()) {
                continue;
            }
            if (!value.isString()) {
                return false;
            }
            const QString candidate = value.toString().trimmed();
            if (found && selected != candidate) {
                return false;
            }
            selected = candidate;
            found = true;
        }
        for (const QChar character : selected) {
            if (character.isNull() || character.category() == QChar::Other_Control) {
                return false;
            }
        }
        if (!found || selected.isEmpty() ||
            isMaskedCredential(selected)) {
            return true;
        }
        if (selected.toUtf8().size() > CredentialStore::MaximumCredentialBytes) {
            return false;
        }
        credentialChanges.push_back({id, selected});
        return true;
    };
    if (!collectCredential(
            {"geminiApiKey", "geminiKey"}, CredentialId::GeminiApiKey) ||
        !collectCredential(
            {"deepgramApiKey"}, CredentialId::DeepgramApiKey) ||
        !collectCredential(
            {"tiktokApiKey"}, CredentialId::TikTokApiKey)) {
        reject(socket, 400, "invalid_or_conflicting_credential_field");
        return;
    }

    const QJsonValue clearDeepgram = input.value("clearDeepgramApiKey");
    if (!clearDeepgram.isUndefined() && !clearDeepgram.isBool()) {
        reject(socket, 400, "invalid_credential_field");
        return;
    }
    if (clearDeepgram.toBool()) {
        for (const CredentialChange &change : credentialChanges) {
            if (change.id == CredentialId::DeepgramApiKey) {
                reject(socket, 400, "conflicting_credential_update");
                return;
            }
        }
        credentialChanges.push_back({CredentialId::DeepgramApiKey, std::nullopt});
    }
    if (!credentialChanges.isEmpty() &&
        (!credentialStore_ || !credentialStore_->isAvailable())) {
        reject(socket, 503, "secure_storage_unavailable");
        return;
    }

    AppSettings updated = *settings_;
    const auto updateString = [&input](const QStringList &keys, QString &target) {
        bool found = false;
        QString selected;
        for (const QString &key : keys) {
            const QJsonValue value = input.value(key);
            if (value.isUndefined()) {
                continue;
            }
            if (!value.isString()) {
                return false;
            }
            const QString candidate = value.toString().trimmed();
            if (found && selected != candidate) {
                return false;
            }
            selected = candidate;
            found = true;
        }
        if (found) {
            target = selected;
        }
        return true;
    };

    if (!updateString({"tiktokUsername", "tiktokUser"}, updated.tiktokUsername) ||
        !updateString({"ytChannelLiveId", "channelId", "ytChannelId"},
                      updated.ytChannelLiveId) ||
        !updateString({"ytChannelLiveOwner", "ytOwnerId"},
                      updated.ytChannelLiveOwner) ||
        !updateString({"model", "geminiModel"}, updated.geminiModel) ||
        !updateString({"geminiTtsVoice"}, updated.geminiTtsVoice) ||
        !updateString({"voiceSpeed"}, updated.voiceSpeed)) {
        reject(socket, 400, "invalid_or_conflicting_config_field");
        return;
    }

    const QJsonValue goalValue = input.value("ytTargetGoal");
    if (!goalValue.isUndefined()) {
        bool validGoal = false;
        int goal = 0;
        if (goalValue.isString()) {
            goal = goalValue.toString().toInt(&validGoal);
        } else if (goalValue.isDouble()) {
            const double number = goalValue.toDouble();
            validGoal = std::isfinite(number) &&
                number >= 0 &&
                number <= std::numeric_limits<int>::max() &&
                std::floor(number) == number;
            if (validGoal) {
                goal = static_cast<int>(number);
            }
        }
        if (!validGoal) {
            reject(socket, 400, "invalid_yt_target_goal");
            return;
        }
        updated.ytTargetGoal = goal;
    }

    const QJsonValue aiEnabled = input.value("aiChatResponsesEnabled");
    if (!aiEnabled.isUndefined() && !aiEnabled.isBool()) {
        reject(socket, 400, "invalid_ai_chat_setting");
        return;
    }
    if (aiEnabled.isBool()) {
        updated.aiChatResponsesEnabled = aiEnabled.toBool();
    }

    try {
        settingsStore_->validate(updated);
    } catch (const std::exception &) {
        reject(socket, 400, "invalid_config");
        return;
    }

    QVector<CredentialChange> previousCredentials;
    if (!credentialChanges.isEmpty()) {
        try {
            previousCredentials = credentialStore_->applyChanges(credentialChanges);
        } catch (const std::exception &) {
            reject(socket, 503, "secure_storage_write_failed");
            return;
        }
    }

    try {
        settingsStore_->save(updated);
    } catch (const std::exception &) {
        if (!previousCredentials.isEmpty()) {
            try {
                credentialStore_->applyChanges(previousCredentials);
            } catch (const std::exception &) {
                reject(socket, 500, "credential_rollback_failed");
                return;
            }
        }
        reject(socket, 500, "settings_save_failed");
        return;
    }

    *settings_ = updated;
    botChatResponder_.setEnabled(updated.aiChatResponsesEnabled);
    if (settingsUpdated_) {
        settingsUpdated_(updated);
    }
    try {
        respondJson(socket, 200, {
            {"success", true},
            {"accountSynced", false},
            {"message", "Pengaturan tersimpan lokal; credential disimpan OS-backed."},
            {"config", publicConfig()}
        });
    } catch (const std::exception &) {
        reject(socket, 503, "secure_storage_read_failed");
    }
}

void LocalCompatibilityServer::openEventStream(QTcpSocket *socket, const QUrl &url)
{
    const QStringList topics = QUrlQuery(url).queryItemValue("topics").split(
        QLatin1Char(','), Qt::SkipEmptyParts);
    if (!topics.contains("overlay")) {
        respondJson(socket, 400, {
            {"success", false},
            {"reason", "overlay_topic_required"}
        });
        return;
    }
    if (eventStreams_.size() + chatEventStreams_.size() +
            mediaShareEventStreams_.size() + throwablesEventStreams_.size() >=
        kMaximumEventStreams) {
        respondJson(socket, 503, {
            {"success", false},
            {"reason", "too_many_event_streams"}
        });
        return;
    }

    QVariantMap state;
    try {
        state = currentOverlayState();
    } catch (const std::exception &) {
        reject(socket, 503, "labirin_history_unavailable");
        return;
    }

    eventStreams_.insert(socket);
    socket->write(
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: text/event-stream; charset=utf-8\r\n"
        "Cache-Control: no-cache, no-store\r\n"
        "Connection: keep-alive\r\n"
        "X-Content-Type-Options: nosniff\r\n\r\n");
    socket->flush();

    sendSse(socket, "monitor.snapshot", {
        {"event", "monitor.snapshot"},
        {"data", QVariantMap{{"overlay", state}}},
        {"seq", static_cast<qint64>(++eventSequence_)}
    });
}

QVariantMap LocalCompatibilityServer::currentOverlayState() const
{
    QVariantMap state;
    if (siapaEngine_ && siapaEngine_->isActive()) {
        state = siapaEngine_->publicState();
        state.insert("mode", QStringLiteral("siapa"));
    } else if (votingEngine_ &&
               (votingEngine_->isActive() || votingEngine_->isShowingFinalResult())) {
        state = votingEngine_->publicState();
    } else if (quizEngine_ && quizEngine_->hasVisibleState()) {
        state = quizEngine_->publicState();
    } else if (ttsEngine_.hasVisibleState()) {
        state = ttsEngine_.overlayState();
    } else {
        state = gameEngine_.publicState();
        if (historyStore_) {
            state.insert("allTimeLeaderboard", historyStore_->leaderboard(10));
        }
    }
    if (mediaShareEngine_) {
        state.insert("mediaShare", mediaShareEngine_->publicState());
    }
    if (throwablesEngine_) {
        state.insert("throwables", throwablesEngine_->publicState());
    }
    return state;
}

void LocalCompatibilityServer::publishOverlayState()
{
    if (eventStreams_.isEmpty()) {
        return;
    }

    QVariantMap state;
    try {
        state = currentOverlayState();
    } catch (const std::exception &) {
        const auto clients = eventStreams_.values();
        eventStreams_.clear();
        for (QTcpSocket *socket : clients) {
            if (socket && socket->state() == QAbstractSocket::ConnectedState) {
                sendSse(socket, "monitor.error", {
                    {"event", "monitor.error"},
                    {"data", QVariantMap{{"reason", "labirin_history_unavailable"}}},
                    {"seq", static_cast<qint64>(++eventSequence_)}
                });
                socket->disconnectFromHost();
            }
        }
        return;
    }

    const QVariantMap packet = {
        {"event", "monitor.overlay"},
        {"data", state},
        {"seq", static_cast<qint64>(++eventSequence_)}
    };
    const auto clients = eventStreams_.values();
    for (QTcpSocket *socket : clients) {
        if (!socket || socket->state() != QAbstractSocket::ConnectedState) {
            eventStreams_.remove(socket);
            continue;
        }
        if (socket->bytesToWrite() > kMaximumQueuedSseBytes) {
            socket->disconnectFromHost();
            continue;
        }
        sendSse(socket, "monitor.overlay", packet);
    }
}

void LocalCompatibilityServer::sendHeartbeat()
{
    QSet<QTcpSocket *> activeStreams = eventStreams_;
    activeStreams.unite(chatEventStreams_);
    activeStreams.unite(mediaShareEventStreams_);
    activeStreams.unite(throwablesEventStreams_);
    const auto clients = activeStreams.values();
    for (QTcpSocket *socket : clients) {
        if (socket && socket->state() == QAbstractSocket::ConnectedState) {
            socket->write(": keep-alive\n\n");
        } else {
            eventStreams_.remove(socket);
            chatEventStreams_.remove(socket);
            mediaShareEventStreams_.remove(socket);
            throwablesEventStreams_.remove(socket);
        }
    }
}

void LocalCompatibilityServer::sendSse(
    QTcpSocket *socket,
    const QByteArray &eventName,
    const QVariantMap &packet)
{
    const QByteArray json = QJsonDocument::fromVariant(QVariant(packet))
        .toJson(QJsonDocument::Compact);
    socket->write("event: " + eventName + "\ndata: " + json + "\n\n");
    socket->flush();
}

void LocalCompatibilityServer::respond(
    QTcpSocket *socket,
    int statusCode,
    const QByteArray &contentType,
    const QByteArray &body,
    bool headOnly)
{
    if (!socket || socket->state() != QAbstractSocket::ConnectedState) {
        return;
    }

    QByteArray response = "HTTP/1.1 " + QByteArray::number(statusCode) + " " +
        reasonPhrase(statusCode) + "\r\n";
    response += "Content-Type: " + contentType + "\r\n";
    response += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    response += "Cache-Control: no-store\r\n";
    response += "X-Content-Type-Options: nosniff\r\n";
    response += "Connection: close\r\n\r\n";
    if (!headOnly) {
        response += body;
    }
    socket->write(response);
    socket->disconnectFromHost();
}

void LocalCompatibilityServer::respondJson(
    QTcpSocket *socket,
    int statusCode,
    const QVariantMap &payload,
    bool headOnly)
{
    const QByteArray body = QJsonDocument::fromVariant(QVariant(payload))
        .toJson(QJsonDocument::Compact);
    respond(socket, statusCode, "application/json; charset=utf-8", body, headOnly);
}

void LocalCompatibilityServer::reject(
    QTcpSocket *socket,
    int statusCode,
    const QString &reason)
{
    respondJson(socket, statusCode, {
        {"success", false},
        {"reason", reason}
    });
}

} // namespace jule
