#include "games/quiz/quiz_question_generator.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <stdexcept>

namespace {

QByteArray makeGeminiResponse(int questionCount, bool addDuplicate = false)
{
    QJsonArray generated;
    for (int index = 1; index <= questionCount; ++index) {
        generated.push_back(QJsonObject{
            {"no", index},
            {"clue", QStringLiteral("Clue\nfor item %1?!").arg(index)},
            {"answer", QStringLiteral("Answer %1!").arg(index)}
        });
    }
    if (addDuplicate) {
        generated.push_back(QJsonObject{
            {"no", questionCount + 1},
            {"clue", "Another clue"},
            {"answer", "ANSWER 1"}
        });
        generated.push_back(QJsonObject{
            {"no", questionCount + 2},
            {"clue", "Too short answer"},
            {"answer", "x"}
        });
    }

    const QByteArray output = QJsonDocument(generated).toJson(QJsonDocument::Compact);
    return QJsonDocument(QJsonObject{
        {"candidates", QJsonArray{
            QJsonObject{
                {"content", QJsonObject{
                    {"parts", QJsonArray{
                        QJsonObject{
                            {"text", QStringLiteral("```json\n") +
                                QString::fromUtf8(output) +
                                QStringLiteral("\n```")}
                        }
                    }}
                }}
            }
        }}
    }).toJson(QJsonDocument::Compact);
}

} // namespace

class QuizQuestionGeneratorTest final : public QObject
{
    Q_OBJECT

private slots:
    void normalizesAndDeduplicatesGeneratedQuestions();
    void rejectsMalformedOrInsufficientOutput();
    void rejectsMissingApiKeyWithoutNetworkRequest();
    void loadsSavedQuestionsAndReportsCorruption();
};

void QuizQuestionGeneratorTest::normalizesAndDeduplicatesGeneratedQuestions()
{
    const QVariantList questions =
        jule::games::QuizQuestionGenerator::parseResponse(makeGeminiResponse(6, true));

    QCOMPARE(questions.size(), 6);
    const QVariantMap first = questions.first().toMap();
    QCOMPARE(first.value("no").toInt(), 1);
    QCOMPARE(first.value("clue").toString(), QString("Clue for item 1?!"));
    QCOMPARE(first.value("answer").toString(), QString("answer 1"));
    QCOMPARE(questions.last().toMap().value("no").toInt(), 6);
}

void QuizQuestionGeneratorTest::rejectsMalformedOrInsufficientOutput()
{
    QVERIFY_EXCEPTION_THROWN(
        jule::games::QuizQuestionGenerator::parseResponse("{}"),
        std::runtime_error);
    QVERIFY_EXCEPTION_THROWN(
        jule::games::QuizQuestionGenerator::parseResponse(makeGeminiResponse(4)),
        std::runtime_error);
}

void QuizQuestionGeneratorTest::rejectsMissingApiKeyWithoutNetworkRequest()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    jule::games::QuizQuestionGenerator generator(
        directory.filePath("quiz-questions.json"));
    QSignalSpy failures(&generator, &jule::games::QuizQuestionGenerator::failed);

    QVERIFY(!generator.generate("geografi", QString(), "gemini-2.5-flash"));
    QCOMPARE(failures.size(), 1);
    QVERIFY(!generator.isRunning());
}

void QuizQuestionGeneratorTest::loadsSavedQuestionsAndReportsCorruption()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString filePath = directory.filePath("quiz-questions.json");
    jule::games::QuizQuestionGenerator generator(filePath);
    QVERIFY(generator.loadSavedQuestions().isEmpty());

    QFile file(filePath);
    QVERIFY(file.open(QIODevice::WriteOnly));
    const QByteArray validQuestions = R"([{"no":1,"clue":"Fruit clue","answer":"apple"}])";
    QCOMPARE(file.write(validQuestions), qint64(validQuestions.size()));
    file.close();
    QCOMPARE(generator.loadSavedQuestions().size(), 1);

    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(file.write("{broken"), qint64(7));
    file.close();
    QVERIFY_EXCEPTION_THROWN(generator.loadSavedQuestions(), std::runtime_error);
}

QTEST_GUILESS_MAIN(QuizQuestionGeneratorTest)

#include "quiz_question_generator_test.moc"
