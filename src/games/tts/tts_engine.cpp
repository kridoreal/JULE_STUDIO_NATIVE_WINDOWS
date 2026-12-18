#include "tts_engine.h"

#include <QDebug>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QMetaType>
#include <QNetworkRequest>
#include <QPair>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTimer>
#include <QUuid>
#include <QUrl>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <functional>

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
        QVariantMap{{"answer","BADAK"},{"clue","Mamalia besar bercula."},{"points",10}},
        QVariantMap{{"answer","PANDA"},{"clue","Beruang hitam-putih pemakan bambu."},{"points",5}},
        QVariantMap{{"answer","KOMODO"},{"clue","Kadal terbesar yang hidup di Indonesia."},{"points",5}},
        QVariantMap{{"answer","KAKAPO"},{"clue","Burung beo nokturnal langka dari Selandia Baru."},{"points",5}},
        QVariantMap{{"answer","TAPIR"},{"clue","Mamalia bercorak hitam-putih dengan moncong panjang."},{"points",5}},
        QVariantMap{{"answer","RUSA"},{"clue","Mamalia bertanduk yang hidup di hutan dan padang rumput."},{"points",5}}
    }},
    {"teknologi masa depan", QVariantList{
        QVariantMap{{"answer","ROBOT"},{"clue","Mesin yang menjalankan tugas otomatis."},{"points",10}},
        QVariantMap{{"answer","DRONE"},{"clue","Kendaraan udara tanpa awak."},{"points",5}},
        QVariantMap{{"answer","SERVER"},{"clue","Komputer yang menyediakan layanan."},{"points",5}},
        QVariantMap{{"answer","SENSOR"},{"clue","Komponen yang mendeteksi perubahan di lingkungan."},{"points",5}},
        QVariantMap{{"answer","DATA"},{"clue","Kumpulan fakta atau informasi."},{"points",5}}
    }},
    {"mitologi nusantara", QVariantList{
        QVariantMap{{"answer","WAYANG"},{"clue","Seni pertunjukan boneka tradisional Indonesia."},{"points",10}},
        QVariantMap{{"answer","GARUDA"},{"clue","Burung mitologis yang menjadi lambang negara."},{"points",5}},
        QVariantMap{{"answer","NAGA"},{"clue","Makhluk mitologi berbentuk reptil yang sering menyemburkan api."},{"points",5}},
        QVariantMap{{"answer","ARCA"},{"clue","Patung batu yang menggambarkan tokoh atau dewa."},{"points",5}},
        QVariantMap{{"answer","BATARA"},{"clue","Gelar bagi tokoh dewa dalam kisah pewayangan."},{"points",5}},
        QVariantMap{{"answer","ARUNA"},{"clue","Tokoh kusir kereta matahari dalam mitologi Hindu."},{"points",5}}
    }},
    {"dunia roblox", QVariantList{
        QVariantMap{{"answer","ROBUX"},{"clue","Mata uang virtual di dalam Roblox."},{"points",10}},
        QVariantMap{{"answer","AVATAR"},{"clue","Karakter digital yang mewakili pemain."},{"points",5}},
        QVariantMap{{"answer","OBBY"},{"clue","Rintangan parkour buatan komunitas Roblox."},{"points",5}},
        QVariantMap{{"answer","TYCOON"},{"clue","Jenis permainan membangun dan mengelola bisnis."},{"points",5}},
        QVariantMap{{"answer","PLAYER"},{"clue","Orang yang memainkan sebuah permainan."},{"points",5}},
        QVariantMap{{"answer","SIM"},{"clue","Genre simulasi yang banyak dibuat di Roblox."},{"points",5}}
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
        QVariantMap{{"answer","MALAM"},{"clue","Waktu gelap setelah matahari terbenam."},{"points",5}},
        QVariantMap{{"answer","KUNTI"},{"clue","Sebutan singkat yang sering dipakai untuk kuntilanak."},{"points",5}},
        QVariantMap{{"answer","MISTERI"},{"clue","Peristiwa aneh yang belum diketahui jawabannya."},{"points",5}},
        QVariantMap{{"answer","PENUNGGU"},{"clue","Sosok gaib yang dipercaya menjaga suatu tempat."},{"points",5}},
        QVariantMap{{"answer","SETAN"},{"clue","Makhluk jahat dalam cerita horor dan kepercayaan rakyat."},{"points",5}}
    }},
    {"game rpg", QVariantList{
        QVariantMap{{"answer","QUEST"},{"clue","Misi yang harus diselesaikan dalam permainan."},{"points",10}},
        QVariantMap{{"answer","LEVEL"},{"clue","Tahap atau tingkat dalam sebuah permainan."},{"points",5}},
        QVariantMap{{"answer","SKILL"},{"clue","Kemampuan khusus yang dimiliki karakter."},{"points",5}},
        QVariantMap{{"answer","BOSS"},{"clue","Musuh utama yang biasanya muncul di akhir tantangan."},{"points",5}},
        QVariantMap{{"answer","MANTRA"},{"clue","Ucapan atau rangkaian kata untuk mengaktifkan sihir."},{"points",5}}
    }},
    {"transportasi", QVariantList{
        QVariantMap{{"answer","MOBIL"},{"clue","Kendaraan roda empat untuk mengangkut penumpang."},{"points",10}},
        QVariantMap{{"answer","KAPAL"},{"clue","Kendaraan yang berlayar di air."},{"points",5}},
        QVariantMap{{"answer","KERETA"},{"clue","Kendaraan rel yang menarik rangkaian gerbong."},{"points",5}},
        QVariantMap{{"answer","SEPEDA"},{"clue","Kendaraan beroda dua yang digerakkan dengan pedal."},{"points",5}},
        QVariantMap{{"answer","PESAWAT"},{"clue","Kendaraan bermesin yang terbang di udara."},{"points",5}},
        QVariantMap{{"answer","TREM"},{"clue","Kendaraan rel yang biasanya melayani perjalanan dalam kota."},{"points",5}}
    }},
};

const QHash<QString, QStringList> kSourceThemeWordBanks = {
    {"dunia anime", {
        "MANGA", "ANIME", "OTAKU", "NINJA", "JUTSU", "GOHAN", "NARUTO",
        "SAKURA", "KATANA", "SHINOBI", "SENPAI", "HOKAGE", "CHAKRA",
        "ANIMASI", "KARAKTER", "KUNOICHI", "AKATSUKI", "RASENGAN",
        "KEMENANGAN", "PERTARUNGAN", "ANIMESHONEN", "JURUSRAHASIA",
        "PENYIHIR"
    }},
    {"makanan indonesia", {
        "NASI", "SATE", "SOTO", "TEMPE", "RAWON", "PEMPEK", "RENDANG",
        "SAMBAL", "KERUPUK", "DENDENG", "LONTONG", "KETUPAT", "TAHUISI",
        "MARTABAK", "KETOPRAK", "SERUNDENG", "NASIPADANG", "NASIKUNING",
        "AYAMBAKAR", "AYAMGORENG", "IKANBAKAR", "SOPBUNTUT"
    }},
    {"hewan langka", {
        "BADAK", "PANDA", "TAPIR", "PENYU", "KAKAPO", "ANOA", "MALEO",
        "KOMODO", "ELANG", "KALONG", "HARIMAU", "KUKANG", "TARSIUS",
        "MERPATI", "BEKANTAN", "BABIRUSA", "JALAKBALI", "ORANGUTAN",
        "CENDRAWASIH", "BADAKJAWA", "BADAKSUMATERA", "HARIMAUSUMATERA",
        "PENYUBELIMBING", "GAJAHKALIMANTAN", "KUCINGMERAH", "RUSABAWEAN",
        "PENYUHIJAU"
    }},
    {"teknologi masa depan", {
        "ROBOT", "DRONE", "CHIP", "DATA", "KABEL", "MESIN", "SENSOR",
        "SERVER", "DIGITAL", "VIRTUAL", "BATERAI", "PROGRAM", "INOVASI",
        "INTERNET", "KOMPUTER", "METAVERSE", "ALGORITMA", "OTOMATISASI",
        "KECERDASAN", "NANOTEKNOLOGI", "JARINGAN", "ROBOTIKA",
        "KOMPUTASI", "PEMBELAJARAN", "KECERDASANBUATAN", "OTONOM"
    }},
    {"mitologi nusantara", {
        "NAGA", "DEWA", "RATU", "ARCA", "RAJA", "WAYANG", "GARUDA",
        "BATARA", "RANGDA", "BARONG", "MANDALA", "PUSAKA", "BIDADARI",
        "GATOTKACA", "NUSANTARA", "SILIWANGI", "KERAJAAN", "MAKHLUK",
        "KERAJAANLANGIT", "MAHABHARATA", "KISAHLEGENDARIS",
        "PENJAGAKERAJAAN", "PUNAKAWAN", "JAYABAYA", "KALIMASADA"
    }},
    {"dunia roblox", {
        "BLOX", "OBBY", "BUILD", "NOOB", "ADMIN", "GAMES", "CODES",
        "ROBUX", "AVATAR", "PLAYER", "KOSTUM", "KREATOR", "TYCOON",
        "SERVER", "OBBYRUN", "BUILDER", "KARAKTER", "KOMUNITAS",
        "PETUALANG", "PERMAINAN", "KUSTOMISASI", "MINIGAME",
        "PENGALAMAN", "PENGEMBANGAN", "PERMAINANONLINE",
        "DUNIAVIRTUAL", "KREATORGAME"
    }},
    {"planet dan antariksa", {
        "BUMI", "MARS", "VENUS", "KOMET", "ORBIT", "PLANET", "BINTANG",
        "SATELIT", "GALAKSI", "NEBULA", "KOSMOS", "ASTEROID", "METEORIT",
        "ASTRONAUT", "TATASURYA", "GERHANA", "KOMETBESAR", "ANTARIKSA",
        "LUBANGHITAM", "BINTANGNEUTRON", "PENJELAJAHANGKASA",
        "GALAKSIANDROMEDA"
    }},
    {"legenda horor", {
        "HANTU", "MALAM", "KUNTI", "SETAN", "KISAH", "POCONG", "MISTERI",
        "KUBURAN", "KUNTIL", "PENJAGA", "GENDERUWO", "WEWEGOMBEL",
        "PENAMPAKAN", "RUMAHANGKER", "MAKHLUK", "BAYANGAN", "PESUGIHAN",
        "JELANGKUNG", "PENUNGGU", "KISAHMISTIS", "PENAMPAKANMALAM",
        "HUTANANGKER", "KUNTILANAK", "MALAMJUMAT"
    }},
    {"game rpg", {
        "QUEST", "LEVEL", "SKILL", "MAGE", "BOSS", "RUNE", "MANTRA",
        "TAMENG", "DUNGEON", "PERISAI", "SENJATA", "RAMUAN", "KARAKTER",
        "PETUALANG", "PENYIHIR", "PENGALAMAN", "PERTARUNGAN",
        "KEMAMPUAN", "INVENTORI", "PENJELAJAH", "PENJELAJAHAN",
        "PENYEMBUHAN", "PERTARUNGANBOSS", "PERJALANAN", "KEMENANGAN",
        "PENAKLUKAN", "PENYELAMAT"
    }},
    {"transportasi", {
        "RODA", "TRUK", "MOBIL", "MOTOR", "KAPAL", "TAKSI", "JALAN",
        "KERETA", "SEPEDA", "KEMUDI", "PESAWAT", "BANDARA", "TERMINAL",
        "PENERBANGAN", "LOKOMOTIF", "PELABUHAN", "KERETALISTRIK",
        "KERETACEPAT", "ANGKUTANUMUM", "KENDARAANLISTRIK", "PESAWATJET",
        "KAPALSELAM", "KENDARAAN", "BISSEKOLAH", "KAPALFERRY",
        "MOBILBALAP"
    }}
};

