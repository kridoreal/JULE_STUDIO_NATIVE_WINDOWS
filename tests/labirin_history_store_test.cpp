#include "games/labirin/labirin_history_store.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include <stdexcept>

class LabirinHistoryStoreTest final : public QObject
{
    Q_OBJECT

private slots:
    void aggregatesStatsAndLeaderboard();
    void rejectsMalformedResults();
    void preservesCorruptHistoryForRecovery();
};

void LabirinHistoryStoreTest::aggregatesStatsAndLeaderboard()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::labirin::LabirinHistoryStore store(
        directory.filePath("labirin-history.json"));

    const QVariantMap firstGame = {
        {"sessionId", "session-one"},
        {"players", QVariantList{
            QVariantMap{
                {"username", "Alpha"},
                {"displayName", "Alpha"},
                {"finishRank", 1},
                {"finishTime", 8.5},
                {"moveCount", 3}
            },
            QVariantMap{
                {"username", "Beta"},
                {"displayName", "Beta"},
                {"finishRank", QVariant()},
                {"finishTime", QVariant()},
                {"moveCount", 9}
            }
        }}
    };
    QVERIFY(store.recordGameResult(firstGame));
    QVERIFY(!store.recordGameResult(firstGame));

    const QVariantMap secondGame = {
        {"sessionId", "session-two"},
        {"players", QVariantList{
            QVariantMap{
                {"username", "@ALPHA"},
                {"displayName", "Alpha"},
                {"moveCount", 1}
            }
        }}
    };
    QVERIFY(store.recordGameResult(secondGame));

    jule::labirin::LabirinHistoryStore reopened(
        directory.filePath("labirin-history.json"));
    const std::optional<QVariantMap> alpha = reopened.playerStats("alpha");
    QVERIFY(alpha.has_value());
    QCOMPARE(alpha->value("gamesPlayed").toInt(), 2);
    QCOMPARE(alpha->value("wins").toInt(), 1);
    QCOMPARE(alpha->value("bestTime").toString(), QString("8.5s"));
    QCOMPARE(alpha->value("totalMoves").toLongLong(), qlonglong(4));
    QVERIFY(!alpha->value("lastPlayed").toString().isEmpty());

    const QVariantList leaderboard = reopened.leaderboard();
    QCOMPARE(static_cast<int>(leaderboard.size()), 2);
    QCOMPARE(leaderboard[0].toMap().value("username").toString(), QString("Alpha"));
    QCOMPARE(leaderboard[0].toMap().value("rank").toInt(), 1);
    QCOMPARE(leaderboard[1].toMap().value("username").toString(), QString("Beta"));
}

void LabirinHistoryStoreTest::rejectsMalformedResults()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::labirin::LabirinHistoryStore store(
        directory.filePath("labirin-history.json"));

    QVERIFY_EXCEPTION_THROWN(
        store.recordGameResult({{"sessionId", "missing-players"}}),
        std::runtime_error);
    QVERIFY(!QFile::exists(directory.filePath("labirin-history.json")));
}

void LabirinHistoryStoreTest::preservesCorruptHistoryForRecovery()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString filePath = directory.filePath("labirin-history.json");
    QFile file(filePath);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write("{broken"), qint64(7));
    file.close();

    jule::labirin::LabirinHistoryStore store(filePath);
    QVERIFY_EXCEPTION_THROWN(store.leaderboard(), std::runtime_error);
    QFile preserved(filePath);
    QVERIFY(preserved.open(QIODevice::ReadOnly));
    QCOMPARE(preserved.readAll(), QByteArray("{broken"));
}

QTEST_GUILESS_MAIN(LabirinHistoryStoreTest)

#include "labirin_history_store_test.moc"
