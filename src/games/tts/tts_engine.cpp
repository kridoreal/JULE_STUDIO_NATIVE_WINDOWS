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
        QVariantMap{{"answer","SAKURA"},{"clue","Nama karakter dan bunga khas Jepang."},{"points",5}},
        QVariantMap{{"answer","MANGA"},{"clue","Komik bergambar yang dibaca dari kanan ke kiri."},{"points",5}},
        QVariantMap{{"answer","NINJA"},{"clue","Petarung rahasia dalam cerita Jepang."},{"points",5}}
    }},
    {"makanan indonesia", QVariantList{
        QVariantMap{{"answer","RENDANG"},{"clue","Masakan daging berbumbu yang dimasak lama."},{"points",10}},
        QVariantMap{{"answer","SATE"},{"clue","Potongan daging ditusuk lalu dibakar."},{"points",5}},
        QVariantMap{{"answer","TEMPE"},{"clue","Makanan fermentasi berbahan kedelai."},{"points",5}},
        QVariantMap{{"answer","SOTO"},{"clue","Hidangan berkuah khas Indonesia."},{"points",5}},
        QVariantMap{{"answer","RAWON"},{"clue","Masakan berkuah hitam khas Jawa Timur."},{"points",5}}
    }},
    {"hewan langka", QVariantList{
        QVariantMap{{"answer","KOMODO"},{"clue","Kadal terbesar yang hidup di Indonesia."},{"points",10}},
        QVariantMap{{"answer","PANDA"},{"clue","Beruang hitam-putih pemakan bambu."},{"points",5}},
        QVariantMap{{"answer","BADAK"},{"clue","Mamalia besar bercula."},{"points",5}},
        QVariantMap{{"answer","TAPIR"},{"clue","Mamalia bercorak hitam-putih dengan moncong panjang."},{"points",5}},
        QVariantMap{{"answer","PENYU"},{"clue","Reptil laut bercangkang yang bertelur di pantai."},{"points",5}}
    }},
    {"teknologi masa depan", QVariantList{
        QVariantMap{{"answer","ROBOT"},{"clue","Mesin yang menjalankan tugas otomatis."},{"points",10}},
        QVariantMap{{"answer","DRONE"},{"clue","Kendaraan udara tanpa awak."},{"points",5}},
        QVariantMap{{"answer","SERVER"},{"clue","Komputer yang menyediakan layanan."},{"points",5}},
        QVariantMap{{"answer","CHIP"},{"clue","Komponen kecil yang memproses informasi elektronik."},{"points",5}},
        QVariantMap{{"answer","DATA"},{"clue","Kumpulan fakta atau informasi."},{"points",5}}
    }},
    {"mitologi nusantara", QVariantList{
        QVariantMap{{"answer","WAYANG"},{"clue","Seni pertunjukan boneka tradisional Indonesia."},{"points",10}},
        QVariantMap{{"answer","GARUDA"},{"clue","Burung mitologis yang menjadi lambang negara."},{"points",5}},
        QVariantMap{{"answer","NAGA"},{"clue","Makhluk mitologi berbentuk reptil yang sering menyemburkan api."},{"points",5}},
        QVariantMap{{"answer","ARCA"},{"clue","Patung batu yang menggambarkan tokoh atau dewa."},{"points",5}},
        QVariantMap{{"answer","BATARA"},{"clue","Gelar bagi tokoh dewa dalam kisah pewayangan."},{"points",5}}
    }},
    {"dunia roblox", QVariantList{
        QVariantMap{{"answer","ROBUX"},{"clue","Mata uang virtual di dalam Roblox."},{"points",10}},
        QVariantMap{{"answer","AVATAR"},{"clue","Karakter digital yang mewakili pemain."},{"points",5}},
        QVariantMap{{"answer","OBBY"},{"clue","Rintangan parkour buatan komunitas Roblox."},{"points",5}},
        QVariantMap{{"answer","TYCOON"},{"clue","Jenis permainan membangun dan mengelola bisnis."},{"points",5}},
        QVariantMap{{"answer","PLAYER"},{"clue","Orang yang memainkan sebuah permainan."},{"points",5}}
    }},
    {"planet dan antariksa", QVariantList{
        QVariantMap{{"answer","BUMI"},{"clue","Planet tempat manusia tinggal."},{"points",10}},
        QVariantMap{{"answer","MARS"},{"clue","Planet merah yang bertetangga dengan Bumi."},{"points",5}},
        QVariantMap{{"answer","ORBIT"},{"clue","Jalur benda langit mengelilingi benda lain."},{"points",5}},
        QVariantMap{{"answer","KOMET"},{"clue","Benda langit berekor yang mengelilingi Matahari."},{"points",5}},
        QVariantMap{{"answer","GALAKSI"},{"clue","Kumpulan besar bintang, gas, dan debu kosmik."},{"points",5}}
    }},
    {"legenda horor", QVariantList{
        QVariantMap{{"answer","HANTU"},{"clue","Sosok gaib dalam cerita rakyat."},{"points",10}},
        QVariantMap{{"answer","POCONG"},{"clue","Hantu cerita rakyat yang dibungkus kain kafan."},{"points",5}},
        QVariantMap{{"answer","KUNTI"},{"clue","Sebutan singkat yang sering dipakai untuk kuntilanak."},{"points",5}},
        QVariantMap{{"answer","MISTERI"},{"clue","Peristiwa aneh yang belum diketahui jawabannya."},{"points",5}},
        QVariantMap{{"answer","JELANGKUNG"},{"clue","Permainan pemanggilan arwah dalam cerita rakyat."},{"points",5}}
    }},
    {"game rpg", QVariantList{
        QVariantMap{{"answer","QUEST"},{"clue","Misi yang harus diselesaikan dalam permainan."},{"points",10}},
        QVariantMap{{"answer","LEVEL"},{"clue","Tahap atau tingkat dalam sebuah permainan."},{"points",5}},
        QVariantMap{{"answer","SKILL"},{"clue","Kemampuan khusus yang dimiliki karakter."},{"points",5}},
        QVariantMap{{"answer","MAGE"},{"clue","Karakter yang menggunakan sihir dalam permainan."},{"points",5}},
        QVariantMap{{"answer","DUNGEON"},{"clue","Area bawah tanah yang berisi tantangan dan musuh."},{"points",5}}
    }},
    {"transportasi", QVariantList{
        QVariantMap{{"answer","MOBIL"},{"clue","Kendaraan roda empat untuk mengangkut penumpang."},{"points",10}},
        QVariantMap{{"answer","KAPAL"},{"clue","Kendaraan yang berlayar di air."},{"points",5}},
        QVariantMap{{"answer","KERETA"},{"clue","Kendaraan rel yang menarik rangkaian gerbong."},{"points",5}},
        QVariantMap{{"answer","SEPEDA"},{"clue","Kendaraan beroda dua yang digerakkan dengan pedal."},{"points",5}},
        QVariantMap{{"answer","PESAWAT"},{"clue","Kendaraan bermesin yang terbang di udara."},{"points",5}}
    }},
};

