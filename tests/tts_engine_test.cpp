#include "games/tts/tts_engine.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QSet>
#include <QtTest>

#include <algorithm>
#include <stdexcept>

class TtsEngineTest final : public QObject
{
    Q_OBJECT

private slots:
    void startsAnswersAndPauses();
    void awardsCorrectAnswers();
    void commitsPreparedAnswersOnlyAfterConfirmation();
    void resumesIntoTransitionAfterPreparedLastAnswer();
    void capsRoundsAtTen();
    void collectsAndVotesForThemes();
    void suppliesConfiguredWordCountsForEverySupportedTheme();
    void fallbackUsesThemeSpecificWordBank();
    void hostCanSelectSupportedTheme();
    void configuresTtsDurationsAndRewards();
    void supportsFiveToEightWordsAndAvoidsRecentRepeats();
    void preferredThemeCanSkipCommunityVoting();
    void regeneratesOnlyUnsolvedRounds();
    void resetClearsSessionState();
    void parsesAndValidatesAiPuzzles();
    void solvingAllWordsClosesRound();
    void roundTimeoutRevealsAnswers();
};

void TtsEngineTest::startsAnswersAndPauses()
{
    jule::games::TtsEngine engine;
    const auto started = engine.start("makanan indonesia");
    QVERIFY(started.success);
    QVERIFY(engine.isActive());
    QCOMPARE(engine.publicState().value("status").toString(),
             QString("round_playing"));
    QVERIFY(!engine.publicState().value("answers").toList().isEmpty());
    const QString sharedLetters =
        engine.publicState().value("sharedLetters").toString();
    QVERIFY(!sharedLetters.isEmpty());
    for (const QVariant &entry : engine.publicState().value("answers").toList()) {
        const QString answer = entry.toMap().value("answer").toString();
        for (const QChar letter : answer) {
            QVERIFY(sharedLetters.count(letter) >= answer.count(letter));
        }
    }
    const QVariantMap grid = engine.overlayState().value("grid").toMap();
    QVERIFY(grid.value("rows").toInt() > 0);
    QVERIFY(!grid.value("cells").toList().isEmpty());
    for (const QVariant &cell : grid.value("cells").toList()) {
        QVERIFY(cell.toMap().value("letter").toString().isEmpty());
    }
    QVERIFY(engine.pause().success);
    QCOMPARE(engine.publicState().value("status").toString(),
             QString("paused"));
    QVERIFY(engine.resume().success);
    QVERIFY(engine.stop().success);
    QVERIFY(!engine.isActive());
}

void TtsEngineTest::awardsCorrectAnswers()
{
    jule::games::TtsEngine engine;
    QVERIFY(engine.start("makanan indonesia").success);
    QVERIFY(!engine.processChatAnswer("viewer", "EATS").correct);
    const auto answer = engine.processChatAnswer("viewer", "SATE");
    QVERIFY(answer.correct);
    QCOMPARE(answer.username, QString("viewer"));
    QCOMPARE(answer.answer, QString("SATE"));
    QVERIFY(!answer.wordId.isEmpty());
    QCOMPARE(answer.theme, QString("makanan indonesia"));
    QCOMPARE(answer.round, 1);
    QVERIFY(!answer.sessionId.isEmpty());
    const QVariantMap overlay = engine.overlayState();
    QCOMPARE(overlay.value("mode").toString(), QString("tts"));
    QCOMPARE(overlay.value("type").toString(), QString("tts_success"));
    QVERIFY(!overlay.value("sharedLetters").toString().isEmpty());
    const QVariantMap grid = overlay.value("grid").toMap();
    const QVariantList gridCells = grid.value("cells").toList();
    QVERIFY(std::any_of(
        gridCells.cbegin(),
        gridCells.cend(),
        [](const QVariant &entry) {
            const QVariantMap cell = entry.toMap();
            return cell.value("solved").toBool() &&
                   !cell.value("letter").toString().isEmpty();
        }));
    const QVariantList words = overlay.value("words").toList();
    QVERIFY(std::any_of(words.cbegin(), words.cend(), [](const QVariant &entry) {
        const QVariantMap word = entry.toMap();
        return word.value("answer").toString() == QString("SATE") &&
               word.value("solved").toBool();
    }));
    QVERIFY(std::none_of(words.cbegin(), words.cend(), [](const QVariant &entry) {
        return !entry.toMap().value("solved").toBool() &&
               entry.toMap().contains("answer");
    }));
    const QVariantList leaderboard =
        engine.publicState().value("leaderboard").toList();
    QVERIFY(!leaderboard.isEmpty());
    QCOMPARE(leaderboard.first().toMap().value("username").toString(),
             QString("viewer"));
}

