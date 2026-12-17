#include "games/warzone/warzone_engine.h"

#include <QMetaObject>
#include <QtTest>

class WarzoneEngineTest final : public QObject
{
    Q_OBJECT

private slots:
    void lobbyJoinDeployAndReset();
};

void WarzoneEngineTest::lobbyJoinDeployAndReset()
{
    jule::games::WarzoneEngine engine;
    QVERIFY(engine.start("Tester").success);
    QVERIFY(engine.join("Alpha").success);
    QVERIFY(engine.join("Beta").success);
    QCOMPARE(engine.publicState().value("status").toString(), QString("lobby"));
    for (int tick = 0; tick < 60; ++tick) {
        QVERIFY(QMetaObject::invokeMethod(&engine, "onTick", Qt::DirectConnection));
    }
    QCOMPARE(engine.publicState().value("status").toString(), QString("deploying"));
    QVERIFY(engine.stop("Tester").success);
    QCOMPARE(engine.publicState().value("status").toString(), QString("idle"));
}

QTEST_GUILESS_MAIN(WarzoneEngineTest)

#include "warzone_engine_test.moc"
