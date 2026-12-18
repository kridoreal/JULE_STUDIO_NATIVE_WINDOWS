#include "bot_chat_responder.h"

#include <QSignalSpy>
#include <QtTest>

class BotChatResponderTest final : public QObject
{
    Q_OBJECT

private slots:
    void filtersCommandsAndUnaddressedChat();
    void parsesAndBoundsGeminiResponses();
    void fallsBackAndAppliesPerUserCooldown();
    void providesContextualFallbackResponses();
};

void BotChatResponderTest::filtersCommandsAndUnaddressedChat()
{
    QVERIFY(jule::BotChatResponder::shouldRespond("JULE, apa kabar?"));
    QVERIFY(jule::BotChatResponder::shouldRespond("Ini pertanyaan?"));
    QVERIFY(!jule::BotChatResponder::shouldRespond("!join"));
    QVERIFY(!jule::BotChatResponder::shouldRespond("Halo semuanya"));
}

void BotChatResponderTest::parsesAndBoundsGeminiResponses()
{
    const QByteArray response = R"({
        "candidates": [{
            "content": {
                "parts": [
                    {"text": "JULE: **Halo**"},
                    {"text": "senang kamu datang!"}
                ]
            }
        }]
    })";
    QCOMPARE(
        jule::BotChatResponder::parseResponse(response),
        QString("Halo senang kamu datang!"));
    QVERIFY(jule::BotChatResponder::parseResponse("{").isEmpty());
    QVERIFY(jule::BotChatResponder::parseResponse(
        QByteArray(64 * 1024 + 1, 'x')).isEmpty());
}

void BotChatResponderTest::fallsBackAndAppliesPerUserCooldown()
{
    jule::BotChatResponder responder;
    QSignalSpy replies(&responder, &jule::BotChatResponder::replyReady);
    QVERIFY(replies.isValid());
    responder.setEnabled(true);

    QVERIFY(responder.submit(
        "youtube", "channel-user-1", "Rani", "Halo JULE", "event-1"));
    QCOMPARE(replies.size(), 1);
    QCOMPARE(replies.first().at(3).toString(),
             QString("Aku belum bisa jawab itu dengan yakin sekarang, Rani. "
                     "Coba kirim ulang singkat dan aku bantu."));
    QVERIFY(!responder.submit(
        "youtube", "channel-user-1", "Rani", "JULE, apa kabar?", "event-2"));
    QVERIFY(!responder.submit(
        "youtube", "channel-user-1", "Rani", "!join", "event-3"));

    responder.setEnabled(false);
    QVERIFY(!responder.submit(
        "youtube", "channel-user-2", "Bima", "JULE, halo", "event-4"));
}

void BotChatResponderTest::providesContextualFallbackResponses()
{
    QCOMPARE(
        jule::BotChatResponder::fallbackResponse("Rani", "Halo!"),
        QString("Halo, Rani! Senang kamu mampir ke live."));
    QVERIFY(jule::BotChatResponder::fallbackResponse(
        "Viewer", "Kamu siapa?").contains("co-host virtual"));
    QVERIFY(jule::BotChatResponder::fallbackResponse(
        "Viewer", "Makasih banyak").contains("Sama-sama"));
    QVERIFY(jule::BotChatResponder::fallbackResponse(
        "", "Siapa pemenangnya?").contains("belum bisa jawab"));
}

QTEST_GUILESS_MAIN(BotChatResponderTest)

#include "bot_chat_responder_test.moc"