void TtsEngineTest::commitsPreparedAnswersOnlyAfterConfirmation()
{
    jule::games::TtsEngine engine;
    QVERIFY(engine.start("makanan indonesia").success);

    const auto pending = engine.prepareChatAnswer("viewer", "SATE");
    QVERIFY(pending.correct);
    QVERIFY(!pending.sessionId.isEmpty());
    QVERIFY(engine.publicState().value("leaderboard").toList().isEmpty());
    const QVariantList answers =
        engine.publicState().value("answers").toList();
    const auto sate = std::find_if(
        answers.cbegin(), answers.cend(), [](const QVariant &entry) {
            return entry.toMap().value("answer").toString() == QString("SATE");
        });
    QVERIFY(sate != answers.cend());
    QVERIFY(!sate->toMap().value("solved").toBool());
    QVERIFY(!engine.prepareChatAnswer("other-viewer", "SATE").correct);
    QVERIFY(!engine.commitChatAnswer(
        jule::games::TtsAnswerResult{}));

    engine.cancelChatAnswer(pending);
    QVERIFY(!engine.commitChatAnswer(pending));
    const auto retry = engine.prepareChatAnswer("viewer", "SATE");
    QVERIFY(retry.correct);
    QVERIFY(engine.commitChatAnswer(retry));
    QCOMPARE(engine.publicState().value("leaderboard").toList()
                 .first().toMap().value("username").toString(),
             QString("viewer"));
}

void TtsEngineTest::resumesIntoTransitionAfterPreparedLastAnswer()
{
    jule::games::TtsEngine engine;
    QVERIFY(engine.start("makanan indonesia").success);
    const QVariantList answers =
        engine.publicState().value("answers").toList();
    QVERIFY(answers.size() > 1);
    for (qsizetype index = 0; index + 1 < answers.size(); ++index) {
        QVERIFY(engine.processChatAnswer(
            "viewer",
            answers.at(index).toMap().value("answer").toString()).correct);
    }

    const QString finalAnswer =
        answers.last().toMap().value("answer").toString();
    const auto pending = engine.prepareChatAnswer("viewer", finalAnswer);
    QVERIFY(pending.correct);
    QVERIFY(engine.pause().success);
    QVERIFY(engine.commitChatAnswer(pending));
    QCOMPARE(engine.publicState().value("status").toString(), QString("paused"));
    QCOMPARE(engine.overlayState().value("pausedPhase").toString(),
             QString("round_transition"));
    QVERIFY(engine.resume().success);
    QCOMPARE(engine.publicState().value("status").toString(),
             QString("round_transition"));
}

void TtsEngineTest::capsRoundsAtTen()
{
    jule::games::TtsEngine engine;
    QVERIFY(engine.start("makanan indonesia").success);
    for (int round = 1; round < 10; ++round) {
        QVERIFY(engine.nextRound().success);
    }
    QCOMPARE(engine.publicState().value("round").toInt(), 10);
    const auto limit = engine.nextRound();
    QVERIFY(!limit.success);
    QCOMPARE(limit.reason, QString("tts_round_limit"));
    const QVariantList answers =
        engine.publicState().value("answers").toList();
    for (const QVariant &entry : answers) {
        QVERIFY(engine.processChatAnswer(
            "viewer", entry.toMap().value("answer").toString()).correct);
    }
    QTRY_COMPARE_WITH_TIMEOUT(
        engine.publicState().value("status").toString(),
        QString("completed"),
        7000);
    QCOMPARE(engine.publicState().value("status").toString(),
             QString("completed"));
    QCOMPARE(engine.publicState().value("round").toInt(), 10);
    QVERIFY(!engine.isActive());
    QVERIFY(engine.hasVisibleState());
    QCOMPARE(engine.overlayState().value("type").toString(),
             QString("tts_complete"));
    QVERIFY(engine.stop().success);
}

