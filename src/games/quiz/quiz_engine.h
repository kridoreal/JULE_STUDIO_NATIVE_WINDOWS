#pragma once

#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <QHash>
#include <QVector>

namespace jule::games {

struct QuizOperationResult
{
    bool success = false;
    QString message;
};

struct QuizAnswerResult
{
    bool correct = false;
    QString user;
    int points = 0;
    int rank = 0;
};

class QuizEngine final : public QObject
{
    Q_OBJECT

public:
    explicit QuizEngine(QObject *parent = nullptr);

    QuizOperationResult start(const QVariantList &questions);
    QuizAnswerResult checkAnswer(const QString &userName, const QString &message);
    QuizOperationResult stop();

    bool isActive() const;
    bool hasVisibleState() const;
    QVariantMap publicState() const;

signals:
    void stateChanged();

private:
    struct PlayerScore
    {
        QString key;
        QString name;
        int score = 0;
    };

    void nextQuestion();
    void finishQuestion();
    void finishGame();
    void reset();
    void publish(QVariantMap state);
    static QString normalize(const QString &text);
    static QString makeLetterClue(const QString &answer);

    bool active_ = false;
    bool showingFinalLeaderboard_ = false;
    int currentIndex_ = 0;
    int currentQuestionNo_ = 0;
    QString currentAnswer_;
    QString currentAnswerRaw_;
    QSet<QString> currentWinnerKeys_;
    QVariantList questions_;
    QVariantList winners_;
    QVector<PlayerScore> scores_;
    QHash<QString, qsizetype> scoreIndices_;
    QVariantMap publicState_;
    QTimer questionTimer_;
    QTimer gapTimer_;
    QTimer finishTimer_;
};

} // namespace jule::games