const QHash<QString, QString> kSourceThemeClues = {
    {"ANIME", "Animasi bergaya khas yang populer dari Jepang."},
    {"MANGA", "Komik bergambar yang dibaca dari kanan ke kiri."},
    {"NINJA", "Petarung rahasia dalam cerita Jepang."},
    {"NASI", "Makanan pokok yang berasal dari beras."},
    {"SATE", "Potongan daging yang ditusuk lalu dibakar."},
    {"SOTO", "Hidangan berkuah khas Indonesia."},
    {"TEMPE", "Makanan fermentasi berbahan kedelai."},
    {"RAWON", "Masakan berkuah hitam khas Jawa Timur."},
    {"RENDANG", "Masakan daging berbumbu yang dimasak lama."},
    {"BADAK", "Mamalia besar bercula yang terancam punah."},
    {"PANDA", "Beruang hitam-putih pemakan bambu."},
    {"TAPIR", "Mamalia bercorak hitam-putih dengan moncong panjang."},
    {"KOMODO", "Kadal terbesar yang hidup di Indonesia."},
    {"ORBIT", "Jalur benda langit mengelilingi benda lain."},
    {"MARS", "Planet merah yang bertetangga dengan Bumi."},
    {"BUMI", "Planet tempat manusia tinggal."},
    {"KOMET", "Benda langit berekor yang mengelilingi Matahari."},
    {"ROBOT", "Mesin yang dapat menjalankan tugas secara otomatis."},
    {"DRONE", "Kendaraan udara tanpa awak."},
    {"CHIP", "Komponen kecil yang memproses informasi elektronik."},
    {"DATA", "Kumpulan fakta atau informasi."},
    {"SERVER", "Komputer yang menyediakan layanan untuk perangkat lain."},
    {"WAYANG", "Seni pertunjukan boneka tradisional Indonesia."},
    {"GARUDA", "Burung mitologis yang menjadi lambang negara Indonesia."},
    {"NAGA", "Makhluk mitologi berbentuk reptil yang sering menyemburkan api."},
    {"HANTU", "Sosok gaib dalam cerita rakyat."},
    {"POCONG", "Hantu dalam cerita rakyat yang dibungkus kain kafan."},
    {"QUEST", "Misi yang harus diselesaikan dalam permainan."},
    {"LEVEL", "Tahap atau tingkat dalam sebuah permainan."},
    {"SKILL", "Kemampuan khusus yang dimiliki karakter."},
    {"MOBIL", "Kendaraan roda empat untuk mengangkut penumpang."},
    {"KAPAL", "Kendaraan yang berlayar di air."}
};

constexpr int kTotalRounds = 10;
constexpr int kThemeTransitionMs = 3000;
constexpr int kCompletionDisplayMs = 10000;
constexpr qsizetype kMaximumAiResponseBytes = 512 * 1024;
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

const QStringList kFallbackWords = {
    QStringLiteral("MANIS"), QStringLiteral("SENAM"),
    QStringLiteral("MATERI"), QStringLiteral("SERAT"),
    QStringLiteral("SATU"), QStringLiteral("SEMUT"),
    QStringLiteral("TIRAM"), QStringLiteral("SENI"),
    QStringLiteral("SERI"), QStringLiteral("SENIOR"),
    QStringLiteral("SETIA"), QStringLiteral("TERAS"),
    QStringLiteral("TENOR"), QStringLiteral("RATUS"),
    QStringLiteral("TEMAN"), QStringLiteral("TEMA"),
    QStringLiteral("TIRAS"), QStringLiteral("SERTA"),
    QStringLiteral("MINAT"), QStringLiteral("ARUS"),
    QStringLiteral("AMIN"), QStringLiteral("TANI"),
    QStringLiteral("SENAT"), QStringLiteral("SERUM"),
    QStringLiteral("MINTA"), QStringLiteral("SANTAI")
};

QString normalizeText(const QString &value)
{
    QString result = value.trimmed().toUpper();
    result.remove(QRegularExpression("[^A-Z0-9 ]"));
    result.replace(QRegularExpression("\\s+"), " ");
    return result;
}

QVariantMap defaultTtsSettings()
{
    return {
        {"roundSeconds", 300},
        {"wordCount", 5},
        {"collectionSeconds", 30},
        {"votingSeconds", 30},
        {"roundTransitionSeconds", 6},
        {"votingEnabled", true},
        {"preferredTheme", QString()},
        {"rewardRanges", QVariantMap{
            {"easy", QVariantList{5, 10}},
            {"medium", QVariantList{25, 50}},
            {"hard", QVariantList{75, 100}}
        }}
    };
}

QHash<QChar, int> letterCounts(const QString &value)
{
    QHash<QChar, int> counts;
    for (const QChar letter : value) {
        if (letter.isLetterOrNumber()) ++counts[letter];
    }
    return counts;
}

QString buildSharedLetterRack(const QVariantList &answers)
{
    QHash<QChar, int> maximumCounts;
    for (const QVariant &entry : answers) {
        const QString answer = normalizeText(
            entry.toMap().value("answer").toString());
        const QHash<QChar, int> counts = letterCounts(answer);
        for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
            maximumCounts[it.key()] =
                qMax(maximumCounts.value(it.key()), it.value());
        }
    }

    QVector<QChar> letters;
    for (auto it = maximumCounts.cbegin(); it != maximumCounts.cend(); ++it) {
        for (int count = 0; count < it.value(); ++count) {
            letters.push_back(it.key());
        }
    }

    QString rack;
    rack.reserve(letters.size());
    for (const QChar letter : letters) rack.append(letter);
    const QString original = rack;
    for (qsizetype index = letters.size() - 1; index > 0; --index) {
        const qsizetype selected = QRandomGenerator::global()->bounded(
            static_cast<quint32>(index + 1));
        letters.swapItemsAt(index, selected);
    }
    rack.clear();
    for (const QChar letter : letters) rack.append(letter);
    if (rack.size() > 1 && rack == original) {
        rack.append(rack.front());
        rack.remove(0, 1);
    }
    return rack;
}

bool canBuildAnswer(const QString &answer, const QString &rack)
{
    const QHash<QChar, int> rackCounts = letterCounts(rack);
    const QHash<QChar, int> answerCounts = letterCounts(answer);
    for (auto it = answerCounts.cbegin(); it != answerCounts.cend(); ++it) {
        if (it.value() > rackCounts.value(it.key())) return false;
    }
    return !answerCounts.isEmpty();
}

QString normalizedAiWord(const QString &value)
{
    const QString text = value.trimmed();
    if (!QRegularExpression(QStringLiteral("^\\p{L}+$"))
             .match(text).hasMatch()) {
        return {};
    }
    QString normalized = text.normalized(QString::NormalizationForm_KD).toUpper();
    normalized.remove(QRegularExpression(QStringLiteral("[^A-Z]")));
    return normalized;
}