void TtsEngineTest::collectsAndVotesForThemes()
{
    jule::games::TtsEngine engine;
    QVERIFY(engine.startThemeSession().success);
    QCOMPARE(engine.overlayState().value("type").toString(),
             QString("tts_theme_collection"));
    QCOMPARE(engine.overlayState().value("supportedThemes").toStringList().size(),
             10);
    QVERIFY(engine.suggestTheme("viewer-1", "Viewer One", "tiktok", "anime"));
    QVERIFY(!engine.suggestTheme("viewer-1", "Viewer One", "tiktok", "makanan"));
    QVERIFY(!engine.suggestTheme("viewer-2", "Viewer Two", "youtube", "tema bebas"));
    QVERIFY(engine.suggestTheme("viewer-2", "Viewer Two", "youtube", "makanan"));

    QVERIFY(engine.finishThemeCollection().success);
    QCOMPARE(engine.publicState().value("status").toString(), QString("voting"));
    const QStringList options =
        engine.publicState().value("themeOptions").toStringList();
    QCOMPARE(options.size(), 4);
    QVERIFY(engine.castThemeVote("viewer-1", "!vote 1"));
    QVERIFY(engine.castThemeVote("viewer-1", QStringLiteral("2")));
    QVERIFY(!engine.castThemeVote("viewer-2", "5"));
    const QVariantMap tally = engine.overlayState().value("tally").toMap();
    QCOMPARE(tally.value(options.at(0)).toInt(), 0);
    QCOMPARE(tally.value(options.at(1)).toInt(), 1);

    QVERIFY(engine.finishThemeVoting().success);
    QCOMPARE(engine.overlayState().value("type").toString(),
             QString("tts_theme_result"));
    QCOMPARE(engine.overlayState().value("themeSource").toString(),
             QString("community"));
    QVERIFY(engine.stop().success);
}

void TtsEngineTest::suppliesConfiguredWordCountsForEverySupportedTheme()
{
    const QStringList themes = {
        "dunia anime",
        "makanan indonesia",
        "hewan langka",
        "teknologi masa depan",
        "mitologi nusantara",
        "dunia roblox",
        "planet dan antariksa",
        "legenda horor",
        "game rpg",
        "transportasi"
    };
    for (const QString &theme : themes) {
        for (int count = 5; count <= 8; ++count) {
            jule::games::TtsEngine engine;
            QVERIFY(engine.configureSettings({{"wordCount", count}}).success);
            const auto started = engine.start(theme);
            QVERIFY2(started.success, qPrintable(theme));
            QCOMPARE(engine.publicState().value("answers").toList().size(), count);
            const QString rack =
                engine.publicState().value("sharedLetters").toString();
            QVERIFY(rack.size() >= 4);
            QVERIFY(rack.size() <= 10);
            for (const QVariant &entry :
                 engine.publicState().value("answers").toList()) {
                const QString answer = entry.toMap().value("answer").toString();
                for (const QChar letter : answer) {
                    QVERIFY(rack.count(letter) >= answer.count(letter));
                }
            }
            QVERIFY(engine.overlayState().value("grid").toMap()
                        .value("rows").toInt() > 0);
            QVERIFY(engine.stop().success);
        }
    }
}

