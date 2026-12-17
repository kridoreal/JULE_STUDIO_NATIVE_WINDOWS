#pragma once

#include <QObject>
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
    TtsOperation stop();
    TtsOperation pause();
    TtsOperation resume();
    TtsOperation nextRound();
    TtsAnswerResult processChatAnswer(
        const QString &username,
        const QString &message);

    bool isActive() const;
    QVariantMap publicState() const;
    QVariantMap overlayState() const;

signals:
    void stateChanged();

private slots:
    void onTick();

private:
    void beginRound();
    QString normalizedAnswer(const QString &value) const;
    QVariantList selectWords(const QString &theme) const;
    static QString canonicalTheme(const QString &theme);

    bool active_ = false;
    bool paused_ = false;
    QString status_ = "idle";
    QString theme_;
    int round_ = 0;
    int secondsRemaining_ = 0;
    QVariantList answers_;
    QVariantList leaderboard_;
    QHash<QString, int> leaderboardScores_;
    QHash<QString, int> leaderboardSolved_;
    QVariantMap lastWinner_;
    QTimer timer_;
};

} // namespace jule::games