QString scrambleRack(QString rack)
{
    QVector<QChar> letters;
    letters.reserve(rack.size());
    for (const QChar letter : rack) letters.push_back(letter);
    const QString original = rack;
    for (qsizetype index = letters.size() - 1; index > 0; --index) {
        const qsizetype selected = QRandomGenerator::global()->bounded(
            static_cast<quint32>(index + 1));
        letters.swapItemsAt(index, selected);
    }
    rack.clear();
    for (const QChar letter : letters) rack.append(letter);
    if (rack.size() > 1 && rack == original) {
        rack.append(rack.front());
        rack.remove(0, 1);
    }
    return rack;
}

bool sharesLetter(const QString &first, const QString &second)
{
    for (const QChar letter : first) {
        if (second.contains(letter)) return true;
    }
    return false;
}

struct CrosswordCell
{
    int row = 0;
    int col = 0;
    QChar letter;
};

struct WordPlacement
{
    int wordIndex = 0;
    int row = 0;
    int col = 0;
    bool down = false;
    QVector<CrosswordCell> cells;
};

struct PlacementCandidate
{
    int row = 0;
    int col = 0;
    bool down = false;
    int crossings = 0;
};

bool occupiedAt(
    const QVector<WordPlacement> &placements,
    int row,
    int col)
{
    for (const WordPlacement &placement : placements) {
        for (const CrosswordCell &cell : placement.cells) {
            if (cell.row == row && cell.col == col) return true;
        }
    }
    return false;
}

int canPlaceWord(
    const QString &word,
    int row,
    int col,
    bool down,
    const QVector<WordPlacement> &placements)
{
    constexpr int size = 21;
    const int rowStep = down ? 1 : 0;
    const int colStep = down ? 0 : 1;
    int crossings = 0;

    for (qsizetype index = 0; index < word.size(); ++index) {
        const int currentRow = row + rowStep * static_cast<int>(index);
        const int currentCol = col + colStep * static_cast<int>(index);
        if (currentRow < 0 || currentCol < 0 ||
            currentRow >= size || currentCol >= size) {
            return -1;
        }

        QVector<int> crossingPlacements;
        for (qsizetype placementIndex = 0;
             placementIndex < placements.size(); ++placementIndex) {
            const WordPlacement &placement = placements.at(placementIndex);
            for (const CrosswordCell &cell : placement.cells) {
                if (cell.row != currentRow || cell.col != currentCol) continue;
                if (cell.letter != word.at(index) || placement.down == down) {
                    return -1;
                }
                crossingPlacements.push_back(static_cast<int>(placementIndex));
            }
        }
        if (!crossingPlacements.isEmpty()) ++crossings;

        const QVector<QPair<int, int>> sideCells = down
            ? QVector<QPair<int, int>>{{currentRow, currentCol - 1},
                                       {currentRow, currentCol + 1}}
            : QVector<QPair<int, int>>{{currentRow - 1, currentCol},
                                       {currentRow + 1, currentCol}};
        for (const auto &side : sideCells) {
            if (side.first < 0 || side.second < 0 ||
                side.first >= size || side.second >= size ||
                !occupiedAt(placements, side.first, side.second)) {
                continue;
            }
            bool belongsToCrossing = false;
            for (const int placementIndex : crossingPlacements) {
                const WordPlacement &placement = placements.at(placementIndex);
                belongsToCrossing = std::any_of(
                    placement.cells.cbegin(), placement.cells.cend(),
                    [&side](const CrosswordCell &cell) {
                        return cell.row == side.first && cell.col == side.second;
                    });
                if (belongsToCrossing) break;
            }
            if (!belongsToCrossing) return -1;
        }
    }

    for (const auto &outside : {
             QPair<int, int>{row - rowStep, col - colStep},
             QPair<int, int>{row + rowStep * static_cast<int>(word.size()),
                             col + colStep * static_cast<int>(word.size())}}) {
        if (outside.first >= 0 && outside.second >= 0 &&
            outside.first < size && outside.second < size &&
            occupiedAt(placements, outside.first, outside.second)) {
            return -1;
        }
    }
    return crossings;
}

QVariantMap buildCrossword(QVariantList &entries)
{
    constexpr int size = 21;
    const int center = size / 2;
    QVector<WordPlacement> placements;

    const auto candidatesFor = [&entries, center](
                                   int wordIndex,
                                   const QVector<WordPlacement> &current) {
        const QString answer =
            entries.at(wordIndex).toMap().value("answer").toString();
        QVector<PlacementCandidate> candidates;
        if (current.isEmpty()) {
            candidates.push_back({
                center,
                center - static_cast<int>(answer.size() / 2),
                false,
                0
            });
            return candidates;
        }

        for (const WordPlacement &placement : current) {
            const bool down = !placement.down;
            for (qsizetype letterIndex = 0;
                 letterIndex < answer.size(); ++letterIndex) {
                for (const CrosswordCell &cell : placement.cells) {
                    if (answer.at(letterIndex) != cell.letter) continue;
                    const int row = down
                        ? cell.row - static_cast<int>(letterIndex)
                        : cell.row;
                    const int col = down
                        ? cell.col
                        : cell.col - static_cast<int>(letterIndex);
                    const int crossings =
                        canPlaceWord(answer, row, col, down, current);
                    if (crossings > 0) {
                        candidates.push_back({row, col, down, crossings});
                    }
                }
            }
        }
        std::sort(candidates.begin(), candidates.end(),
                  [](const PlacementCandidate &left,
                     const PlacementCandidate &right) {
            if (left.crossings != right.crossings) {
                return left.crossings > right.crossings;
            }
            if (left.row != right.row) return left.row < right.row;
            if (left.col != right.col) return left.col < right.col;
            return left.down < right.down;
        });
        candidates.erase(std::unique(
            candidates.begin(), candidates.end(),
            [](const PlacementCandidate &left, const PlacementCandidate &right) {
                return left.row == right.row && left.col == right.col &&
                       left.down == right.down;
            }), candidates.end());
        return candidates;
    };

    std::function<bool(int)> placeWord = [&](int wordIndex) {
        if (wordIndex >= entries.size()) return true;
        const QString answer =
            entries.at(wordIndex).toMap().value("answer").toString();
        for (const PlacementCandidate &candidate :
             candidatesFor(wordIndex, placements)) {
            if (canPlaceWord(answer, candidate.row, candidate.col,
                             candidate.down, placements) < 0) {
                continue;
            }
            WordPlacement placement{
                wordIndex, candidate.row, candidate.col, candidate.down, {}
            };
            const int rowStep = candidate.down ? 1 : 0;
            const int colStep = candidate.down ? 0 : 1;
            for (qsizetype index = 0; index < answer.size(); ++index) {
                placement.cells.push_back({
                    candidate.row + rowStep * static_cast<int>(index),
                    candidate.col + colStep * static_cast<int>(index),
                    answer.at(index)
                });
            }
            placements.push_back(placement);
            if (placeWord(wordIndex + 1)) return true;
            placements.pop_back();
        }
        return false;
    };

    if (entries.isEmpty() || !placeWord(0)) return {};

    QHash<int, int> startingNumbers;
    int nextNumber = 1;
    for (const WordPlacement &placement : placements) {
        const int key = placement.row * size + placement.col;
        if (!startingNumbers.contains(key)) {
            startingNumbers.insert(key, nextNumber++);
        }
        QVariantMap entry = entries.at(placement.wordIndex).toMap();
        entry.insert("number", startingNumbers.value(key));
        entry.insert("direction", placement.down ? "down" : "across");
        entry.insert("length", entry.value("answer").toString().size());
        entries[placement.wordIndex] = entry;
    }

    struct OccupiedCell
    {
        QChar letter;
        QVariantList wordIndexes;
    };
    QHash<int, OccupiedCell> occupied;
    for (const WordPlacement &placement : placements) {
        for (qsizetype index = 0; index < placement.cells.size(); ++index) {
            const CrosswordCell &cell = placement.cells.at(index);
            const int key = cell.row * size + cell.col;
            OccupiedCell current = occupied.value(key);
            current.letter = cell.letter;
            current.wordIndexes.push_back(QVariantMap{
                {"wordIndex", placement.wordIndex},
                {"index", static_cast<int>(index)}
            });
            occupied.insert(key, current);
        }
    }

    int minRow = size;
    int maxRow = 0;
    int minCol = size;
    int maxCol = 0;
    for (auto it = occupied.cbegin(); it != occupied.cend(); ++it) {
        const int row = it.key() / size;
        const int col = it.key() % size;
        minRow = qMin(minRow, row);
        maxRow = qMax(maxRow, row);
        minCol = qMin(minCol, col);
        maxCol = qMax(maxCol, col);
    }

    QVariantList gridWords;
    for (const WordPlacement &placement : placements) {
        QVariantMap entry = entries.at(placement.wordIndex).toMap();
        entry.insert("startRow", placement.row - minRow + 1);
        entry.insert("startCol", placement.col - minCol + 1);
        entries[placement.wordIndex] = entry;
        gridWords.push_back(QVariantMap{
            {"number", entry.value("number")},
            {"direction", entry.value("direction")},
            {"startRow", entry.value("startRow")},
            {"startCol", entry.value("startCol")},
            {"length", entry.value("length")}
        });
    }

    QVariantList cells;
    for (int row = minRow; row <= maxRow; ++row) {
        for (int col = minCol; col <= maxCol; ++col) {
            const int key = row * size + col;
            if (!occupied.contains(key)) continue;
            const OccupiedCell cell = occupied.value(key);
            cells.push_back(QVariantMap{
                {"row", row - minRow + 1},
                {"col", col - minCol + 1},
                {"letter", QString(cell.letter)},
                {"number", startingNumbers.value(key)},
                {"wordIndexes", cell.wordIndexes}
            });
        }
    }
    return {
        {"rows", maxRow - minRow + 1},
        {"cols", maxCol - minCol + 1},
        {"cells", cells},
        {"words", gridWords}
    };
}

} // namespace

