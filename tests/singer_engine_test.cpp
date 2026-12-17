#include "games/singer/singer_engine.h"

#include <QtTest>

class SingerEngineTest final : public QObject
{
    Q_OBJECT

private slots:
    void prioritizesQueueAndBoundsSize();
};

void SingerEngineTest::prioritizesQueueAndBoundsSize()
{
    jule::games::SingerEngine engine;
    QVERIFY(engine.enqueue("chat", "viewer", "Hello", 3).success);
    QVERIFY(engine.enqueue("gift", "gifter", "Gift", 1).success);
    const QVariantMap state = engine.publicState();
    QCOMPARE(state.value("queueSize").toInt(), 1);
    QVERIFY(!state.value("queue").toList().isEmpty());
    QVERIFY(engine.clear().success);
    QCOMPARE(engine.publicState().value("queueSize").toInt(), 0);
}

QTEST_GUILESS_MAIN(SingerEngineTest)

#include "singer_engine_test.moc"