void TtsEngineTest::fallbackUsesThemeSpecificWordBank()
{
    jule::games::TtsEngine engine;
    QVERIFY(engine.start("hewan langka").success);
    const QSet<QString> themeWords = {
        "BADAK", "PANDA", "TAPIR", "PENYU", "KAKAPO", "ANOA", "MALEO",
        "KOMODO", "ELANG", "KALONG", "HARIMAU", "KUKANG", "TARSIUS",
        "MERPATI", "BEKANTAN", "BABIRUSA", "JALAKBALI", "ORANGUTAN",
        "CENDRAWASIH", "BADAKJAWA", "BADAKSUMATERA", "HARIMAUSUMATERA",
        "PENYUBELIMBING", "GAJAHKALIMANTAN", "KUCINGMERAH", "RUSABAWEAN",
        "PENYUHIJAU", "RUSA"
    };
    const QVariantList answers =
        engine.publicState().value("answers").toList();
    QVERIFY(std::any_of(
        answers.cbegin(),
        answers.cend(),
        [&themeWords](const QVariant &entry) {
            return themeWords.contains(
                entry.toMap().value("answer").toString());
        }));
    QVERIFY(engine.stop().success);
}

void TtsEngineTest::hostCanSelectSupportedTheme()
{
    jule::games::TtsEngine engine;
    QVERIFY(engine.startThemeSession().success);
    QVERIFY(engine.finishThemeCollection().success);
    QVERIFY(engine.castThemeVote("viewer-1", "1"));
    QVERIFY(engine.selectTheme("transport").success);
    const QVariantMap overlay = engine.overlayState();
    QCOMPARE(overlay.value("type").toString(), QString("tts_theme_result"));
    QCOMPARE(overlay.value("theme").toString(), QString("transportasi"));
    QCOMPARE(overlay.value("themeSource").toString(), QString("host"));
    QCOMPARE(overlay.value("options").toStringList().first(),
             QString("transportasi"));
    const QVariantMap tally = overlay.value("tally").toMap();
    for (const QVariant &votes : tally) {
        QCOMPARE(votes.toInt(), 0);
    }
    QVERIFY(engine.stop().success);
}

void TtsEngineTest::configuresTtsDurationsAndRewards()
{
    jule::games::TtsEngine engine;
    const auto invalid = engine.configureSettings({{"roundSeconds", 9}});
    QVERIFY(!invalid.success);
    QCOMPARE(engine.settings().value("roundSeconds").toInt(), 300);
    QVERIFY(!engine.configureSettings({{"wordCount", 9}}).success);
    QVERIFY(!engine.configureSettings({{"preferredTheme", "unsupported"}}).success);

    const QVariantMap rewards = {
        {"easy", QVariantList{11, 11}},
        {"medium", QVariantList{25, 50}},
        {"hard", QVariantList{75, 100}}
    };
    const auto configured = engine.configureSettings({
        {"roundSeconds", 60},
        {"rewardRanges", rewards}
    });
    QVERIFY(configured.success);
    QVERIFY(engine.start("makanan indonesia").success);
    QCOMPARE(engine.publicState().value("secondsRemaining").toInt(), 60);
    QCOMPARE(engine.overlayState().value("roundDuration").toInt(), 60);
    const auto answer = engine.processChatAnswer("viewer", "SATE");
    QVERIFY(answer.correct);
    QCOMPARE(answer.points, 11);
    QVERIFY(!engine.configureSettings({{"roundSeconds", 90}}).success);
    QVERIFY(engine.stop().success);
}

void TtsEngineTest::supportsFiveToEightWordsAndAvoidsRecentRepeats()
{
    for (int count = 5; count <= 8; ++count) {
        jule::games::TtsEngine engine;
        QVERIFY(engine.configureSettings({{"wordCount", count}}).success);
        QVERIFY(engine.start("makanan indonesia").success);
        const QVariantList firstRound =
            engine.publicState().value("answers").toList();
        QCOMPARE(firstRound.size(), count);
        const QString rack =
            engine.publicState().value("sharedLetters").toString();
        QVERIFY(rack.size() >= 4);
        QVERIFY(rack.size() <= 10);
        QSet<QString> firstAnswers;
        for (const QVariant &entry : firstRound) {
            const QString answer = entry.toMap().value("answer").toString();
            firstAnswers.insert(answer);
            for (const QChar letter : answer) {
                QVERIFY(rack.count(letter) >= answer.count(letter));
            }
        }

        QVERIFY(engine.nextRound().success);
        const QVariantList secondRound =
            engine.publicState().value("answers").toList();
        QCOMPARE(secondRound.size(), count);
        for (const QVariant &entry : secondRound) {
            QVERIFY(!firstAnswers.contains(
                entry.toMap().value("answer").toString()));
        }
        QVERIFY(engine.stop().success);
    }
}