TtsEngine::TtsEngine(QObject *parent)
    : QObject(parent)
{
    settings_ = defaultTtsSettings();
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
        } else if (status_ == "round_transition" && active_) {
            if (pendingAnswers_.isEmpty()) {
                advanceRound();
            } else {
                phaseTimer_.start(250);
            }
        }
    });
    completionTimer_.setSingleShot(true);
    connect(&completionTimer_, &QTimer::timeout, this, [this] {
        if (status_ != "completed") return;
        status_ = "idle";
        theme_.clear();
        answers_.clear();
        pendingAnswers_.clear();
        sharedLetters_.clear();
        grid_.clear();
        leaderboard_.clear();
        leaderboardScores_.clear();
        leaderboardSolved_.clear();
        lastWinner_.clear();
        round_ = 0;
        emit stateChanged();
    });
}

void TtsEngine::setGeminiCredentials(
    const QString &apiKey,
    const QString &model)
{
    geminiApiKey_ = apiKey.trimmed();
    geminiModel_ = model.trimmed();
}

QVariantMap TtsEngine::parseAiPuzzleResponse(
    const QByteArray &responseBody,
    const QStringList &excludedAnswers,
    int requiredWordCount)
{
    const auto fail = [](const char *message) -> void {
        throw std::runtime_error(message);
    };
    if (responseBody.isEmpty() ||
        responseBody.size() > kMaximumAiResponseBytes ||
        requiredWordCount < 5 || requiredWordCount > 8) {
        fail("Gemini TTS puzzle response is empty or outside limits.");
    }

    QJsonParseError responseError;
    const QJsonDocument response =
        QJsonDocument::fromJson(responseBody, &responseError);
    if (responseError.error != QJsonParseError::NoError ||
        !response.isObject()) {
        fail("Gemini TTS response is not valid JSON.");
    }
    const QJsonArray candidates =
        response.object().value("candidates").toArray();
    if (candidates.isEmpty()) {
        fail("Gemini did not return a TTS puzzle candidate.");
    }
    QString output;
    const QJsonArray parts = candidates.first().toObject()
        .value("content").toObject().value("parts").toArray();
    for (const QJsonValue &part : parts) {
        if (part.isObject()) output += part.toObject().value("text").toString();
    }
    output.remove(QRegularExpression(
        QStringLiteral("```(?:json)?"),
        QRegularExpression::CaseInsensitiveOption));
    const qsizetype objectStart = output.indexOf(QLatin1Char('{'));
    const qsizetype objectEnd = output.lastIndexOf(QLatin1Char('}'));
    if (objectStart < 0 || objectEnd < objectStart) {
        fail("Gemini output does not contain a puzzle object.");
    }

    QJsonParseError puzzleError;
    const QJsonDocument puzzleDocument = QJsonDocument::fromJson(
        output.mid(objectStart, objectEnd - objectStart + 1).toUtf8(),
        &puzzleError);
    if (puzzleError.error != QJsonParseError::NoError ||
        !puzzleDocument.isObject()) {
        fail("Gemini TTS puzzle object is invalid.");
    }
    const QJsonObject puzzle = puzzleDocument.object();
    const QString rawRack = puzzle.value("letters").toString().trimmed();
    const QString rack = normalizedAiWord(rawRack);
    if (rack.size() < 4 || rack.size() > 10) {
        fail("Gemini TTS rack must contain 4 to 10 letters.");
    }

    QSet<QString> excluded;
    for (const QString &answer : excludedAnswers) {
        const QString normalized = normalizedAiWord(answer);
        if (!normalized.isEmpty()) excluded.insert(normalized);
    }
    QSet<QString> seen;
    QVariantList words;
    const QRegularExpression htmlTag(QStringLiteral("<[^>]*>"));
    const QRegularExpression controls(QStringLiteral("[\\x00-\\x1F\\x7F]"));
    for (const QJsonValue &value : puzzle.value("words").toArray()) {
        QString rawAnswer;
        QString clue;
        if (value.isString()) {
            rawAnswer = value.toString();
        } else if (value.isObject()) {
            const QJsonObject word = value.toObject();
            rawAnswer = word.value("word").toString();
            if (rawAnswer.isEmpty()) rawAnswer = word.value("answer").toString();
            clue = word.value("clue").toString();
        } else {
            continue;
        }

        const QString answer = normalizedAiWord(rawAnswer);
        if (answer.size() < 3 || answer.size() > rack.size() ||
            seen.contains(answer) || excluded.contains(answer) ||
            !canBuildAnswer(answer, rack)) {
            continue;
        }

        clue.replace(htmlTag, QStringLiteral(" "));
        clue.replace(controls, QStringLiteral(" "));
        clue = clue.simplified();
        if (clue.size() > 120) clue.truncate(120);
        QString normalizedClue = clue.toUpper();
        normalizedClue.remove(QRegularExpression(QStringLiteral("[^A-Z]")));
        if (normalizedClue.contains(answer)) clue.clear();

        seen.insert(answer);
        words.push_back(QVariantMap{
            {"answer", answer},
            {"clue", clue}
        });
        if (words.size() >= 48) break;
    }
    if (words.size() < requiredWordCount) {
        fail("Gemini returned too few valid, unique TTS answers.");
    }
    return {
        {"letters", rack},
        {"words", words}
    };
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
    completionTimer_.stop();
    phaseTimer_.stop();
    sessionId_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
    theme_ = selectedTheme;
    themeSource_ = "host";
    themeOptions_.clear();
    suggestions_.clear();
    themeVotes_.clear();
    themeWinners_.clear();
    themeTally_.clear();
    active_ = true;
    paused_ = false;
    pausedStatus_.clear();
    status_ = "round_playing";
    round_ = 1;
    leaderboardScores_.clear();
    leaderboardSolved_.clear();
    leaderboard_.clear();
    lastWinner_.clear();
    pendingAnswers_.clear();
    usedAnswers_.clear();
    if (!beginRound()) {
        emit stateChanged();
        return {false, "tts_crossword_generation_failed",
                "Grid crossword tidak dapat dibuat untuk tema ini."};
    }
    emit stateChanged();
    return {true, {}, "Game TTS dimulai."};
}

TtsOperation TtsEngine::startThemeSession()
{
    if (active_) {
        return {false, "tts_already_active", "Game TTS sedang berjalan."};
    }
    completionTimer_.stop();
    timer_.stop();
    phaseTimer_.stop();
    sessionId_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
    active_ = true;
    paused_ = false;
    pausedStatus_.clear();
    status_ = "theme_collecting";
    theme_.clear();
    themeSource_ = "community";
    themeOptions_.clear();
    themeWinners_.clear();
    suggestions_.clear();
    themeVotes_.clear();
    themeTally_.clear();
    round_ = 0;
    roundExpired_ = false;
    secondsRemaining_ = 0;
    answers_.clear();
    pendingAnswers_.clear();
    usedAnswers_.clear();
    sharedLetters_.clear();
    grid_.clear();
    leaderboard_.clear();
    leaderboardScores_.clear();
    leaderboardSolved_.clear();
    lastWinner_.clear();
    phaseTimer_.start(settings_.value("collectionSeconds").toInt() * 1000);
    emit stateChanged();
    return {true, {}, "Pengumpulan tema TTS dimulai."};
}

