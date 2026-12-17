#pragma once

#include "credential_store.h"
#include "games/labirin/labirin_game_engine.h"
#include "games/labirin/labirin_history_store.h"
#include "games/mediashare/media_share_engine.h"
#include "games/quiz/quiz_engine.h"
#include "games/siapa/siapa_engine.h"
#include "games/throwables/throwables_engine.h"
#include "games/voting/voting_engine.h"
#include "settings_store.h"
#include "windows_sapi_tts.h"
#include "live_bridge_manager.h"
#include "speech_transcription_manager.h"
#include "games/tts/tts_engine.h"
#include "games/warzone/warzone_engine.h"
#include "games/interaction_war/interaction_war_engine.h"
#include "games/story/story_engine.h"
#include "games/singer/singer_engine.h"
#include "games/singer/singer_audio_player.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QTcpServer>
#include <QTimer>
#include <QVector>

#include <functional>

class QTcpSocket;
class QUrl;

namespace jule {

class HostedCloudClient;

class LocalCompatibilityServer final : public QObject
{
public:
    LocalCompatibilityServer(
        labirin::LabirinGameEngine &gameEngine,
        QString overlayRoot,
        labirin::LabirinHistoryStore *historyStore = nullptr,
        SettingsStore *settingsStore = nullptr,
        AppSettings *settings = nullptr,
        std::function<void(const AppSettings &)> settingsUpdated = {},
        QObject *parent = nullptr);
    ~LocalCompatibilityServer() override;

    bool listen(quint16 port = 0);
    void close();
    bool isListening() const;
    quint16 port() const;
    QString errorString() const;
    void setCredentialStore(CredentialStore *credentialStore);
    void setSiapaEngine(games::SiapaEngine *siapaEngine);
    void setQuizEngine(games::QuizEngine *quizEngine);
    void setVotingEngine(games::VotingEngine *votingEngine);
    void setMediaShareEngine(games::MediaShareEngine *mediaShareEngine);
    void setThrowablesEngine(games::ThrowablesEngine *throwablesEngine);
    void setHostedCloudClient(HostedCloudClient *hostedCloudClient);

private:
    struct HttpRequest
    {
        QByteArray method;
        QByteArray target;
        QByteArray version;
        QHash<QByteArray, QByteArray> headers;
        QByteArray body;
    };

    void acceptConnections();
    void receiveRequest(QTcpSocket *socket);
    void dispatch(QTcpSocket *socket, const HttpRequest &request);
    bool parseRequest(const QByteArray &buffer, HttpRequest &request, int &requiredBytes);
    bool validateHost(const HttpRequest &request) const;
    bool validateOrigin(const HttpRequest &request) const;
    void serveStaticFile(QTcpSocket *socket, const HttpRequest &request, const QString &path);
    void serveConfig(
        QTcpSocket *socket,
        const QByteArray &body,
        bool readOnly,
        bool headOnly = false);
    void serveChatSimulation(
        QTcpSocket *socket,
        const QByteArray &body,
        bool botRoute = false);
    void serveLiveState(
        QTcpSocket *socket,
        bool headOnly);
    void applyLabirinPointReward(const QVariantMap &reward);
    void applyLabirinPointRewardsBatch(const QVariantList &rewards);
    void applySiapaPointReward(const QVariantMap &reward);
    void applySiapaPointRewardsBatch(const QVariantList &rewards);
    void applyTtsPointReward(
        const QVariantMap &identity,
        const games::TtsAnswerResult &answer,
        const QString &eventId);
    void serveLabirinAction(QTcpSocket *socket, const QByteArray &body);
    void serveSiapaAction(QTcpSocket *socket, const QByteArray &body);
    void serveQuizAction(QTcpSocket *socket, const QByteArray &body);
    void serveVotingAction(QTcpSocket *socket, const QByteArray &body);
    void serveMediaShareSubmit(QTcpSocket *socket, const QByteArray &body);
    void serveMediaShareControl(QTcpSocket *socket, const QString &action);
    void serveMediaShareRemove(QTcpSocket *socket, const QString &id);
    void openMediaShareEventStream(QTcpSocket *socket);
    void publishMediaShareState();
    void openThrowablesEventStream(QTcpSocket *socket);
    void publishThrowablesState();
    void publishThrowablesSettings(const QVariantMap &settings);
    void publishThrowablesEvent(const QVariantMap &event);
    void openChatEventStream(QTcpSocket *socket);
    QVariantList recentChatMessages(int limit) const;
    void publishChatEvent(const QByteArray &eventName, const QVariantMap &payload);
    void openEventStream(QTcpSocket *socket, const QUrl &url);
    QVariantMap currentOverlayState() const;
    void publishOverlayState();
    void sendHeartbeat();
    void sendSse(QTcpSocket *socket, const QByteArray &eventName, const QVariantMap &packet);
    void respond(
        QTcpSocket *socket,
        int statusCode,
        const QByteArray &contentType,
        const QByteArray &body,
        bool headOnly = false);
    void respondJson(
        QTcpSocket *socket,
        int statusCode,
        const QVariantMap &payload,
        bool headOnly = false);
    void reject(QTcpSocket *socket, int statusCode, const QString &reason);

    labirin::LabirinGameEngine &gameEngine_;
    games::SiapaEngine *siapaEngine_ = nullptr;
    games::QuizEngine *quizEngine_ = nullptr;
    games::VotingEngine *votingEngine_ = nullptr;
    games::MediaShareEngine *mediaShareEngine_ = nullptr;
    games::ThrowablesEngine *throwablesEngine_ = nullptr;
    HostedCloudClient *hostedCloudClient_ = nullptr;
    WindowsSapiTts windowsSapiTts_;
    LiveBridgeManager liveBridgeManager_;
    SpeechTranscriptionManager speechTranscriptionManager_;
    games::TtsEngine ttsEngine_;
    games::WarzoneEngine warzoneEngine_;
    games::InteractionWarEngine interactionWarEngine_;
    games::StoryEngine storyEngine_;
    games::SingerEngine singerEngine_;
    games::SingerAudioPlayer singerAudioPlayer_;
    QMetaObject::Connection throwablesSettingsConnection_;
    labirin::LabirinHistoryStore *historyStore_ = nullptr;
    SettingsStore *settingsStore_ = nullptr;
    CredentialStore *credentialStore_ = nullptr;
    AppSettings *settings_ = nullptr;
    std::function<void(const AppSettings &)> settingsUpdated_;
    QString overlayRoot_;
    QTcpServer server_;
    QTimer heartbeatTimer_;
    QHash<QTcpSocket *, QByteArray> requestBuffers_;
    QSet<QTcpSocket *> eventStreams_;
    QSet<QTcpSocket *> chatEventStreams_;
    QSet<QTcpSocket *> mediaShareEventStreams_;
    QSet<QTcpSocket *> throwablesEventStreams_;
    QVector<QVariantMap> chatMessages_;
    quint64 eventSequence_ = 0;
    QString errorString_;
};

} // namespace jule