constexpr int kTotalRounds = 10;
constexpr int kThemeCollectionMs = 30000;
constexpr int kThemeVotingMs = 30000;
constexpr int kThemeTransitionMs = 3000;
const QStringList kThemeOrder = {
    QStringLiteral("dunia anime"),
    QStringLiteral("makanan indonesia"),
    QStringLiteral("hewan langka"),
    QStringLiteral("teknologi masa depan"),
    QStringLiteral("mitologi nusantara"),
    QStringLiteral("dunia roblox"),
    QStringLiteral("planet dan antariksa"),
    QStringLiteral("legenda horor"),
    QStringLiteral("game rpg"),
    QStringLiteral("transportasi")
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
    phaseTimer_.setSingleShot(true);
    connect(&phaseTimer_, &QTimer::timeout, this, [this] {
        if (status_ == "theme_collecting") {
            finishThemeCollection();
        } else if (status_ == "voting") {
            finishThemeVoting();
        } else if (status_ == "theme_transition" && active_) {
            round_ = 1;
            beginRound();
            emit stateChanged();
        }
    });
}

TtsOperation TtsEngine::start(const QString &theme)
{
    if (active_) {
        return {false, "tts_already_active", "Game TTS sedang berjalan."};
    }
    const QString selectedTheme = canonicalTheme(theme);
    if (selectedTheme.isEmpty()) {
        return {false, "tts_unsupported_theme", "Tema TTS belum didukung."};
    }
    phaseTimer_.stop();
    theme_ = selectedTheme;
    themeSource_ = "host";
    themeOptions_.clear();
    suggestions_.clear();
    themeVotes_.clear();
    themeWinners_.clear();
    themeTally_.clear();
    active_ = true;
    paused_ = false;
    status_ = "round_playing";
    round_ = 1;
    leaderboardScores_.clear();
    leaderboardSolved_.clear();
    leaderboard_.clear();
    lastWinner_.clear();
    beginRound();
    emit stateChanged();
    return {true, {}, "Game TTS dimulai."};
}