TtsOperation TtsEngine::configureSettings(const QVariantMap &settings)
{
    if (active_) {
        return {false, "tts_settings_active",
                "Pengaturan hanya dapat diubah sebelum sesi TTS dimulai."};
    }

    static const QStringList allowedKeys = {
        "roundSeconds",
        "wordCount",
        "collectionSeconds",
        "votingSeconds",
        "roundTransitionSeconds",
        "votingEnabled",
        "preferredTheme",
        "rewardRanges"
    };
    QVariantMap updated = settings_;
    for (auto it = settings.cbegin(); it != settings.cend(); ++it) {
        if (!allowedKeys.contains(it.key())) {
            return {false, "tts_invalid_settings",
                    "Pengaturan TTS berisi bidang yang tidak didukung."};
        }
        updated.insert(it.key(), it.value());
    }

    const auto validInteger = [&updated](
        const QString &key, int minimum, int maximum) {
        bool converted = false;
        const double value = updated.value(key).toDouble(&converted);
        return converted && std::isfinite(value) &&
               std::floor(value) == value &&
               value >= minimum && value <= maximum;
    };
    if (!validInteger("roundSeconds", 10, 3600) ||
        !validInteger("collectionSeconds", 5, 300) ||
        !validInteger("votingSeconds", 5, 300) ||
        !validInteger("roundTransitionSeconds", 3, 15)) {
        return {false, "tts_invalid_settings",
                "Durasi TTS berada di luar rentang yang didukung."};
    }
    if (!validInteger("wordCount", 5, 8)) {
        return {false, "tts_invalid_settings",
                "Jumlah kata TTS harus berada di antara 5 dan 8."};
    }
    for (const QString &key : {
             QStringLiteral("roundSeconds"),
             QStringLiteral("wordCount"),
             QStringLiteral("collectionSeconds"),
             QStringLiteral("votingSeconds"),
             QStringLiteral("roundTransitionSeconds")}) {
        updated.insert(key, static_cast<int>(updated.value(key).toDouble()));
    }

    const QVariant votingEnabled = updated.value("votingEnabled");
    if (votingEnabled.metaType().id() != QMetaType::Bool) {
        return {false, "tts_invalid_settings",
                "Status voting harus berupa true atau false."};
    }

    const QVariant preferredTheme = updated.value("preferredTheme");
    if (preferredTheme.metaType().id() != QMetaType::QString) {
        return {false, "tts_invalid_settings", "Tema pilihan harus berupa teks."};
    }
    const QString preferred = preferredTheme.toString().trimmed();
    const QString canonical = preferred.isEmpty()
        ? QString()
        : canonicalTheme(preferred);
    if (!preferred.isEmpty() && canonical.isEmpty()) {
        return {false, "tts_unsupported_theme",
                "Tema pilihan tidak tersedia di bank TTS."};
    }
    updated.insert("preferredTheme", canonical);

    const QVariant rangesValue = updated.value("rewardRanges");
    if (rangesValue.metaType().id() != QMetaType::QVariantMap) {
        return {false, "tts_invalid_settings", "Rentang reward TTS tidak valid."};
    }
    const QVariantMap ranges = rangesValue.toMap();
    QVariantMap normalizedRanges;
    for (const QString &difficulty : {QStringLiteral("easy"),
                                      QStringLiteral("medium"),
                                      QStringLiteral("hard")}) {
        const QVariantList range = ranges.value(difficulty).toList();
        if (range.size() != 2) {
            return {false, "tts_invalid_settings",
                    "Setiap tingkat kesulitan harus memiliki batas reward."};
        }
        bool minimumOk = false;
        bool maximumOk = false;
        const double minimumValue = range.at(0).toDouble(&minimumOk);
        const double maximumValue = range.at(1).toDouble(&maximumOk);
        if (!minimumOk || !maximumOk ||
            std::floor(minimumValue) != minimumValue ||
            std::floor(maximumValue) != maximumValue ||
            minimumValue < 1 || maximumValue < minimumValue ||
            maximumValue > 1000) {
            return {false, "tts_invalid_settings",
                    "Rentang reward TTS harus berada di antara 1 dan 1000."};
        }
        normalizedRanges.insert(
            difficulty,
            QVariantList{
                static_cast<int>(minimumValue),
                static_cast<int>(maximumValue)
            });
    }

    for (const QString &difficulty : ranges.keys()) {
        if (difficulty != "easy" && difficulty != "medium" &&
            difficulty != "hard") {
            return {false, "tts_invalid_settings",
                    "Tingkat kesulitan reward TTS tidak dikenal."};
        }
    }
    updated.insert("rewardRanges", normalizedRanges);
    settings_ = updated;
    emit stateChanged();
    return {true, {}, "Pengaturan TTS berhasil diperbarui."};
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
    const QString preferredTheme =
        settings_.value("preferredTheme").toString();
    if (!preferredTheme.isEmpty()) {
        return selectTheme(preferredTheme);
    }
    if (!settings_.value("votingEnabled").toBool()) {
        const QString selected = themeOptions_.at(
            QRandomGenerator::global()->bounded(
                static_cast<int>(themeOptions_.size())));
        themeWinners_ = {selected};
        beginThemeTransition(selected, themeWinners_, themeTally_, "community");
        return {true, {}, "Tema TTS dipilih tanpa voting."};
    }
    status_ = "voting";
    phaseTimer_.start(settings_.value("votingSeconds").toInt() * 1000);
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
    if (!active_ && status_ != "completed") {
        return {false, "tts_not_active", "Game TTS tidak sedang berjalan."};
    }
    cancelAiPuzzleRequest();
    timer_.stop();
    phaseTimer_.stop();
    completionTimer_.stop();
    active_ = false;
    paused_ = false;
    pausedStatus_.clear();
    geminiApiKey_.clear();
    geminiModel_.clear();
    status_ = "idle";
    sessionId_.clear();
    answers_.clear();
    sharedLetters_.clear();
    grid_.clear();
    lastWinner_.clear();
    pendingAnswers_.clear();
    emit stateChanged();
    return {true, {}, "Game TTS dihentikan."};
}

TtsOperation TtsEngine::reset()
{
    cancelAiPuzzleRequest();
    timer_.stop();
    phaseTimer_.stop();
    completionTimer_.stop();
    active_ = false;
    paused_ = false;
    pausedStatus_.clear();
    geminiApiKey_.clear();
    geminiModel_.clear();
    status_ = "idle";
    sessionId_.clear();
    theme_.clear();
    themeSource_.clear();
    themeOptions_.clear();
    themeWinners_.clear();
    suggestions_.clear();
    themeVotes_.clear();
    themeTally_.clear();
    round_ = 0;
    secondsRemaining_ = 0;
    roundExpired_ = false;
    answers_.clear();
    usedAnswers_.clear();
    sharedLetters_.clear();
    grid_.clear();
    leaderboard_.clear();
    leaderboardScores_.clear();
    leaderboardSolved_.clear();
    lastWinner_.clear();
    pendingAnswers_.clear();
    emit stateChanged();
    return {true, {}, "Game TTS direset."};
}

TtsOperation TtsEngine::pause()
{
    if (!active_ || paused_ ||
        (status_ != "round_playing" && status_ != "round_generating")) {
        return {false, "tts_cannot_pause", "Game TTS tidak dapat dijeda."};
    }
    pausedStatus_ = status_;
    paused_ = true;
    status_ = "paused";
    if (pausedStatus_ == "round_playing") timer_.stop();
    emit stateChanged();
    return {true, {}, "Game TTS dijeda."};
}

TtsOperation TtsEngine::resume()
{
    if (!active_ || !paused_) {
        return {false, "tts_cannot_resume", "Game TTS tidak dijeda."};
    }
    paused_ = false;
    status_ = pausedStatus_;
    pausedStatus_.clear();
    if (status_ == "round_playing") timer_.start();
    else if (status_ == "round_transition") {
        phaseTimer_.start(
            settings_.value("roundTransitionSeconds").toInt() * 1000);
    }
    emit stateChanged();
    return {true, {}, "Game TTS dilanjutkan."};
}

TtsOperation TtsEngine::nextRound()
{
    if (!active_ ||
        (status_ != "round_playing" && status_ != "round_transition")) {
        return {false, "tts_not_active", "Game TTS tidak aktif."};
    }
    if (!pendingAnswers_.isEmpty()) {
        return {false, "tts_rewards_pending",
                "Tunggu konfirmasi hadiah sebelum melanjutkan ronde."};
    }
    if (round_ >= kTotalRounds && status_ == "round_playing") {
        return {false, "tts_round_limit", "Semua ronde TTS telah dimainkan."};
    }
    timer_.stop();
    phaseTimer_.stop();
    status_ = "round_transition";
    return advanceRound();
}

TtsOperation TtsEngine::regenerateRound()
{
    if (!active_ || status_ != "round_playing" || round_ <= 0) {
        return {false, "tts_cannot_regenerate",
                "Puzzle hanya dapat dibuat ulang saat ronde berjalan."};
    }
    const bool hasSolvedAnswer = std::any_of(
        answers_.cbegin(), answers_.cend(), [](const QVariant &entry) {
            return entry.toMap().value("solved").toBool();
        });
    if (hasSolvedAnswer) {
        return {false, "tts_round_has_solved_answers",
                "Puzzle tidak dapat dibuat ulang setelah ada jawaban benar."};
    }
    if (!pendingAnswers_.isEmpty()) {
        return {false, "tts_rewards_pending",
                "Tunggu konfirmasi hadiah sebelum membuat ulang puzzle."};
    }

    timer_.stop();
    phaseTimer_.stop();
    if (!beginRound()) {
        emit stateChanged();
        return {false, "tts_crossword_generation_failed",
                "Puzzle pengganti tidak dapat dibuat."};
    }
    emit stateChanged();
    return {true, {}, "Puzzle ronde berhasil dibuat ulang."};
}

TtsOperation TtsEngine::advanceRound()
{
    if (!active_ || status_ != "round_transition") {
        return {false, "tts_not_transitioning", "Ronde TTS belum selesai."};
    }
    if (!pendingAnswers_.isEmpty()) {
        phaseTimer_.start(250);
        return {false, "tts_rewards_pending",
                "Ronde menunggu konfirmasi hadiah poin."};
    }
    phaseTimer_.stop();
    if (round_ >= kTotalRounds) {
        completeSession();
        return {true, {}, "Semua ronde TTS selesai."};
    }
    ++round_;
    if (!beginRound()) {
        emit stateChanged();
        return {false, "tts_crossword_generation_failed",
                "Grid crossword tidak dapat dibuat untuk ronde berikutnya."};
    }
    emit stateChanged();
    return {true, {}, "Ronde TTS berikutnya dimulai."};
}