void TtsEngineTest::preferredThemeCanSkipCommunityVoting()
{
    jule::games::TtsEngine engine;
    QVERIFY(engine.configureSettings({
        {"preferredTheme", "transport"},
        {"votingEnabled", false}
    }).success);
    QVERIFY(engine.startThemeSession().success);
    const auto collectionFinished = engine.finishThemeCollection();
    QVERIFY(collectionFinished.success);
    QCOMPARE(engine.publicState().value("status").toString(),
             QString("theme_transition"));
    QCOMPARE(engine.overlayState().value("theme").toString(),
             QString("transportasi"));
    QCOMPARE(engine.overlayState().value("themeSource").toString(),
             QString("host"));
    QVERIFY(engine.stop().success);
}

void TtsEngineTest::regeneratesOnlyUnsolvedRounds()
{
    jule::games::TtsEngine engine;
    QVERIFY(engine.start("makanan indonesia").success);
    const QVariantList firstAnswers =
        engine.publicState().value("answers").toList();
    const auto regenerated = engine.regenerateRound();
    QVERIFY(regenerated.success);
    QCOMPARE(engine.publicState().value("round").toInt(), 1);
    const QVariantList replacementAnswers =
        engine.publicState().value("answers").toList();
    QVERIFY(!replacementAnswers.isEmpty());
    bool hasReplacement = false;
    for (const QVariant &entry : replacementAnswers) {
        const QString answer = entry.toMap().value("answer").toString();
        const bool appearedBefore = std::any_of(
            firstAnswers.cbegin(), firstAnswers.cend(),
            [&answer](const QVariant &previous) {
                return previous.toMap().value("answer").toString() == answer;
            });
        hasReplacement = hasReplacement || !appearedBefore;
    }
    QVERIFY(hasReplacement);

    const QString solvedAnswer =
        replacementAnswers.first().toMap().value("answer").toString();
    QVERIFY(engine.processChatAnswer("viewer", solvedAnswer).correct);
    QVERIFY(!engine.regenerateRound().success);
    QVERIFY(engine.stop().success);
}

void TtsEngineTest::resetClearsSessionState()
{
    jule::games::TtsEngine engine;
    QVERIFY(engine.start("makanan indonesia").success);
    QVERIFY(engine.processChatAnswer("viewer", "SATE").correct);
    QVERIFY(engine.reset().success);
    QVERIFY(!engine.isActive());
    QCOMPARE(engine.publicState().value("status").toString(), QString("idle"));
    QVERIFY(engine.publicState().value("theme").toString().isEmpty());
    QVERIFY(engine.publicState().value("answers").toList().isEmpty());
    QVERIFY(engine.publicState().value("leaderboard").toList().isEmpty());
    QVERIFY(engine.reset().success);
}

