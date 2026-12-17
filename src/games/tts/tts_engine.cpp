#include "tts_engine.h"

#include <QHash>
#include <QRandomGenerator>
#include <QRegularExpression>

#include <algorithm>

namespace jule::games {
namespace {

const QHash<QString, QVariantList> kThemeWords = {
    {"dunia anime", QVariantList{
        QVariantMap{{"answer","NARUTO"},{"clue","Ninja Hokage legendaris."},{"points",10}},
        QVariantMap{{"answer","ANIME"},{"clue","Animasi bergaya khas Jepang."},{"points",5}},
        QVariantMap{{"answer","SAKURA"},{"clue","Nama karakter dan bunga khas Jepang."},{"points",5}}
    }},
    {"makanan indonesia", QVariantList{
        QVariantMap{{"answer","RENDANG"},{"clue","Masakan daging berbumbu yang dimasak lama."},{"points",10}},
        QVariantMap{{"answer","SATE"},{"clue","Potongan daging ditusuk lalu dibakar."},{"points",5}},
        QVariantMap{{"answer","TEMPE"},{"clue","Makanan fermentasi berbahan kedelai."},{"points",5}}
    }},
    {"hewan langka", QVariantList{
        QVariantMap{{"answer","KOMODO"},{"clue","Kadal terbesar yang hidup di Indonesia."},{"points",10}},
        QVariantMap{{"answer","PANDA"},{"clue","Beruang hitam-putih pemakan bambu."},{"points",5}},
        QVariantMap{{"answer","BADAK"},{"clue","Mamalia besar bercula."},{"points",5}}
    }},
    {"teknologi masa depan", QVariantList{
        QVariantMap{{"answer","ROBOT"},{"clue","Mesin yang menjalankan tugas otomatis."},{"points",10}},
        QVariantMap{{"answer","DRONE"},{"clue","Kendaraan udara tanpa awak."},{"points",5}},
        QVariantMap{{"answer","SERVER"},{"clue","Komputer yang menyediakan layanan."},{"points",5}}
    }},
};

QString normalizeText(const QString &value)
{
    QString result = value.trimmed().toUpper();
    result.remove(QRegularExpression("[^A-Z0-9 ]"));
    result.replace(QRegularExpression("\\s+"), " ");
    return result;
}

} // namespace

TtsEngine::TtsEngine(QObject *parent)
    : QObject(parent)
{
    timer_.setInterval(1000);
    connect(&timer_, &QTimer::timeout, this, &TtsEngine::onTick);
}

TtsOperation TtsEngine::start(const QString &theme)
{
    if (active_) {
        return {false, "tts_already_active", "Game TTS sedang berjalan."};
    }
    theme_ = canonicalTheme(theme);
    active_ = true;
    paused_ = false;
    status_ = "round_playing";
    round_ = 1;
    leaderboardScores_.clear();
    leaderboard_.clear();
    beginRound();
    emit stateChanged();
    return {true, {}, "Game TTS dimulai."};
}

TtsOperation TtsEngine::stop()
{
    if (!active_) {
        return {false, "tts_not_active", "Game TTS tidak sedang berjalan."};
    }
    timer_.stop();
    active_ = false;
    paused_ = false;
    status_ = "idle";
    answers_.clear();
    emit stateChanged();
    return {true, {}, "Game TTS dihentikan."};
}

TtsOperation TtsEngine::pause()
{
    if (!active_ || paused_) {
        return {false, "tts_cannot_pause", "Game TTS tidak dapat dijeda."};
    }
    paused_ = true;
    status_ = "paused";
    timer_.stop();
    emit stateChanged();
    return {true, {}, "Game TTS dijeda."};
}

TtsOperation TtsEngine::resume()
{
    if (!active_ || !paused_) {
        return {false, "tts_cannot_resume", "Game TTS tidak dijeda."};
    }
    paused_ = false;
    status_ = "round_playing";
    timer_.start();
    emit stateChanged();
    return {true, {}, "Game TTS dilanjutkan."};
}

TtsOperation TtsEngine::nextRound()
{
    if (!active_) {
        return {false, "tts_not_active", "Game TTS tidak aktif."};
    }
    ++round_;
    beginRound();
    emit stateChanged();
    return {true, {}, "Ronde TTS berikutnya dimulai."};
}

TtsAnswerResult TtsEngine::processChatAnswer(
    const QString &username,
    const QString &message)
{
    if (!active_ || paused_ || status_ != "round_playing") {
        return {};
    }
    const QString normalizedMessage = normalizedAnswer(message);
    for (const QVariant &entry : answers_) {
        QVariantMap answer = entry.toMap();
        if (answer.value("solved").toBool()) continue;
        const QString expected = answer.value("answer").toString();
        if (normalizedMessage != normalizeText(expected)) continue;

        const int points = answer.value("points").toInt();
        answer.insert("solved", true);
        answer.insert("solvedBy", username);
        for (qsizetype index = 0; index < answers_.size(); ++index) {
            if (answers_.at(index).toMap().value("answer").toString() == expected) {
                answers_[index] = answer;
                break;
            }
        }
        const int score = leaderboardScores_.value(username, 0) + points;
        leaderboardScores_.insert(username, score);
        QVariantList entries;
        for (auto it = leaderboardScores_.constBegin();
             it != leaderboardScores_.constEnd(); ++it) {
            entries.push_back(QVariantMap{{"username", it.key()}, {"points", it.value()}});
        }
        std::sort(entries.begin(), entries.end(), [](const QVariant &left, const QVariant &right) {
            return left.toMap().value("points").toInt() >
                   right.toMap().value("points").toInt();
        });
        leaderboard_ = entries;
        emit stateChanged();
        return {true, username, expected, points};
    }
    return {};
}

bool TtsEngine::isActive() const
{
    return active_;
}

QVariantMap TtsEngine::publicState() const
{
    return {
        {"active", active_},
        {"status", status_},
        {"paused", paused_},
        {"theme", theme_},
        {"round", round_},
        {"secondsRemaining", secondsRemaining_},
        {"answers", answers_},
        {"leaderboard", leaderboard_}
    };
}

void TtsEngine::onTick()
{
    if (!active_ || paused_) return;
    if (secondsRemaining_ > 0) --secondsRemaining_;
    if (secondsRemaining_ == 0) {
        status_ = "round_complete";
        timer_.stop();
    }
    emit stateChanged();
}

void TtsEngine::beginRound()
{
    answers_.clear();
    const QVariantList words = selectWords(theme_);
    for (const QVariant &entry : words) {
        QVariantMap word = entry.toMap();
        word.insert("solved", false);
        answers_.push_back(word);
    }
    secondsRemaining_ = 300;
    status_ = "round_playing";
    timer_.start();
}

QString TtsEngine::normalizedAnswer(const QString &value) const
{
    return normalizeText(value);
}

QVariantList TtsEngine::selectWords(const QString &theme) const
{
    const QString key = canonicalTheme(theme);
    if (kThemeWords.contains(key)) return kThemeWords.value(key);
    if (!kThemeWords.isEmpty()) return kThemeWords.value(kThemeWords.keyBegin().operator*());
    return {};
}

QString TtsEngine::canonicalTheme(const QString &theme)
{
    const QString normalized = normalizeText(theme).toLower();
    if (kThemeWords.contains(normalized)) return normalized;
    return kThemeWords.isEmpty()
        ? QString()
        : kThemeWords.keyBegin().operator*();
}

} // namespace jule::games
