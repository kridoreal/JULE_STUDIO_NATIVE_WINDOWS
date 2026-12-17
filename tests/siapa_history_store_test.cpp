#include "games/siapa/siapa_history_store.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include <stdexcept>

class SiapaHistoryStoreTest final : public QObject
{
    Q_OBJECT

private slots:
    void aggregatesResultsAndRanksLeaderboard();
    void rejectsMalformedResults();
    void preservesCorruptHistory();
};

void SiapaHistoryStoreTest::aggregatesResultsAndRanksLeaderboard()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString filePath = directory.filePath("siapa-history.json");
    jule::games::SiapaHistoryStore store(filePath);

    const QVariantList firstGame{
        QVariantMap{
            {"username", "Alpha"},
            {"displayName", "Alpha"},
            {"points", 100},
            {"rank", 1},
            {"survivedRounds", 3}
        },
        QVariantMap{
            {"username", "Beta"},
            {"displayName", "Beta"},
            {"points", 40},
            {"rank", 2},
            {"survivedRounds", 3}
        }
    };
    QVERIFY(store.recordGameResult("session-one", firstGame, 3, true));
    QVERIFY(!store.recordGameResult("session-one", firstGame, 3, true));

    const QVariantList secondGame{
        QVariantMap{
            {"username", "@ALPHA"},
            {"displayName", "Alpha"},
            {"points", 30},
            {"rank", 2},
            {"survivedRounds", 2}
        },
        QVariantMap{
            {"username", "Gamma"},
            {"displayName", "Gamma"},
            {"points", 120},
            {"rank", 1},
            {"survivedRounds", 2}
        },
        QVariantMap{
            {"username", "Delta"},
            {"displayName", "Delta"},
            {"points", 200},
            {"rank", 0},
            {"survivedRounds", 0}
        }
    };
    QVERIFY(store.recordGameResult("session-two", secondGame, 2, false));

    jule::games::SiapaHistoryStore reopened(filePath);
    const QVariantList leaderboard = reopened.leaderboard(10);
    QCOMPARE(leaderboard.size(), 4);
    QCOMPARE(leaderboard.at(0).toMap().value("username").toString(), QString("Delta"));
    QCOMPARE(leaderboard.at(0).toMap().value("totalPoints").toInt(), 200);
    const QVariantMap alphaStats = reopened.playerStats("@alpha");
    QCOMPARE(alphaStats.value("totalPoints").toLongLong(), qlonglong(130));
    QCOMPARE(alphaStats.value("gamesPlayed").toInt(), 2);
    QCOMPARE(alphaStats.value("wins").toInt(), 1);
    QCOMPARE(alphaStats.value("top3").toInt(), 2);
    QCOMPARE(alphaStats.value("bestRank").toInt(), 1);
    QCOMPARE(alphaStats.value("totalSurvivalRounds").toLongLong(), qlonglong(5));
    QCOMPARE(
        reopened.leaderboard(10, "wins").first().toMap().value("username").toString(),
        QString("Alpha"));
    QCOMPARE(
        reopened.leaderboard(10, "total_survival_rounds")
            .first().toMap().value("username").toString(),
        QString("Alpha"));
    QCOMPARE(reopened.playerStats("Unknown").value("gamesPlayed").toInt(), 0);
    QCOMPARE(reopened.leaderboard(0).size(), 1);
}

void SiapaHistoryStoreTest::rejectsMalformedResults()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::games::SiapaHistoryStore store(
        directory.filePath("siapa-history.json"));

    QVERIFY_EXCEPTION_THROWN(
        store.recordGameResult("missing-player-data", {QVariantMap{{"username", "Viewer"}}}, 1, true),
        std::runtime_error);
    QVERIFY(!QFile::exists(directory.filePath("siapa-history.json")));
}

void SiapaHistoryStoreTest::preservesCorruptHistory()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString filePath = directory.filePath("siapa-history.json");
    QFile file(filePath);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write("{broken"), qint64(7));
    file.close();

    jule::games::SiapaHistoryStore store(filePath);
    QVERIFY_EXCEPTION_THROWN(store.leaderboard(), std::runtime_error);
    QFile preserved(filePath);
    QVERIFY(preserved.open(QIODevice::ReadOnly));
    QCOMPARE(preserved.readAll(), QByteArray("{broken"));
}

QTEST_GUILESS_MAIN(SiapaHistoryStoreTest)

#include "siapa_history_store_test.moc"