void TtsEngineTest::parsesAndValidatesAiPuzzles()
{
    const QJsonObject puzzle{
        {"letters", "AEIMNORSTU"},
        {"words", QJsonArray{
            QJsonObject{{"word", "MANIS"}, {"clue", "Gabungan rasa gula."}},
            QJsonObject{{"word", "SENAM"}, {"clue", "Olahraga pagi."}},
            QJsonObject{{"word", "MATERI"}, {"clue", "Bahan pelajaran."}},
            QJsonObject{{"word", "SERAT"}, {"clue", "Bagian pada buah."}},
            QJsonObject{{"word", "SATU"}, {"clue", "Angka selepas nol."}},
            QJsonObject{{"word", "TIRAM"}, {"clue", "Hewan laut bercangkang."}},
            QJsonObject{{"word", "SENIOR"}, {"clue", "SENIOR adalah tingkat lanjut."}},
            QJsonObject{{"word", "MATERI"}, {"clue", "Duplikat."}},
            QJsonObject{{"word", "TIDAKADA"}, {"clue", "Tidak dapat dibuat."}}
        }}
    };
    const QString puzzleText = QString::fromUtf8(
        QJsonDocument(puzzle).toJson(QJsonDocument::Compact));
    const QJsonObject response{
        {"candidates", QJsonArray{
            QJsonObject{{"content", QJsonObject{
                {"parts", QJsonArray{
                    QJsonObject{{"text", puzzleText}}
                }}
            }}}
        }}
    };
    const QVariantMap parsed = jule::games::TtsEngine::parseAiPuzzleResponse(
        QJsonDocument(response).toJson(QJsonDocument::Compact),
        {"TIRAM"},
        5);
    QCOMPARE(parsed.value("letters").toString(), QString("AEIMNORSTU"));
    const QVariantList words = parsed.value("words").toList();
    QCOMPARE(words.size(), 6);
    for (const QVariant &entry : words) {
        QVERIFY(entry.toMap().value("answer").toString() != QString("TIRAM"));
    }
    const auto senior = std::find_if(
        words.cbegin(), words.cend(), [](const QVariant &entry) {
            return entry.toMap().value("answer").toString() ==
                   QString("SENIOR");
        });
    QVERIFY(senior != words.cend());
    QVERIFY(senior->toMap().value("clue").toString().isEmpty());

    QJsonObject invalidPuzzle = puzzle;
    invalidPuzzle.insert("letters", "ABC");
    const QJsonObject invalidResponse{
        {"candidates", QJsonArray{
            QJsonObject{{"content", QJsonObject{
                {"parts", QJsonArray{
                    QJsonObject{{"text", QString::fromUtf8(
                        QJsonDocument(invalidPuzzle)
                            .toJson(QJsonDocument::Compact))}}
                }}
            }}}
        }}
    };
    QVERIFY_EXCEPTION_THROWN(
        jule::games::TtsEngine::parseAiPuzzleResponse(
            QJsonDocument(invalidResponse).toJson(QJsonDocument::Compact),
            {},
            5),
        std::runtime_error);
}

void TtsEngineTest::solvingAllWordsClosesRound()
{
    jule::games::TtsEngine engine;
    QVERIFY(engine.start("makanan indonesia").success);
    const QVariantList answers =
        engine.publicState().value("answers").toList();
    for (const QVariant &entry : answers) {
        QVERIFY(engine.processChatAnswer(
            "viewer", entry.toMap().value("answer").toString()).correct);
    }
    QCOMPARE(engine.publicState().value("status").toString(),
             QString("round_transition"));
    QVERIFY(!engine.overlayState().value("roundExpired").toBool());
    QTRY_COMPARE_WITH_TIMEOUT(
        engine.publicState().value("round").toInt(), 2, 7000);
    QVERIFY(engine.stop().success);
}

void TtsEngineTest::roundTimeoutRevealsAnswers()
{
    jule::games::TtsEngine engine;
    QVERIFY(engine.start("makanan indonesia").success);
    for (int tick = 0; tick < 299; ++tick) {
        QVERIFY(QMetaObject::invokeMethod(
            &engine, "onTick", Qt::DirectConnection));
    }
    QCOMPARE(engine.publicState().value("secondsRemaining").toInt(), 1);
    QVERIFY(QMetaObject::invokeMethod(&engine, "onTick", Qt::DirectConnection));
    QCOMPARE(engine.publicState().value("status").toString(),
             QString("round_transition"));
    const QVariantMap overlay = engine.overlayState();
    QCOMPARE(overlay.value("roundExpired").toBool(), true);
    const QVariantList words = overlay.value("words").toList();
    QVERIFY(std::all_of(words.cbegin(), words.cend(), [](const QVariant &entry) {
        return entry.toMap().contains("answer");
    }));
    QVERIFY(engine.stop().success);
}

QTEST_GUILESS_MAIN(TtsEngineTest)

#include "tts_engine_test.moc"