TtsOperation TtsEngine::startThemeSession()
{
    if (active_) {
        return {false, "tts_already_active", "Game TTS sedang berjalan."};
    }
    timer_.stop();
    phaseTimer_.stop();
    active_ = true;
    paused_ = false;
    status_ = "theme_collecting";
    theme_.clear();
    themeSource_ = "community";
    themeOptions_.clear();
    themeWinners_.clear();
    suggestions_.clear();
    themeVotes_.clear();
    themeTally_.clear();
    round_ = 0;
    secondsRemaining_ = 0;
    answers_.clear();
    leaderboard_.clear();
    leaderboardScores_.clear();
    leaderboardSolved_.clear();
    lastWinner_.clear();
    phaseTimer_.start(kThemeCollectionMs);
    emit stateChanged();
    return {true, {}, "Pengumpulan tema TTS dimulai."};
}

bool TtsEngine::suggestTheme(
    const QString &userId,
    const QString &username,
    const QString &platform,
    const QString &message)
{
    const QString userKey = userId.trimmed().toLower();
    if (!active_ || status_ != "theme_collecting" || userKey.isEmpty() ||
        username.trimmed().isEmpty() || platform.trimmed().isEmpty()) {
        return false;
    }
    if (suggestions_.contains(userKey)) {
        return false;
    }

    QString candidate = message.trimmed();
    candidate.remove(QRegularExpression(
        "^(?:tema|topik|ide)\\s*[:=-]?\\s*", QRegularExpression::CaseInsensitiveOption));
    const QString theme = canonicalTheme(candidate);
    if (theme.isEmpty()) {
        return false;
    }
    suggestions_.insert(userKey, QVariantMap{
        {"theme", theme},
        {"username", username.trimmed()},
        {"platform", platform.trimmed().toLower()}
    });
    emit stateChanged();
    return true;
}

TtsOperation TtsEngine::finishThemeCollection()
{
    if (!active_ || status_ != "theme_collecting") {
        return {false, "tts_not_collecting", "Pengumpulan tema tidak aktif."};
    }
    phaseTimer_.stop();
    QHash<QString, int> counts;
    for (const QVariantMap &suggestion : suggestions_) {
        const QString theme = suggestion.value("theme").toString();
        counts.insert(theme, counts.value(theme, 0) + 1);
    }
    QStringList suggestedThemes = counts.keys();
    std::sort(suggestedThemes.begin(), suggestedThemes.end(),
              [&counts](const QString &left, const QString &right) {
        if (counts.value(left) != counts.value(right)) {
            return counts.value(left) > counts.value(right);
        }
        return left < right;
    });

    themeOptions_ = suggestedThemes.mid(0, 4);
    for (const QString &theme : kThemeOrder) {
        if (themeOptions_.size() >= 4) break;
        if (!themeOptions_.contains(theme)) themeOptions_.push_back(theme);
    }
    themeTally_.clear();
    for (const QString &theme : themeOptions_) {
        themeTally_.insert(theme, 0);
    }
    themeVotes_.clear();
    status_ = "voting";
    phaseTimer_.start(kThemeVotingMs);
    emit stateChanged();
    return {true, {}, "Voting tema TTS dimulai."};
}