void TtsEngine::completeSession()
{
    timer_.stop();
    phaseTimer_.stop();
    active_ = false;
    paused_ = false;
    pausedStatus_.clear();
    geminiApiKey_.clear();
    geminiModel_.clear();
    status_ = "completed";
    completionTimer_.start(kCompletionDisplayMs);
    emit stateChanged();
}

TtsAnswerResult TtsEngine::processChatAnswer(
    const QString &username,
    const QString &message)
{
    const TtsAnswerResult answer = prepareChatAnswer(username, message);
    if (!answer.correct || !commitChatAnswer(answer)) {
        return {};
    }
    return answer;
}

TtsAnswerResult TtsEngine::prepareChatAnswer(
    const QString &username,
    const QString &message)
{
    if (!active_ || paused_ || status_ != "round_playing") {
        return {};
    }
    const QString normalizedMessage = normalizedAnswer(message);
    for (const QVariant &entry : answers_) {
        const QVariantMap answer = entry.toMap();
        if (answer.value("solved").toBool()) continue;
        const QString expected = answer.value("answer").toString();
        if (normalizedMessage != normalizeText(expected) ||
            !canBuildAnswer(normalizedMessage, sharedLetters_)) {
            continue;
        }

        const QString wordId = answer.value("wordId").toString();
        if (pendingAnswers_.contains(wordId)) {
            return {};
        }
        const TtsAnswerResult result{
            true,
            username,
            expected,
            answer.value("points").toInt(),
            wordId,
            theme_,
            round_,
            sessionId_
        };
        pendingAnswers_.insert(wordId, result);
        return result;
    }
    return {};
}

bool TtsEngine::commitChatAnswer(const TtsAnswerResult &answer)
{
    const auto pending = pendingAnswers_.constFind(answer.wordId);
    if (!answer.correct || answer.wordId.isEmpty() ||
        pending == pendingAnswers_.cend() ||
        pending->username != answer.username ||
        pending->answer != answer.answer ||
        pending->round != answer.round ||
        pending->theme != answer.theme ||
        pending->sessionId != answer.sessionId ||
        answer.round != round_ ||
        answer.theme != theme_ ||
        answer.sessionId != sessionId_ ||
        !active_ ||
        (status_ != "round_playing" && status_ != "round_transition" &&
         !(status_ == "paused" && pausedStatus_ == "round_playing"))) {
        return false;
    }

    bool answerFound = false;
    for (qsizetype index = 0; index < answers_.size(); ++index) {
        QVariantMap word = answers_.at(index).toMap();
        if (word.value("wordId").toString() != answer.wordId ||
            word.value("solved").toBool()) {
            continue;
        }
        word.insert("solved", true);
        word.insert("solvedBy", answer.username);
        answers_[index] = word;
        answerFound = true;
        break;
    }
    if (!answerFound) {
        pendingAnswers_.remove(answer.wordId);
        return false;
    }
    pendingAnswers_.remove(answer.wordId);

    const int score =
        leaderboardScores_.value(answer.username, 0) + answer.points;
    leaderboardScores_.insert(answer.username, score);
    leaderboardSolved_.insert(
        answer.username,
        leaderboardSolved_.value(answer.username, 0) + 1);
    lastWinner_ = {
        {"username", answer.username},
        {"answer", answer.answer},
        {"points", answer.points},
        {"round", answer.round},
        {"wordId", answer.wordId}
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
    const bool allSolved = std::all_of(
        answers_.cbegin(), answers_.cend(), [](const QVariant &candidate) {
            return candidate.toMap().value("solved").toBool();
        });
    if (allSolved) {
        timer_.stop();
        if (status_ == "paused") {
            phaseTimer_.stop();
            pausedStatus_ = "round_transition";
        } else {
            phaseTimer_.start(
                settings_.value("roundTransitionSeconds").toInt() * 1000);
            status_ = "round_transition";
        }
        roundExpired_ = false;
    }
    emit stateChanged();
    return true;
}

void TtsEngine::cancelChatAnswer(const TtsAnswerResult &answer)
{
    const auto pending = pendingAnswers_.constFind(answer.wordId);
    if (pending != pendingAnswers_.cend() &&
        pending->username == answer.username &&
        pending->round == answer.round &&
        pending->theme == answer.theme &&
        pending->sessionId == answer.sessionId) {
        pendingAnswers_.remove(answer.wordId);
    }
}

bool TtsEngine::isActive() const
{
    return active_;
}

QVariantMap TtsEngine::settings() const
{
    return settings_;
}

bool TtsEngine::hasVisibleState() const
{
    return active_ || status_ == "completed";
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
        {"sharedLetters", sharedLetters_},
        {"roundWordSource", roundWordSource_},
        {"settings", settings_},
        {"leaderboard", leaderboard_},
        {"lastWinner", lastWinner_}
    };
}

QVariantMap TtsEngine::overlayState() const
{
    const int phaseSeconds =
        qMax(0, (phaseTimer_.remainingTime() + 999) / 1000);
    if (status_ == "round_generating") {
        return {
            {"mode", QStringLiteral("tts")},
            {"type", QStringLiteral("tts_round_generating")},
            {"title", QStringLiteral("MENYIAPKAN CROSSWORD")},
            {"status", status_},
            {"theme", theme_},
            {"round", round_},
            {"totalRounds", kTotalRounds},
            {"words", QVariantList{}},
            {"grid", QVariant()},
            {"sharedLetters", QString()},
            {"timer", 0},
            {"roundDuration", settings_.value("roundSeconds")},
            {"roundWordSource", roundWordSource_},
            {"statusMessage", roundStatusMessage_}
        };
    }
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
    if (status_ == "round_error") {
        return {
            {"mode", QStringLiteral("tts")},
            {"type", QStringLiteral("tts_error")},
            {"error", QStringLiteral("Grid crossword tidak dapat dibuat untuk ronde ini.")},
            {"status", status_},
            {"statusMessage", roundStatusMessage_}
        };
    }
    if (status_ == "completed") {
        int totalSolved = 0;
        for (auto it = leaderboardSolved_.cbegin();
             it != leaderboardSolved_.cend(); ++it) {
            totalSolved += it.value();
        }
        return {
            {"mode", QStringLiteral("tts")},
            {"type", QStringLiteral("tts_complete")},
            {"status", status_},
            {"title", QStringLiteral("TEMA SELESAI")},
            {"theme", theme_},
            {"round", round_},
            {"totalRounds", kTotalRounds},
            {"totalSolved", totalSolved},
            {"winner", leaderboard_.isEmpty()
                 ? QVariant()
                 : QVariant(leaderboard_.first())},
            {"leaderboard", leaderboard_},
            {"words", QVariantList{}},
            {"grid", QVariant()},
            {"sharedLetters", QString()},
            {"solvedCount", totalSolved},
            {"totalWords", 0},
            {"timer", 0},
            {"roundExpired", roundExpired_}
        };
    }

    const bool revealAnswers = roundExpired_;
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
            {"wordId", word.value("wordId")},
            {"number", word.value("number", number)},
            {"direction", word.value("direction")},
            {"startRow", word.value("startRow")},
            {"startCol", word.value("startCol")},
            {"length", answer.size()},
            {"clue", word.value("clue")},
            {"points", word.value("points")},
            {"solved", solved},
            {"solvedBy", word.value("solvedBy")}
        };
        if (solved || revealAnswers) publicWord.insert("answer", answer);
        words.push_back(publicWord);
    }

    QVariantMap publicGrid;
    if (!grid_.isEmpty()) {
        QVariantList cells;
        const QVariantList gridCells = grid_.value("cells").toList();
        for (const QVariant &entry : gridCells) {
            const QVariantMap cell = entry.toMap();
            const QVariantList wordIndexes = cell.value("wordIndexes").toList();
            QString letter;
            bool solved = false;
            for (const QVariant &indexEntry : wordIndexes) {
                const QVariantMap index = indexEntry.toMap();
                const int wordIndex = index.value("wordIndex").toInt();
                if (wordIndex < 0 || wordIndex >= answers_.size()) continue;
                const QVariantMap word = answers_.at(wordIndex).toMap();
                const bool wordSolved = word.value("solved").toBool();
                solved = solved || wordSolved;
                if (!letter.isEmpty() || (!wordSolved && !revealAnswers)) continue;
                const QString answer = word.value("answer").toString();
                const int letterIndex = index.value("index").toInt();
                if (letterIndex >= 0 && letterIndex < answer.size()) {
                    letter = answer.mid(letterIndex, 1);
                }
            }
            QVariantMap publicCell{
                {"row", cell.value("row")},
                {"col", cell.value("col")},
                {"number", cell.value("number")},
                {"letter", letter},
                {"solved", solved},
                {"wordIndexes", wordIndexes}
            };
            if (revealAnswers) publicCell.insert("revealed", true);
            cells.push_back(publicCell);
        }
        publicGrid = {
            {"rows", grid_.value("rows")},
            {"cols", grid_.value("cols")},
            {"cells", cells}
        };
    }

    QString type = QStringLiteral("tts_round");
    if (status_ == "paused") type = QStringLiteral("tts_paused");
    else if (status_ == "round_transition") type = QStringLiteral("tts_round_complete");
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
        {"grid", publicGrid.isEmpty() ? QVariant() : QVariant(publicGrid)},
        {"sharedLetters", sharedLetters_},
        {"solvedCount", solvedCount},
        {"totalWords", words.size()},
        {"leaderboard", leaderboard_},
        {"lastWinner", lastWinner_},
        {"answer", lastWinner_.value("answer")},
        {"solvedBy", lastWinner_.value("username")},
        {"points", lastWinner_.value("points")},
        {"roundExpired", revealAnswers},
        {"roundWordSource", roundWordSource_},
        {"timer", status_ == "round_transition" ? phaseSeconds : secondsRemaining_},
        {"roundDuration", settings_.value("roundSeconds")},
        {"transitionDuration", phaseSeconds},
        {"pausedPhase", status_ == "paused" ? pausedStatus_ : QString()},
        {"statusMessage", roundStatusMessage_.isEmpty()
             ? QStringLiteral("Jawab kata berdasarkan petunjuk di live chat.")
             : roundStatusMessage_}
    };
}

