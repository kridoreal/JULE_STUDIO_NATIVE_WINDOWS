#pragma once

#include "credential_store.h"
#include "games/labirin/labirin_game_engine.h"
#include "games/labirin/labirin_history_store.h"
#include "games/mediashare/media_share_engine.h"
#include "games/quiz/quiz_engine.h"
#include "games/quiz/quiz_question_generator.h"
#include "games/siapa/siapa_engine.h"
#include "games/siapa/siapa_history_store.h"
#include "games/interaction_war/interaction_war_store.h"
#include "games/story/story_store.h"
#include "games/throwables/throwables_engine.h"
#include "games/voting/voting_engine.h"
#include "hosted_api_configuration.h"
#include "hosted_cloud_client.h"
#include "server/local_compatibility_server.h"
#include "settings_store.h"

#include <QMainWindow>
#include <QString>
#include <QStringList>

class QCheckBox;
class QComboBox;
class QCloseEvent;
class QLabel;
class QListWidget;
class QLineEdit;
class QNetworkAccessManager;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QSystemTrayIcon;
class QWidget;

namespace jule {

class MainWindow final : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QString appDataDirectory, QWidget *parent = nullptr);

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void setupTrayIcon();
    void showFromTray();
    QWidget *createPage(
        const QString &title,
        const QString &description,
        const QStringList &details,
        bool readyPage = false);
    QWidget *createSettingsPage();
    QWidget *createLivePage();
    QWidget *createTtsPage();
    QWidget *createSingerPage();
    QWidget *createGamesPage();
    QWidget *createSiapaPage();
    QWidget *createQuizPage();
    QWidget *createVotingPage();
    QWidget *createMediaSharePage();
    QWidget *createThrowablesPage();
    void applySettings(const AppSettings &settings);
    void saveSettings();
    void refreshCredentialStatus();
    void refreshLabirinGame();
    void refreshLabirinHistory();
    void refreshSiapaPage();
    void refreshQuizPage();
    void refreshVotingPage();
    void refreshMediaSharePage();
    void refreshThrowablesPage();
    void joinLabirinPlayer();
    void moveLabirinPlayer();

    QString appDataDirectory_;
    SettingsStore settingsStore_;
    CredentialStore credentialStore_;
    HostedApiConfiguration hostedApiConfiguration_;
    AppSettings settings_;
    labirin::LabirinHistoryStore labirinHistoryStore_;
    games::SiapaHistoryStore siapaHistoryStore_;
    games::InteractionWarStore interactionWarStore_;
    games::StoryStore storyStore_;
    labirin::LabirinGameEngine labirinGame_;
    games::SiapaEngine siapaEngine_;
    games::QuizEngine quizEngine_;
    games::QuizQuestionGenerator quizQuestionGenerator_;
    games::VotingEngine votingEngine_;
    games::MediaShareEngine mediaShareEngine_;
    games::ThrowablesEngine throwablesEngine_;
    LocalCompatibilityServer localServer_;
    QListWidget *navigation_ = nullptr;
    QStackedWidget *pages_ = nullptr;
    QLabel *overlayUrlStatus_ = nullptr;
    QSystemTrayIcon *trayIcon_ = nullptr;
    bool closeToTrayNoticeShown_ = false;
    QLineEdit *tiktokUsername_ = nullptr;
    QLineEdit *ytChannelLiveId_ = nullptr;
    QLineEdit *ytChannelLiveOwner_ = nullptr;
    QSpinBox *ytTargetGoal_ = nullptr;
    QLineEdit *geminiApiKey_ = nullptr;
    QCheckBox *clearGeminiApiKey_ = nullptr;
    QLineEdit *deepgramApiKey_ = nullptr;
    QCheckBox *clearDeepgramApiKey_ = nullptr;
    QLineEdit *tiktokApiKey_ = nullptr;
    QCheckBox *clearTiktokApiKey_ = nullptr;
    QLineEdit *cloudUsername_ = nullptr;
    QLineEdit *cloudPassword_ = nullptr;
    QLineEdit *cloudCurrentPassword_ = nullptr;
    QLineEdit *cloudNewPassword_ = nullptr;
    QPlainTextEdit *cloudLeaderboard_ = nullptr;
    QLabel *credentialStatus_ = nullptr;
    QLabel *cloudAuthStatus_ = nullptr;
    QCheckBox *aiChatResponsesEnabled_ = nullptr;
    QComboBox *geminiModel_ = nullptr;
    QComboBox *geminiTtsVoice_ = nullptr;
    QComboBox *voiceSpeed_ = nullptr;
    QLabel *settingsStatus_ = nullptr;
    QLabel *labirinStatus_ = nullptr;
    QLabel *siapaStatus_ = nullptr;
    QLabel *quizStatus_ = nullptr;
    QLabel *votingStatus_ = nullptr;
    QLabel *mediaShareStatus_ = nullptr;
    QLabel *throwablesStatus_ = nullptr;
    QLabel *throwablesPlatformsStatus_ = nullptr;
    QLineEdit *votingOptions_ = nullptr;
    QLineEdit *mediaShareUrl_ = nullptr;
    QLineEdit *mediaShareUsername_ = nullptr;
    QLineEdit *mediaShareMessage_ = nullptr;
    QLineEdit *mediaShareRemoveId_ = nullptr;
    QLineEdit *siapaChatUser_ = nullptr;
    QLineEdit *siapaChatMessage_ = nullptr;
    QSpinBox *siapaLobbyDuration_ = nullptr;
    QPlainTextEdit *siapaPreview_ = nullptr;
    QLineEdit *quizChatUser_ = nullptr;
    QLineEdit *quizChatMessage_ = nullptr;
    QLineEdit *quizTopic_ = nullptr;
    QPlainTextEdit *votingPreview_ = nullptr;
    QPlainTextEdit *mediaSharePreview_ = nullptr;
    QPlainTextEdit *throwablesEditor_ = nullptr;
    QPlainTextEdit *throwablesSettingsEditor_ = nullptr;
    QPlainTextEdit *throwablesPositionEditor_ = nullptr;
    QPlainTextEdit *throwablesHistory_ = nullptr;
    QListWidget *throwablesItems_ = nullptr;
    QListWidget *throwablesPositions_ = nullptr;
    QListWidget *throwablesActivePlayers_ = nullptr;
    QPlainTextEdit *quizQuestions_ = nullptr;
    QPlainTextEdit *quizPreview_ = nullptr;
    QLineEdit *labirinUsername_ = nullptr;
    QLineEdit *labirinDirection_ = nullptr;
    QPlainTextEdit *labirinBoard_ = nullptr;
    QPlainTextEdit *labirinLeaderboard_ = nullptr;
    QPlainTextEdit *labirinEvents_ = nullptr;
    QPushButton *labirinStartButton_ = nullptr;
    QPushButton *labirinStopButton_ = nullptr;
    QPushButton *labirinJoinButton_ = nullptr;
    QPushButton *labirinMoveButton_ = nullptr;
    QPushButton *quizStartButton_ = nullptr;
    QPushButton *quizStopButton_ = nullptr;
    QPushButton *quizSendChatButton_ = nullptr;
    QPushButton *quizGenerateButton_ = nullptr;
    QPushButton *votingStartButton_ = nullptr;
    QPushButton *votingStopButton_ = nullptr;
    QPushButton *mediaShareSubmitButton_ = nullptr;
    QPushButton *mediaShareNextButton_ = nullptr;
    QPushButton *mediaSharePauseButton_ = nullptr;
    QPushButton *mediaShareResumeButton_ = nullptr;
    QPushButton *mediaShareSkipButton_ = nullptr;
    QPushButton *mediaShareStopButton_ = nullptr;
    QPushButton *mediaShareClearButton_ = nullptr;
    QPushButton *mediaShareRemoveButton_ = nullptr;
    QPushButton *siapaStartButton_ = nullptr;
    QPushButton *siapaStopButton_ = nullptr;
    QPushButton *siapaSendChatButton_ = nullptr;
    QPushButton *cloudLoginButton_ = nullptr;
    QPushButton *cloudLogoutButton_ = nullptr;
    QPushButton *cloudChangePasswordButton_ = nullptr;
    QPushButton *cloudLeaderboardButton_ = nullptr;
    QNetworkAccessManager *networkAccessManager_ = nullptr;
    HostedCloudClient *hostedCloudClient_ = nullptr;
    QSpinBox *mediaShareDuration_ = nullptr;
};

} // namespace jule