bool TtsEngine::castThemeVote(const QString &userId, const QString &vote)
{
    const QString voter = userId.trimmed().toLower();
    if (!active_ || status_ != "voting" || voter.isEmpty()) {
        return false;
    }
    QString value = vote.trimmed();
    if (value.startsWith("!vote", Qt::CaseInsensitive)) {
        value = value.mid(5).trimmed();
    }
    bool numberOk = false;
    const int number = value.toInt(&numberOk);
    int index = numberOk ? number - 1 : -1;
    if (!numberOk) {
        for (qsizetype optionIndex = 0;
             optionIndex < themeOptions_.size(); ++optionIndex) {
            if (themeOptions_.at(optionIndex).compare(value, Qt::CaseInsensitive) == 0) {
                index = static_cast<int>(optionIndex);
                break;
            }
        }
    }
    if (index < 0 || index >= themeOptions_.size()) {
        return false;
    }
    themeVotes_.insert(voter, index);
    themeTally_ = themeTally();
    emit stateChanged();
    return true;
}

TtsOperation TtsEngine::finishThemeVoting()
{
    if (!active_ || status_ != "voting" || themeOptions_.isEmpty()) {
        return {false, "tts_not_voting", "Voting tema tidak aktif."};
    }
    phaseTimer_.stop();
    themeTally_ = themeTally();
    int maximum = 0;
    for (const QString &theme : themeOptions_) {
        maximum = qMax(maximum, themeTally_.value(theme).toInt());
    }
    themeWinners_.clear();
    for (const QString &theme : themeOptions_) {
        if (themeTally_.value(theme).toInt() == maximum && maximum > 0) {
            themeWinners_.push_back(theme);
        }
    }
    if (themeWinners_.isEmpty()) {
        themeWinners_.push_back(themeOptions_.at(
            QRandomGenerator::global()->bounded(
                static_cast<int>(themeOptions_.size()))));
    }
    const QString winner = themeWinners_.at(
        QRandomGenerator::global()->bounded(
            static_cast<int>(themeWinners_.size())));
    beginThemeTransition(winner, themeWinners_, themeTally_, "community");
    return {true, {}, "Tema komunitas dipilih."};
}

TtsOperation TtsEngine::selectTheme(const QString &theme)
{
    if (!active_ || (status_ != "theme_collecting" && status_ != "voting")) {
        return {false, "tts_theme_selection_closed", "Tema tidak dapat dipilih sekarang."};
    }
    const QString selected = canonicalTheme(theme);
    if (selected.isEmpty()) {
        return {false, "tts_unsupported_theme", "Tema TTS belum didukung."};
    }
    if (themeOptions_.isEmpty()) {
        themeOptions_ = kThemeOrder.mid(0, 4);
    }
    themeOptions_.removeAll(selected);
    themeOptions_.prepend(selected);
    if (themeOptions_.size() > 4) {
        themeOptions_.removeLast();
    }
    phaseTimer_.stop();
    themeVotes_.clear();
    themeTally_ = themeTally();
    beginThemeTransition(selected, QStringList{selected}, themeTally_, "host");
    return {true, {}, "Tema TTS dipilih host."};
}

void TtsEngine::beginThemeTransition(
    const QString &theme,
    const QStringList &winners,
    const QVariantMap &tally,
    const QString &source)
{
    theme_ = theme;
    themeSource_ = source;
    themeWinners_ = winners;
    themeTally_ = tally;
    status_ = "theme_transition";
    phaseTimer_.start(kThemeTransitionMs);
    emit stateChanged();
}

QVariantMap TtsEngine::themeTally() const
{
    QVariantMap tally;
    for (qsizetype index = 0; index < themeOptions_.size(); ++index) {
        int votes = 0;
        for (const int selectedIndex : themeVotes_) {
            if (selectedIndex == index) ++votes;
        }
        tally.insert(themeOptions_.at(index), votes);
    }
    return tally;
}