void TtsEngine::onTick()
{
    if (!active_ || paused_) return;
    if (secondsRemaining_ > 0) --secondsRemaining_;
    if (secondsRemaining_ == 0) {
        status_ = "round_transition";
        roundExpired_ = true;
        timer_.stop();
        phaseTimer_.start(
            settings_.value("roundTransitionSeconds").toInt() * 1000);
    }
    emit stateChanged();
}

bool TtsEngine::beginRound()
{
    cancelAiPuzzleRequest();
    answers_.clear();
    grid_.clear();
    sharedLetters_.clear();
    lastWinner_.clear();
    roundExpired_ = false;
    if (!geminiApiKey_.isEmpty() && !geminiModel_.isEmpty()) {
        return requestAiPuzzle();
    }
    roundStatusMessage_ =
        "AI TTS tidak dikonfigurasi; menggunakan bank kata lokal.";
    return beginFallbackRound();
}

bool TtsEngine::beginFallbackRound()
{
    const QVariantList words = selectWords(theme_);
    const QString rack = buildSharedLetterRack(words);
    if (words.size() != settings_.value("wordCount").toInt() ||
        rack.size() < 4 || rack.size() > 10) {
        timer_.stop();
        status_ = "round_error";
        return false;
    }
    return installRound(words, rack, "bank");
}

bool TtsEngine::installRound(
    const QVariantList &words,
    const QString &rack,
    const QString &source)
{
    answers_.clear();
    grid_.clear();
    sharedLetters_ = rack;
    for (qsizetype index = 0; index < words.size(); ++index) {
        const QVariant &entry = words.at(index);
        QVariantMap word = entry.toMap();
        if (word.value("clue").toString().trimmed().isEmpty()) {
            word.insert(
                "clue",
                QStringLiteral("Kata terkait tema %1 dengan %2 huruf.")
                    .arg(theme_)
                    .arg(word.value("answer").toString().size()));
        }
        word.insert("wordId", QStringLiteral("r%1-w%2").arg(round_).arg(index + 1));
        word.insert("solved", false);
        const QString difficulty =
            round_ <= 3 ? QStringLiteral("easy")
            : round_ <= 6 ? QStringLiteral("medium")
                          : QStringLiteral("hard");
        const QVariantList rewardRange = settings_.value("rewardRanges")
            .toMap().value(difficulty).toList();
        const int minimum = rewardRange.at(0).toInt();
        const int maximum = rewardRange.at(1).toInt();
        word.insert("points", QRandomGenerator::global()->bounded(
            minimum, maximum + 1));
        answers_.push_back(word);
    }
    if (sharedLetters_.size() < 4 || sharedLetters_.size() > 10 ||
        std::any_of(
            answers_.cbegin(),
            answers_.cend(),
            [this](const QVariant &entry) {
                return !canBuildAnswer(
                    entry.toMap().value("answer").toString(), sharedLetters_);
            })) {
        timer_.stop();
        status_ = "round_error";
        return false;
    }
    grid_ = buildCrossword(answers_);
    if (grid_.isEmpty()) {
        timer_.stop();
        status_ = "round_error";
        return false;
    }
    roundWordSource_ = source;
    for (const QVariant &entry : answers_) {
        usedAnswers_.insert(entry.toMap().value("answer").toString());
    }
    secondsRemaining_ = settings_.value("roundSeconds").toInt();
    status_ = "round_playing";
    timer_.start();
    return true;
}

bool TtsEngine::requestAiPuzzle()
{
    const int wordCount = settings_.value("wordCount").toInt();
    QStringList excludedAnswers;
    excludedAnswers.reserve(usedAnswers_.size());
    for (const QString &answer : usedAnswers_) {
        excludedAnswers.push_back(answer);
        if (excludedAnswers.size() == 100) break;
    }
    const QString prompt = QStringLiteral(
        "Buat satu puzzle crossword untuk game susun kata berbahasa Indonesia.\n"
        "Tema: \"%1\"; ronde: %2.\n"
        "Pilih minimal 20 kata; game akan memakai %4 kata dari daftar.\n"
        "Pilih rak bersama 4 sampai 10 huruf A-Z, termasuk jumlah huruf berulang.\n"
        "Buat sedikitnya 20 kata target berbeda yang relevan dengan tema. "
        "Setiap kata panjangnya 3 sampai jumlah huruf rak dan dapat disusun "
        "dari rak tanpa memakai huruf melebihi jumlahnya.\n"
        "Kata tidak boleh mengulang jawaban yang telah dipakai: %3.\n"
        "Gunakan kata yang dikenal luas; hindari kata rekaan, singkatan, "
        "nama tidak umum, dan frasa.\n"
        "Buat petunjuk pendek berbahasa Indonesia tanpa jawaban atau variasi "
        "ejaannya. Keluarkan hanya JSON: "
        "{\"letters\":\"HURUFRACK\",\"words\":["
        "{\"word\":\"KATA\",\"clue\":\"Petunjuk\"}]}.")
        .arg(theme_)
        .arg(round_)
        .arg(excludedAnswers.join(QStringLiteral(", ")))
        .arg(wordCount);
    const QString encodedModel = QString::fromLatin1(
        QUrl::toPercentEncoding(geminiModel_));
    const QUrl endpoint(QStringLiteral(
        "https://generativelanguage.googleapis.com/v1beta/models/%1:generateContent")
            .arg(encodedModel));
    QNetworkRequest request(endpoint);
    request.setHeader(QNetworkRequest::ContentTypeHeader,
                      QStringLiteral("application/json"));
    request.setAttribute(
        QNetworkRequest::RedirectPolicyAttribute,
        QNetworkRequest::ManualRedirectPolicy);
    request.setRawHeader("x-goog-api-key", geminiApiKey_.toUtf8());
    const QJsonObject requestBody{
        {"contents", QJsonArray{
            QJsonObject{{"parts", QJsonArray{
                QJsonObject{{"text", prompt}}
            }}}
        }},
        {"generationConfig", QJsonObject{
            {"temperature", 0.55},
            {"topP", 0.85},
            {"maxOutputTokens", 1800}
        }}
    };
    roundStatusMessage_ = "AI sedang menyusun puzzle dan memeriksa jawaban.";
    status_ = "round_generating";
    roundWordSource_ = "ai";
    const quint64 generationId = roundGenerationId_;
    roundGenerationReply_ = networkAccessManager_.post(
        request, QJsonDocument(requestBody).toJson(QJsonDocument::Compact));
    QNetworkReply *reply = roundGenerationReply_;
    QTimer::singleShot(60000, reply, [reply] {
        if (reply->isRunning()) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, generationId] {
        finishAiPuzzleRequest(reply, generationId);
    });
    return true;
}

void TtsEngine::finishAiPuzzleRequest(
    QNetworkReply *reply,
    quint64 generationId)
{
    if (roundGenerationReply_ != reply) {
        reply->deleteLater();
        return;
    }
    roundGenerationReply_ = nullptr;
    if (generationId != roundGenerationId_ || !active_) {
        reply->deleteLater();
        return;
    }

    const QNetworkReply::NetworkError networkError = reply->error();
    const QString networkErrorText = reply->errorString();
    const QByteArray responseBody = reply->readAll();
    reply->deleteLater();
    try {
        if (networkError != QNetworkReply::NoError) {
            throw std::runtime_error(
                QStringLiteral("Gemini request failed: %1")
                    .arg(networkErrorText).toStdString());
        }
        const QVariantMap puzzle = parseAiPuzzleResponse(
            responseBody,
            [&] {
                QStringList excluded;
                for (const QString &answer : usedAnswers_) {
                    excluded.push_back(answer);
                    if (excluded.size() == 100) break;
                }
                return excluded;
            }(),
            settings_.value("wordCount").toInt());
        const QVariantList words = selectAiWords(
            puzzle.value("words").toList());
        if (words.size() != settings_.value("wordCount").toInt() ||
            !installRound(
                words,
                scrambleRack(puzzle.value("letters").toString()),
                "ai")) {
            throw std::runtime_error(
                "Gemini puzzle could not form a valid crossword.");
        }
        roundStatusMessage_ =
            "Puzzle dibuat AI dan diperiksa sebelum dimainkan.";
        if (paused_) {
            timer_.stop();
            status_ = "paused";
            pausedStatus_ = "round_playing";
        }
    } catch (const std::exception &error) {
        qWarning() << "TTS AI generation failed; using local word bank:"
                   << error.what();
        roundStatusMessage_ =
            "AI tidak menghasilkan puzzle valid; menggunakan bank lokal.";
        if (!beginFallbackRound()) {
            roundStatusMessage_ =
                "AI dan bank lokal tidak dapat membuat puzzle valid.";
        } else if (paused_) {
            timer_.stop();
            status_ = "paused";
            pausedStatus_ = "round_playing";
        }
    }
    emit stateChanged();
}

