#pragma once

#include <QHash>
#include <QObject>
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
};

class TtsEngine final : public QObject
{
    Q_OBJECT

public:
    explicit TtsEngine(QObject *parent = nullptr);

    TtsOperation start(const QString &theme = {});
    TtsOperation startThemeSession();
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
    QString status_ = "idle";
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
    QSet<QString> usedAnswers_;
    QString sharedLetters_;
    QVariantMap grid_;
    QVariantList leaderboard_;
    QHash<QString, int> leaderboardScores_;
    QHash<QString, int> leaderboardSolved_;
    QVariantMap lastWinner_;
    QTimer timer_;
    QTimer phaseTimer_;
    QTimer completionTimer_;
};

} // namespace jule::games