TtsOperation TtsEngine::stop()
{
    if (!active_) {
        return {false, "tts_not_active", "Game TTS tidak sedang berjalan."};
    }
    timer_.stop();
    phaseTimer_.stop();
    active_ = false;
    paused_ = false;
    status_ = "idle";
    answers_.clear();
    lastWinner_.clear();
    emit stateChanged();
    return {true, {}, "Game TTS dihentikan."};
}

TtsOperation TtsEngine::pause()
{
    if (!active_ || paused_ || status_ != "round_playing") {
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
    if (!active_ || (status_ != "round_playing" && status_ != "round_complete")) {
        return {false, "tts_not_active", "Game TTS tidak aktif."};
    }
    if (round_ >= kTotalRounds) {
        return {false, "tts_round_limit", "Semua ronde TTS telah dimainkan."};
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
        QString wordId;
        for (qsizetype index = 0; index < answers_.size(); ++index) {
            if (answers_.at(index).toMap().value("answer").toString() == expected) {
                answers_[index] = answer;
                wordId = QStringLiteral("r%1-w%2").arg(round_).arg(index + 1);
                break;
            }
        }
        const int score = leaderboardScores_.value(username, 0) + points;
        leaderboardScores_.insert(username, score);
        leaderboardSolved_.insert(username, leaderboardSolved_.value(username, 0) + 1);
        lastWinner_ = {
            {"username", username},
            {"answer", expected},
            {"points", points},
            {"round", round_},
            {"wordId", wordId}
        };
        QVariantList entries;
        for (auto it = leaderboardScores_.constBegin();
             it != leaderboardScores_.constEnd(); ++it) {
            entries.push_back(QVariantMap{
                {"username", it.key()},
                {"points", it.value()},
                {"totalPoints", it.value()},
                {"solved", leaderboardSolved_.value(it.key(), 0)}
            });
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
        {"themeOptions", themeOptions_},
        {"themeTally", themeTally_},
        {"round", round_},
        {"secondsRemaining", secondsRemaining_},
        {"answers", answers_},
        {"leaderboard", leaderboard_},
        {"lastWinner", lastWinner_}
    };
}

QVariantMap TtsEngine::overlayState() const
{
    const int phaseSeconds =
        qMax(0, (phaseTimer_.remainingTime() + 999) / 1000);
    if (status_ == "theme_collecting") {
        QVariantList suggestions;
        for (const QVariantMap &suggestion : suggestions_) {
            suggestions.push_back(suggestion);
        }
        return {
            {"mode", QStringLiteral("tts")},
            {"type", QStringLiteral("tts_theme_collection")},
            {"title", QStringLiteral("PENGUMPULAN TEMA")},
            {"status", status_},
            {"collectionDuration", phaseSeconds},
            {"timer", phaseSeconds},
            {"suggestionCount", suggestions.size()},
            {"suggestions", suggestions},
            {"supportedThemes", kThemeOrder},
            {"options", QVariantList{}}
        };
    }
    if (status_ == "voting") {
        return {
            {"mode", QStringLiteral("tts")},
            {"type", QStringLiteral("tts_theme_vote")},
            {"title", QStringLiteral("VOTING TEMA TTS")},
            {"status", status_},
            {"options", themeOptions_},
            {"tally", themeTally_},
            {"votingDuration", phaseSeconds},
            {"timer", phaseSeconds},
            {"winners", QStringList{}}
        };
    }
    if (status_ == "theme_transition") {
        return {
            {"mode", QStringLiteral("tts")},
            {"type", QStringLiteral("tts_theme_result")},
            {"title", QStringLiteral("TEMA PEMENANG")},
            {"status", status_},
            {"theme", theme_},
            {"themeSource", themeSource_},
            {"options", themeOptions_},
            {"tally", themeTally_},
            {"winners", themeWinners_},
            {"transitionDuration", phaseSeconds},
            {"timer", phaseSeconds}
        };
    }

    const bool revealAnswers = status_ == "round_complete";
    QVariantList words;
    words.reserve(answers_.size());
    int number = 0;
    int solvedCount = 0;
    for (const QVariant &entry : answers_) {
        QVariantMap word = entry.toMap();
        const QString answer = word.value("answer").toString();
        const bool solved = word.value("solved").toBool();
        ++number;
        if (solved) ++solvedCount;
        QVariantMap publicWord{
            {"wordId", QStringLiteral("r%1-w%2").arg(round_).arg(number)},
            {"number", number},
            {"direction", number % 2 == 0 ? QStringLiteral("down") : QStringLiteral("across")},
            {"length", answer.size()},
            {"clue", word.value("clue")},
            {"points", word.value("points")},
            {"solved", solved},
            {"solvedBy", word.value("solvedBy")}
        };
        if (solved || revealAnswers) publicWord.insert("answer", answer);
        words.push_back(publicWord);
    }

    QString type = QStringLiteral("tts_round");
    if (status_ == "paused") type = QStringLiteral("tts_paused");
    else if (status_ == "round_complete") type = QStringLiteral("tts_round_complete");
    else if (!lastWinner_.isEmpty()) type = QStringLiteral("tts_success");

    return {
        {"mode", QStringLiteral("tts")},
        {"type", type},
        {"status", status_},
        {"title", QStringLiteral("JULE TTS")},
        {"theme", theme_},
        {"round", round_},
        {"totalRounds", kTotalRounds},
        {"difficulty", round_ <= 3 ? QStringLiteral("EASY")
                                     : round_ <= 6 ? QStringLiteral("MEDIUM")
                                                   : QStringLiteral("HARD")},
        {"words", words},
        {"grid", QVariant()},
        {"sharedLetters", QString()},
        {"solvedCount", solvedCount},
        {"totalWords", words.size()},
        {"leaderboard", leaderboard_},
        {"lastWinner", lastWinner_},
        {"answer", lastWinner_.value("answer")},
        {"solvedBy", lastWinner_.value("username")},
        {"points", lastWinner_.value("points")},
        {"roundExpired", revealAnswers},
        {"timer", secondsRemaining_},
        {"roundDuration", 300},
        {"pausedPhase", status_ == "paused" ? QStringLiteral("round_playing") : QString()},
        {"statusMessage", QStringLiteral("Jawab kata berdasarkan petunjuk di live chat.")}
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
    lastWinner_.clear();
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
    static const QHash<QString, QString> aliases = {
        {"manga", "dunia anime"},
        {"anime", "dunia anime"},
        {"otaku", "dunia anime"},
        {"shinobi", "dunia anime"},
        {"ninja", "dunia anime"},
        {"naruto", "dunia anime"},
        {"makanan", "makanan indonesia"},
        {"kuliner", "makanan indonesia"},
        {"masakan", "makanan indonesia"},
        {"sate", "makanan indonesia"},
        {"rendang", "makanan indonesia"},
        {"hewan", "hewan langka"},
        {"binatang", "hewan langka"},
        {"fauna", "hewan langka"},
        {"satwa", "hewan langka"},
        {"komodo", "hewan langka"},
        {"teknologi", "teknologi masa depan"},
        {"robot", "teknologi masa depan"},
        {"komputer", "teknologi masa depan"},
        {"digital", "teknologi masa depan"},
        {"mitologi", "mitologi nusantara"},
        {"legenda", "mitologi nusantara"},
        {"nusantara", "mitologi nusantara"},
        {"wayang", "mitologi nusantara"},
        {"roblox", "dunia roblox"},
        {"obby", "dunia roblox"},
        {"robux", "dunia roblox"},
        {"antariksa", "planet dan antariksa"},
        {"planet", "planet dan antariksa"},
        {"astronomi", "planet dan antariksa"},
        {"kosmos", "planet dan antariksa"},
        {"galaksi", "planet dan antariksa"},
        {"horor", "legenda horor"},
        {"hantu", "legenda horor"},
        {"mistis", "legenda horor"},
        {"seram", "legenda horor"},
        {"rpg", "game rpg"},
        {"dungeon", "game rpg"},
        {"quest", "game rpg"},
        {"fantasi", "game rpg"},
        {"transport", "transportasi"},
        {"kendaraan", "transportasi"},
        {"kereta", "transportasi"},
        {"pesawat", "transportasi"},
        {"transportasi", "transportasi"}
    };
    return aliases.value(normalized);
}

} // namespace jule::games
