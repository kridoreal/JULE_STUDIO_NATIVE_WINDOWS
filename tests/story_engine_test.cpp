#include "games/story/story_engine.h"
#include "games/story/story_generator.h"
#include "games/story/story_store.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

class StoryEngineTest final : public QObject
{
    Q_OBJECT

private slots:
    void startsAndStopsStory();
    void savesListsAndLoadsStories();
    void parsesGeminiStoryResponseAndRejectsInvalidOutput();
};

void StoryEngineTest::startsAndStopsStory()
{
    jule::games::StoryEngine engine;
    QVERIFY(engine.start("Judul", "Petualangan",
                        "Kalimat pertama. Kalimat kedua!"));
    const QVariantMap state = engine.publicState();
    QCOMPARE(state.value("active").toBool(), true);
    QCOMPARE(state.value("totalSentences").toInt(), 2);
    engine.stop();
    QCOMPARE(engine.publicState().value("active").toBool(), false);
}

void StoryEngineTest::parsesGeminiStoryResponseAndRejectsInvalidOutput()
{
    const QString generatedText = QStringLiteral(
        "{\"title\":\"Petualangan\",\"genre\":\"Fantasi\","
        "\"parts\":[{\"text\":\"Awal cerita.\"},"
        "{\"text\":\"Akhir cerita.\"}]}");
    const QByteArray response = QJsonDocument(QJsonObject{
        {"candidates", QJsonArray{QJsonObject{
            {"content", QJsonObject{
                {"parts", QJsonArray{QJsonObject{{"text", generatedText}}}}
            }}
        }}}
    }).toJson(QJsonDocument::Compact);
    QVariantMap story;
    QString parseFailure;
    try {
        story = jule::games::StoryGenerator::parseResponse(response);
    } catch (const std::exception &error) {
        parseFailure = QString::fromLocal8Bit(error.what());
    }
    QVERIFY2(parseFailure.isEmpty(), qPrintable(parseFailure));
    QCOMPARE(story.value("title").toString(), QString("Petualangan"));
    QCOMPARE(story.value("genre").toString(), QString("Fantasi"));
    QCOMPARE(story.value("text").toString(),
             QString("Awal cerita.\nAkhir cerita."));
    QCOMPARE(story.value("parts").toStringList().size(), 2);

    bool invalidOutputRejected = false;
    try {
        jule::games::StoryGenerator::parseResponse(
            R"({"candidates":[{"content":{"parts":[{"text":"not a story"}]}}]})");
    } catch (const std::runtime_error &) {
        invalidOutputRejected = true;
    }
    QVERIFY(invalidOutputRejected);
}

void StoryEngineTest::savesListsAndLoadsStories()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::games::StoryStore store(directory.filePath("stories.json"));
    const QString id = store.save(
        "Petualangan", "Fantasi", "Awal cerita. Lalu berakhir.");
    QVERIFY(!id.isEmpty());

    const QVariantList stories = store.list();
    QCOMPARE(stories.size(), 1);
    QCOMPARE(stories.first().toMap().value("id").toString(), id);
    const QVariantMap loaded = store.load(id);
    QCOMPARE(loaded.value("title").toString(), QString("Petualangan"));
    QCOMPARE(loaded.value("genre").toString(), QString("Fantasi"));
    QCOMPARE(loaded.value("text").toString(),
             QString("Awal cerita. Lalu berakhir."));
    QVERIFY(store.load("missing").isEmpty());

    jule::games::StoryEngine engine;
    QVERIFY(engine.start(
        loaded.value("title").toString(),
        loaded.value("genre").toString(),
        loaded.value("text").toString()));
    QCOMPARE(engine.publicState().value("totalSentences").toInt(), 2);
}

QTEST_GUILESS_MAIN(StoryEngineTest)

#include "story_engine_test.moc"
