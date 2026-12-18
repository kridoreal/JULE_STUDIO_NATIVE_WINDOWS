#include "voting_engine.h"

#include <QCryptographicHash>
#include <QRegularExpression>
#include <QUuid>
#include <QVector>

namespace jule::games {

VotingEngine::VotingEngine(QObject *parent)
    : QObject(parent)
{
    resetTimer_.setSingleShot(true);
    connect(&resetTimer_, &QTimer::timeout, this, [this] {
        if (active_ || !showingFinalResult_) {
            return;
        }
        clearFinalResult();
    });
}

VotingResult VotingEngine::start(const QString &rawOptions)
{
    QStringList options;
    for (const QString &rawOption : rawOptions.split(QLatin1Char(','))) {
        const QString option = rawOption.trimmed().toLower();
        if (!option.isEmpty()) {
            options.push_back(option);
        }
    }
    if (options.size() < 2) {
        return {false, QStringLiteral("Harus memasukkan minimal 2 opsi!")};
    }

    resetTimer_.stop();
    options_ = options;
    winners_.clear();
    votes_.clear();
    sessionId_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
    showingFinalResult_ = false;
    active_ = true;
    publishState();
    return {true, {}, options_};
}

bool VotingEngine::castVote(
    const QString &userName,
    const QString &message,
    const QVariantMap &identity)
{
    if (!active_ || userName.trimmed().isEmpty()) {
        return false;
    }

    const QString input = message.trimmed().toLower();
    if (input.isEmpty()) {
        return false;
    }

    int matchedIndex = -1;
    for (qsizetype index = 0; index < options_.size(); ++index) {
        const QString &option = options_.at(index);
        if (option == input) {
            matchedIndex = static_cast<int>(index);
            break;
        }

        const QRegularExpression expression(
            QStringLiteral("\\b%1\\b").arg(QRegularExpression::escape(option)));
        if (expression.match(input).hasMatch()) {
            matchedIndex = static_cast<int>(index);
            break;
        }
    }
    if (matchedIndex < 0) {
        return false;
    }

    const QString platform = identity.value("platform").toString().trimmed().toLower();
    const QString platformUserId =
        identity.value("platformUserId").toString().trimmed();
    const QString voterKey = !platform.isEmpty() && !platformUserId.isEmpty()
        ? platform + QLatin1Char(':') + platformUserId.toCaseFolded()
        : userName.trimmed().toCaseFolded();
    const bool firstVote = !votes_.contains(voterKey);
    votes_.insert(voterKey, matchedIndex);
    publishState();
    if (firstVote && !platform.isEmpty() && !platformUserId.isEmpty() &&
        !identity.value("username").toString().trimmed().isEmpty()) {
        const QByteArray idempotencyMaterial = QStringList{
            sessionId_, platform, platformUserId
        }.join(QLatin1Char('\n')).toUtf8();
        const QString idempotencyKey =
            QStringLiteral("native:vote:%1").arg(QString::fromLatin1(
                QCryptographicHash::hash(
                    idempotencyMaterial, QCryptographicHash::Sha256).toHex()));
        emit pointReward({
            {"identity", identity},
            {"amount", 2},
            {"source", "vote"},
            {"description", QStringLiteral("Partisipasi voting \"%1\"")
                                .arg(options_.at(matchedIndex))},
            {"eventId", idempotencyKey},
            {"idempotencyKey", idempotencyKey}
        });
    }
    return true;
}

VotingResult VotingEngine::stop()
{
    if (!active_) {
        return {false, QStringLiteral("Voting tidak sedang berjalan.")};
    }

    active_ = false;
    QVector<int> tally(options_.size(), 0);
    for (const int voteIndex : votes_) {
        ++tally[voteIndex];
    }

    winners_.clear();
    int maximumVotes = 0;
    for (qsizetype index = 0; index < options_.size(); ++index) {
        const int count = tally.at(index);
        if (count > maximumVotes) {
            maximumVotes = count;
            winners_ = {options_.at(index)};
        } else if (count > 0 && count == maximumVotes) {
            winners_.push_back(options_.at(index));
        }
    }

    showingFinalResult_ = true;
    publishState();
    resetTimer_.start(10000);

    const int totalVotes = votes_.size();
    QString message;
    if (totalVotes == 0) {
        message = QStringLiteral("Voting dihentikan. Tidak ada suara yang masuk.");
    } else {
        message = QStringLiteral("Voting selesai dengan total %1 suara. ").arg(totalVotes);
        if (winners_.size() == 1) {
            message += QStringLiteral("Pemenangnya adalah %1!").arg(winners_.first());
        } else {
            message += QStringLiteral("Hasilnya seri antara %1!")
                .arg(winners_.join(QStringLiteral(" dan ")));
        }
    }
    return {true, message, options_, winners_, totalVotes};
}

void VotingEngine::dismissFinalResult()
{
    if (showingFinalResult_) {
        clearFinalResult();
    }
}

bool VotingEngine::isActive() const
{
    return active_;
}

bool VotingEngine::isShowingFinalResult() const
{
    return showingFinalResult_;
}

QString VotingEngine::sessionId() const
{
    return sessionId_;
}

QVariantMap VotingEngine::publicState() const
{
    QVariantMap tally;
    for (qsizetype index = 0; index < options_.size(); ++index) {
        int count = 0;
        for (const int voteIndex : votes_) {
            if (voteIndex == index) {
                ++count;
            }
        }
        tally.insert(options_.at(index), count);
    }

    return {
        {"mode", active_ || showingFinalResult_
             ? QStringLiteral("voting")
             : QStringLiteral("dashboard")},
        {"title", QStringLiteral("VOTING LIVE")},
        {"options", options_},
        {"tally", tally},
        {"winners", winners_}
    };
}

void VotingEngine::publishState()
{
    emit stateChanged();
}

void VotingEngine::clearFinalResult()
{
    resetTimer_.stop();
    options_.clear();
    winners_.clear();
    votes_.clear();
    showingFinalResult_ = false;
    publishState();
}

} // namespace jule::games
