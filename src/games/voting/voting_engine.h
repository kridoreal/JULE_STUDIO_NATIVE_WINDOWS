#pragma once

#include <QObject>
#include <QStringList>
#include <QHash>
#include <QTimer>
#include <QVariantMap>

namespace jule::games {

struct VotingResult
{
    bool success = false;
    QString message;
    QStringList options;
    QStringList winners;
    int totalVotes = 0;
};

class VotingEngine final : public QObject
{
    Q_OBJECT

public:
    explicit VotingEngine(QObject *parent = nullptr);

    VotingResult start(const QString &rawOptions);
    bool castVote(
        const QString &userName,
        const QString &message,
        const QVariantMap &identity = {});
    VotingResult stop();
    void dismissFinalResult();

    bool isActive() const;
    bool isShowingFinalResult() const;
    QVariantMap publicState() const;
    QString sessionId() const;

signals:
    void stateChanged();
    void pointReward(const QVariantMap &reward);

private:
    void publishState();
    void clearFinalResult();

    bool active_ = false;
    bool showingFinalResult_ = false;
    QStringList options_;
    QStringList winners_;
    QHash<QString, int> votes_;
    QString sessionId_;
    QTimer resetTimer_;
};

} // namespace jule::games