void TtsEngine::cancelAiPuzzleRequest()
{
    ++roundGenerationId_;
    if (!roundGenerationReply_) return;
    QNetworkReply *reply = roundGenerationReply_;
    roundGenerationReply_ = nullptr;
    reply->abort();
    reply->deleteLater();
}

QVariantList TtsEngine::selectAiWords(const QVariantList &candidates) const
{
    QVariantList selected;
    QSet<QString> selectedAnswers;
    const int requestedCount = settings_.value("wordCount").toInt();
    for (const QVariant &entry : candidates) {
        const QVariantMap word = entry.toMap();
        const QString answer = word.value("answer").toString();
        if (answer.isEmpty() || usedAnswers_.contains(answer) ||
            selectedAnswers.contains(answer)) {
            continue;
        }
        bool intersects = selected.isEmpty();
        for (const QVariant &selectedEntry : selected) {
            if (sharesLetter(
                    answer,
                    selectedEntry.toMap().value("answer").toString())) {
                intersects = true;
                break;
            }
        }
        if (!intersects) continue;
        selected.push_back(word);
        selectedAnswers.insert(answer);
        if (selected.size() == requestedCount) break;
    }
    return selected;
}

QString TtsEngine::normalizedAnswer(const QString &value) const
{
    return normalizeText(value);
}

QVariantList TtsEngine::selectWords(const QString &theme) const
{
    const QString key = canonicalTheme(theme);
    QVariantList candidates;
    QSet<QString> knownAnswers;
    QSet<QString> themeAnswers;
    const auto appendCandidate = [&candidates, &knownAnswers, &themeAnswers](
                                     const QString &answer,
                                     const QString &clue,
                                     bool isThemeWord) {
        if (isThemeWord) themeAnswers.insert(answer);
        if (knownAnswers.contains(answer)) return;
        knownAnswers.insert(answer);
        candidates.push_back(QVariantMap{
            {"answer", answer},
            {"clue", clue},
            {"points", 5}
        });
    };

    for (const QVariant &entry : kThemeWords.value(key)) {
        const QVariantMap word = entry.toMap();
        appendCandidate(
            word.value("answer").toString(),
            word.value("clue").toString(),
            true);
    }
    for (const QString &answer : kSourceThemeWordBanks.value(key)) {
        appendCandidate(
            answer,
            kSourceThemeClues.value(answer),
            true);
    }
    for (const QString &answer : kFallbackWords) {
        appendCandidate(
            answer,
            QStringLiteral("Kata terkait tema %1 dengan %2 huruf.")
                .arg(theme_)
                .arg(answer.size()),
            false);
    }

    const int requestedCount = settings_.value("wordCount").toInt();
    const auto buildRack = [](const QStringList &answers) {
        QHash<QChar, int> maximumCounts;
        for (const QString &answer : answers) {
            const QHash<QChar, int> counts = letterCounts(answer);
            for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
                maximumCounts[it.key()] =
                    qMax(maximumCounts.value(it.key()), it.value());
            }
        }
        QVector<QChar> letters;
        for (auto it = maximumCounts.cbegin();
             it != maximumCounts.cend(); ++it) {
            for (int count = 0; count < it.value(); ++count) {
                letters.push_back(it.key());
            }
        }
        std::sort(letters.begin(), letters.end());
        QString rack;
        rack.reserve(letters.size());
        for (const QChar letter : letters) rack.append(letter);
        return rack;
    };

    const auto chooseWords = [this, &candidates, &themeAnswers, &buildRack,
                              requestedCount](bool allowPreviouslyUsed) {
        QVariantList eligible;
        for (const QVariant &entry : candidates) {
            const QString answer =
                entry.toMap().value("answer").toString();
            if (allowPreviouslyUsed || !usedAnswers_.contains(answer)) {
                eligible.push_back(entry);
            }
        }
        if (eligible.size() < requestedCount) return QVariantList{};

        QSet<QString> rackSet;
        const auto addRack = [&eligible, &buildRack, &rackSet](
                                 qsizetype first,
                                 qsizetype second,
                                 qsizetype third) {
            QStringList answers{
                eligible.at(first).toMap().value("answer").toString(),
                eligible.at(second).toMap().value("answer").toString()
            };
            if (third >= 0) {
                answers.push_back(
                    eligible.at(third).toMap().value("answer").toString());
            }
            const QString rack = buildRack(answers);
            if (rack.size() >= 4 && rack.size() <= 10) {
                rackSet.insert(rack);
            }
        };
        for (qsizetype first = 0; first < eligible.size(); ++first) {
            for (qsizetype second = first + 1;
                 second < eligible.size(); ++second) {
                addRack(first, second, -1);
                for (qsizetype third = second + 1;
                     third < eligible.size(); ++third) {
                    addRack(first, second, third);
                }
            }
        }

        struct RackCandidate
        {
            QString rack;
            int themeWords = 0;
            int compatibleWords = 0;
        };
        QVector<RackCandidate> rankedRacks;
        for (const QString &rack : rackSet) {
            int themeWordCount = 0;
            int compatibleWordCount = 0;
            for (const QVariant &entry : eligible) {
                const QString answer =
                    entry.toMap().value("answer").toString();
                if (!canBuildAnswer(answer, rack)) continue;
                ++compatibleWordCount;
                if (themeAnswers.contains(answer)) ++themeWordCount;
            }
            if (compatibleWordCount >= requestedCount && themeWordCount > 0) {
                rankedRacks.push_back({
                    rack, themeWordCount, compatibleWordCount
                });
            }
        }
        std::sort(
            rankedRacks.begin(),
            rankedRacks.end(),
            [](const RackCandidate &left, const RackCandidate &right) {
                if (left.themeWords != right.themeWords) {
                    return left.themeWords > right.themeWords;
                }
                if (left.compatibleWords != right.compatibleWords) {
                    return left.compatibleWords > right.compatibleWords;
                }
                if (left.rack.size() != right.rack.size()) {
                    return left.rack.size() < right.rack.size();
                }
                return left.rack < right.rack;
            });

        const qsizetype rackLimit = qMin<qsizetype>(100, rankedRacks.size());
        int gridAttemptBudget = 640;
        for (qsizetype rackIndex = 0;
             rackIndex < rackLimit && gridAttemptBudget > 0;
             ++rackIndex) {
            const QString &rack = rankedRacks.at(rackIndex).rack;
            QVariantList compatible;
            for (const QVariant &entry : eligible) {
                const QString answer =
                    entry.toMap().value("answer").toString();
                if (canBuildAnswer(answer, rack)) compatible.push_back(entry);
            }

            QVariantList selected;
            QSet<QString> selectedAnswers;
            int visited = 0;
            std::function<bool()> search = [&] {
                if (selected.size() == requestedCount) {
                    const bool containsThemeWord = std::any_of(
                        selected.cbegin(),
                        selected.cend(),
                        [&themeAnswers](const QVariant &entry) {
                            return themeAnswers.contains(
                                entry.toMap().value("answer").toString());
                        });
                    QStringList selectedAnswersList;
                    selectedAnswersList.reserve(selected.size());
                    for (const QVariant &entry : selected) {
                        selectedAnswersList.push_back(
                            entry.toMap().value("answer").toString());
                    }
                    if (!containsThemeWord ||
                        buildRack(selectedAnswersList).size() < 4) {
                        return false;
                    }

                    QVariantList gridOrder = selected;
                    for (int orderAttempt = 0; orderAttempt < 16;
                         ++orderAttempt) {
                        if (gridAttemptBudget == 0) break;
                        --gridAttemptBudget;
                        QVariantList gridEntries = gridOrder;
                        if (!buildCrossword(gridEntries).isEmpty()) {
                            selected = gridOrder;
                            return true;
                        }
                        for (qsizetype index = gridOrder.size() - 1;
                             index > 0; --index) {
                            const qsizetype swapIndex =
                                QRandomGenerator::global()->bounded(
                                    static_cast<quint32>(index + 1));
                            gridOrder.swapItemsAt(index, swapIndex);
                        }
                    }
                    return false;
                }
                if (++visited > 5000 || gridAttemptBudget == 0) return false;

                for (const QVariant &entry : compatible) {
                    const QString answer =
                        entry.toMap().value("answer").toString();
                    if (selectedAnswers.contains(answer)) continue;
                    const bool intersects = selected.isEmpty() ||
                        std::any_of(
                            selected.cbegin(),
                            selected.cend(),
                            [&answer](const QVariant &selectedEntry) {
                                return sharesLetter(
                                    answer,
                                    selectedEntry.toMap()
                                        .value("answer").toString());
                            });
                    if (!intersects) continue;

                    selected.push_back(entry);
                    selectedAnswers.insert(answer);
                    if (search()) return true;
                    selected.removeLast();
                    selectedAnswers.remove(answer);
                    if (visited > 5000 || gridAttemptBudget == 0) break;
                }
                return false;
            };
            if (search()) return selected;
        }
        return QVariantList{};
    };

    QVariantList selected = chooseWords(false);
    if (selected.isEmpty()) selected = chooseWords(true);
    return selected;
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
