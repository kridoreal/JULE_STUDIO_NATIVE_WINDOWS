#pragma once

#include <QHash>
#include <QByteArray>
#include <QNetworkAccessManager>
#include <QObject>
#include <QNetworkReply>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

namespace jule::games {

struct TtsOperation
{
    bool success = false;
    QString reason;
    QString message;
};

struct TtsAnswerResult
{
    bool correct = false;
    QString username;
    QString answer;
    int points = 0;
    QString wordId;
    QString theme;
    int round = 0;
    QString sessionId;
};

class TtsEngine final : public QObject
{
    Q_OBJECT

public:
    explicit TtsEngine(QObject *parent = nullptr);

    TtsOperation start(const QString &theme = {});
    TtsOperation startThemeSession();
    void setGeminiCredentials(const QString &apiKey, const QString &model);
    TtsOperation configureSettings(const QVariantMap &settings);
    TtsOperation finishThemeCollection();
    TtsOperation finishThemeVoting();
    TtsOperation selectTheme(const QString &theme);
    bool suggestTheme(
        const QString &userId,
        const QString &username,
        const QString &platform,
        const QString &message);
    bool castThemeVote(const QString &userId, const QString &vote);
    TtsOperation stop();
    TtsOperation reset();
    TtsOperation pause();
    TtsOperation resume();
    TtsOperation nextRound();
    TtsOperation regenerateRound();
    TtsAnswerResult processChatAnswer(
        const QString &username,
        const QString &message);
    TtsAnswerResult prepareChatAnswer(
        const QString &username,
        const QString &message);
    bool commitChatAnswer(const TtsAnswerResult &answer);
    void cancelChatAnswer(const TtsAnswerResult &answer);
    static QVariantMap parseAiPuzzleResponse(
        const QByteArray &responseBody,
        const QStringList &excludedAnswers = {},
        int requiredWordCount = 5);

    bool isActive() const;
    bool hasVisibleState() const;
    QVariantMap settings() const;
    QVariantMap publicState() const;
    QVariantMap overlayState() const;

signals:
    void stateChanged();

private slots:
    void onTick();

private:
    bool beginRound();
    bool beginFallbackRound();
    bool installRound(
        const QVariantList &words,
        const QString &rack,
        const QString &source);
    bool requestAiPuzzle();
    void finishAiPuzzleRequest(QNetworkReply *reply, quint64 generationId);
    void cancelAiPuzzleRequest();
    QVariantList selectAiWords(const QVariantList &candidates) const;
    TtsOperation advanceRound();
    void completeSession();
    void beginThemeTransition(
        const QString &theme,
        const QStringList &winners,
        const QVariantMap &tally,
        const QString &source);
    QVariantMap themeTally() const;
    QString normalizedAnswer(const QString &value) const;
    QVariantList selectWords(const QString &theme) const;
    static QString canonicalTheme(const QString &theme);

    bool active_ = false;
    bool paused_ = false;
    QString pausedStatus_;
    QString status_ = "idle";
    QString sessionId_;
    QString theme_;
    QString themeSource_;
    QStringList themeOptions_;
    QStringList themeWinners_;
    QHash<QString, QVariantMap> suggestions_;
    QHash<QString, int> themeVotes_;
    QVariantMap themeTally_;
    int round_ = 0;
    int secondsRemaining_ = 0;
    bool roundExpired_ = false;
    QVariantMap settings_;
    QVariantList answers_;
    QHash<QString, TtsAnswerResult> pendingAnswers_;
    QSet<QString> usedAnswers_;
    QString sharedLetters_;
    QVariantMap grid_;
    QVariantList leaderboard_;
    QHash<QString, int> leaderboardScores_;
    QHash<QString, int> leaderboardSolved_;
    QVariantMap lastWinner_;
    QString geminiApiKey_;
    QString geminiModel_;
    QString roundWordSource_ = "bank";
    QString roundStatusMessage_;
    quint64 roundGenerationId_ = 0;
    QNetworkAccessManager networkAccessManager_;
    QNetworkReply *roundGenerationReply_ = nullptr;
    QTimer timer_;
    QTimer phaseTimer_;
    QTimer completionTimer_;
};

} // namespace jule::games
