#include "quiz_engine.h"

#include <QRandomGenerator>
#include <QRegularExpression>

#include <algorithm>
#include <utility>

namespace jule::games {
namespace {

constexpr int kQuestionDurationMs = 20000;
constexpr int kQuestionGapMs = 5000;
constexpr int kFinishDisplayMs = 25000;
constexpr int kMinimumAnswerLength = 2;
constexpr qsizetype kMaximumQuestions = 100;
constexpr qsizetype kMaximumClueLength = 500;
constexpr qsizetype kMaximumAnswerLength = 200;

QString firstString(const QVariantMap &question, const QStringList &keys)
{
    for (const QString &key : keys) {
        const QVariant value = question.value(key);
        if (value.isValid() && !value.isNull() && !value.toString().isEmpty()) {
            return value.toString();
        }
    }
    return {};
}

} // namespace

QuizEngine::QuizEngine(QObject *parent)
    : QObject(parent)
{
    questionTimer_.setSingleShot(true);
    gapTimer_.setSingleShot(true);
    finishTimer_.setSingleShot(true);
    connect(&questionTimer_, &QTimer::timeout, this, &QuizEngine::finishQuestion);
    connect(&gapTimer_, &QTimer::timeout, this, &QuizEngine::nextQuestion);
    connect(&finishTimer_, &QTimer::timeout, this, [this] {
        if (!active_ && showingFinalLeaderboard_) {
            reset();
            publish({
                {"mode", QStringLiteral("dashboard")},
                {"message", QStringLiteral("Game selesai. Menunggu aktivitas...")}
            });
        }
    });
}

QuizOperationResult QuizEngine::start(const QVariantList &questions)
{
    reset();
    QVariantList validQuestions;
    validQuestions.reserve(std::min(questions.size(), kMaximumQuestions));

    for (const QVariant &value : questions) {
        if (!value.canConvert<QVariantMap>()) {
            continue;
        }
        QVariantMap question = value.toMap();
        QString answer = firstString(question, {"answer", "jawaban", "correct"}).trimmed();
        const QString clue = firstString(
            question, {"clue", "question", "soal", "hint"}).trimmed();
        if (answer.size() > kMaximumAnswerLength ||
            normalize(answer).size() < kMinimumAnswerLength ||
            clue.size() > kMaximumClueLength) {
            continue;
        }
        if (validQuestions.size() == kMaximumQuestions) {
            break;
        }

        const int questionNo = question.value("no").toInt();
        question.insert("no", questionNo > 0 ? questionNo : validQuestions.size() + 1);
        question.insert("clue", clue.isEmpty() ? QStringLiteral("Tebak kata ini") : clue);
        question.insert("answer", answer);
        validQuestions.push_back(question);
    }

    if (validQuestions.isEmpty()) {
        publish({
            {"mode", QStringLiteral("dashboard")},
            {"message", QStringLiteral("Tidak ada soal valid. Menunggu aktivitas...")}
        });
        return {false, QStringLiteral("Tidak ada soal valid untuk dimulai.")};
    }

    questions_ = validQuestions;
    active_ = true;
    currentIndex_ = 0;
    nextQuestion();
    return {true, {}};
}

QuizAnswerResult QuizEngine::checkAnswer(
    const QString &userName,
    const QString &message)
{
    if (!active_ || userName.trimmed().isEmpty() ||
        normalize(currentAnswer_).size() < kMinimumAnswerLength) {
        return {};
    }

    const QString normalizedMessage = normalize(message);
    if (normalizedMessage.size() < kMinimumAnswerLength) {
        return {};
    }
    const QString userKey = userName.trimmed().toLower();
    if (currentWinnerKeys_.contains(userKey)) {
        return {};
    }

    const bool answerMatches = normalizedMessage == normalize(currentAnswer_) ||
        (normalize(currentAnswer_).size() >= 4 &&
         normalizedMessage.contains(normalize(currentAnswer_)));
    if (!answerMatches) {
        return {};
    }

    const int rank = winners_.size() + 1;
    const int points = rank == 1 ? 5 : rank == 2 ? 3 : 1;
    currentWinnerKeys_.insert(userKey);
    winners_.push_back(QVariantMap{
        {"name", userName.trimmed()},
        {"point", points}
    });

    const auto existing = scoreIndices_.constFind(userKey);
    if (existing == scoreIndices_.cend()) {
        scoreIndices_.insert(userKey, scores_.size());
        scores_.push_back({userKey, userName.trimmed(), points});
    } else {
        PlayerScore &score = scores_[existing.value()];
        score.name = userName.trimmed();
        score.score += points;
    }

    emit stateChanged();
    return {true, userName.trimmed(), points, rank};
}

QuizOperationResult QuizEngine::stop()
{
    if (!active_ && !showingFinalLeaderboard_) {
        return {false, QStringLiteral("Game tebak kata tidak sedang berjalan.")};
    }

    reset();
    publish({
        {"mode", QStringLiteral("dashboard")},
        {"message", QStringLiteral("Game tebak kata dihentikan.")}
    });
    return {true, {}};
}

bool QuizEngine::isActive() const
{
    return active_;
}

bool QuizEngine::hasVisibleState() const
{
    return active_ || showingFinalLeaderboard_;
}

QVariantMap QuizEngine::publicState() const
{
    return publicState_;
}

void QuizEngine::nextQuestion()
{
    if (!active_) {
        return;
    }
    if (currentIndex_ >= questions_.size()) {
        finishGame();
        return;
    }

    const QVariantMap question = questions_.at(currentIndex_).toMap();
    currentAnswerRaw_ = question.value("answer").toString().trimmed();
    currentAnswer_ = normalize(currentAnswerRaw_);
    bool questionNumberValid = false;
    currentQuestionNo_ =
        question.value("no").toInt(&questionNumberValid);
    if (!questionNumberValid) {
        currentQuestionNo_ = currentIndex_ + 1;
    }
    currentWinnerKeys_.clear();
    winners_.clear();

    const QString letterClue = makeLetterClue(currentAnswerRaw_);
    const QVariantMap questionState = {
        {"mode", QStringLiteral("game")},
        {"type", QStringLiteral("question")},
        {"no", currentQuestionNo_},
        {"clue", question.value("clue").toString()},
        {"answerLength", currentAnswerRaw_.size()},
        {"letterClue", letterClue},
        {"time", kQuestionDurationMs / 1000}
    };
    publish(questionState);
    publish({
        {"mode", QStringLiteral("game")},
        {"type", QStringLiteral("timerStart")},
        {"no", currentQuestionNo_},
        {"clue", question.value("clue").toString()},
        {"answerLength", currentAnswerRaw_.size()},
        {"letterClue", letterClue},
        {"time", kQuestionDurationMs / 1000}
    });
    questionTimer_.start(kQuestionDurationMs);
}

void QuizEngine::finishQuestion()
{
    if (!active_) {
        return;
    }

    publish({
        {"mode", QStringLiteral("game")},
        {"type", QStringLiteral("result")},
        {"no", currentQuestionNo_},
        {"answer", currentAnswerRaw_},
        {"winners", winners_}
    });
    ++currentIndex_;
    gapTimer_.start(kQuestionGapMs);
}

void QuizEngine::finishGame()
{
    active_ = false;
    showingFinalLeaderboard_ = true;
    questionTimer_.stop();
    gapTimer_.stop();

    QVector<PlayerScore> ranking = scores_;
    std::stable_sort(ranking.begin(), ranking.end(), [](const auto &left, const auto &right) {
        return left.score > right.score;
    });

    QVariantList leaderboard;
    const qsizetype count = std::min<qsizetype>(ranking.size(), 5);
    leaderboard.reserve(count);
    for (qsizetype index = 0; index < count; ++index) {
        leaderboard.push_back(QVariantMap{
            {"name", ranking.at(index).name},
            {"score", ranking.at(index).score}
        });
    }
    publish({
        {"mode", QStringLiteral("game")},
        {"type", QStringLiteral("leaderboard")},
        {"data", leaderboard}
    });
    finishTimer_.start(kFinishDisplayMs);
}

void QuizEngine::reset()
{
    active_ = false;
    showingFinalLeaderboard_ = false;
    questionTimer_.stop();
    gapTimer_.stop();
    finishTimer_.stop();
    currentIndex_ = 0;
    currentQuestionNo_ = 0;
    currentAnswer_.clear();
    currentAnswerRaw_.clear();
    currentWinnerKeys_.clear();
    questions_.clear();
    winners_.clear();
    scores_.clear();
    scoreIndices_.clear();
    publicState_.clear();
}

void QuizEngine::publish(QVariantMap state)
{
    publicState_ = std::move(state);
    emit stateChanged();
}

QString QuizEngine::normalize(const QString &text)
{
    QString normalized = text.toLower();
    normalized.remove(QRegularExpression(QStringLiteral("[^a-z0-9]")));
    return normalized;
}

QString QuizEngine::makeLetterClue(const QString &answer)
{
    QList<qsizetype> revealable;
    for (qsizetype index = 0; index < answer.size(); ++index) {
        const QChar character = answer.at(index);
        if ((character >= QLatin1Char('a') && character <= QLatin1Char('z')) ||
            (character >= QLatin1Char('A') && character <= QLatin1Char('Z')) ||
            (character >= QLatin1Char('0') && character <= QLatin1Char('9'))) {
            revealable.push_back(index);
        }
    }
    if (revealable.isEmpty()) {
        return answer;
    }

    const qsizetype revealIndex =
        revealable.at(QRandomGenerator::global()->bounded(
            static_cast<int>(revealable.size())));
    QStringList tokens;
    tokens.reserve(answer.size());
    for (qsizetype index = 0; index < answer.size(); ++index) {
        const QChar character = answer.at(index);
        if (index == revealIndex) {
            tokens.push_back(character.toUpper());
        } else if (character.isSpace()) {
            tokens.push_back(QStringLiteral(" "));
        } else {
            tokens.push_back(QStringLiteral("_"));
        }
    }
    return tokens.join(QLatin1Char(' '));
}

} // namespace jule::games
