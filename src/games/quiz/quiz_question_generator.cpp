#include "quiz_question_generator.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace jule::games {
namespace {

constexpr qsizetype kMaximumResponseBytes = 512 * 1024;
constexpr qsizetype kMaximumQuestions = 15;
constexpr qsizetype kMinimumQuestions = 5;
constexpr qsizetype kMaximumClueLength = 500;
constexpr qsizetype kMaximumAnswerLength = 200;

[[noreturn]] void fail(const QString &message)
{
    throw std::runtime_error(message.toStdString());
}

QString firstString(const QJsonObject &object, const QStringList &keys)
{
    for (const QString &key : keys) {
        const QJsonValue value = object.value(key);
        if (value.isString() && !value.toString().trimmed().isEmpty()) {
            return value.toString().trimmed();
        }
    }
    return {};
}

QString truncateAtWordBoundary(QString text, qsizetype maximumLength)
{
    if (text.size() <= maximumLength) {
        return text;
    }
    text.truncate(maximumLength);
    const qsizetype lastSpace = text.lastIndexOf(QLatin1Char(' '));
    if (lastSpace > 0) {
        text.truncate(lastSpace);
    }
    return text.trimmed();
}

} // namespace

QuizQuestionGenerator::QuizQuestionGenerator(QString questionsFilePath)
    : QObject(nullptr),
      questionsFilePath_(std::move(questionsFilePath)),
      networkAccessManager_(this)
{
    if (questionsFilePath_.isEmpty() ||
        !QFileInfo(questionsFilePath_).isAbsolute()) {
        fail("Quiz question storage requires an absolute file path.");
    }
}

bool QuizQuestionGenerator::generate(
    const QString &rawTopic,
    const QString &apiKey,
    const QString &model)
{
    if (reply_) {
        emit failed(QStringLiteral("Pembuatan soal Gemini sedang berjalan."));
        return false;
    }
    const QString topic = rawTopic.trimmed().isEmpty()
        ? QStringLiteral("umum")
        : rawTopic.trimmed();
    if (topic.size() > 100 || apiKey.trimmed().isEmpty() ||
        model.trimmed().isEmpty()) {
        emit failed(QStringLiteral("Tema, API key, atau model Gemini tidak valid."));
        return false;
    }

    const QString prompt = QStringLiteral(
        "Buat tepat 15 soal bertema: \"%1\".\n\n"
        "Aturan:\n"
        "1. Format JSON Array dengan properti \"no\", \"clue\", dan \"answer\".\n"
        "2. \"no\" nomor urut 1 sampai 15.\n"
        "3. \"answer\" boleh 1 atau 2 kata.\n"
        "4. Huruf kecil semua.\n"
        "5. Tanpa markdown dan tanpa penjelasan tambahan.\n"
        "6. Gunakan kata umum yang dikenal dan relevan dengan tema.\n"
        "7. Clue tidak boleh memuat jawaban atau kata dasarnya.\n"
        "8. Gunakan bahasa Indonesia atau Inggris sesuai konteks.\n"
        "Keluarkan hanya JSON array.")
        .arg(topic);
    const QJsonObject requestBody{
        {"contents", QJsonArray{
            QJsonObject{{"parts", QJsonArray{
                QJsonObject{{"text", prompt}}
            }}}
        }},
        {"generationConfig", QJsonObject{
            {"temperature", 0.7},
            {"topP", 0.9},
            {"maxOutputTokens", 5000}
        }}
    };

    const QString encodedModel = QString::fromLatin1(
        QUrl::toPercentEncoding(model.trimmed()));
    const QUrl endpoint(QStringLiteral(
        "https://generativelanguage.googleapis.com/v1beta/models/%1:generateContent")
            .arg(encodedModel));
    QNetworkRequest request(endpoint);
    request.setHeader(
        QNetworkRequest::ContentTypeHeader,
        QStringLiteral("application/json"));
    request.setAttribute(
        QNetworkRequest::RedirectPolicyAttribute,
        QNetworkRequest::ManualRedirectPolicy);
    request.setRawHeader("x-goog-api-key", apiKey.trimmed().toUtf8());

    reply_ = networkAccessManager_.post(
        request,
        QJsonDocument(requestBody).toJson(QJsonDocument::Compact));
    emit runningChanged(true);
    QTimer::singleShot(60000, reply_, [reply = reply_] {
        if (reply->isRunning()) {
            reply->abort();
        }
    });
    connect(reply_, &QNetworkReply::finished, this, [this] {
        QNetworkReply *finishedReply = reply_;
        reply_ = nullptr;
        finishedReply->deleteLater();
        emit runningChanged(false);

        if (finishedReply->error() != QNetworkReply::NoError) {
            emit failed(QStringLiteral("Permintaan Gemini gagal: %1")
                .arg(finishedReply->errorString()));
            return;
        }
        const QByteArray responseBody = finishedReply->readAll();
        if (responseBody.size() > kMaximumResponseBytes) {
            emit failed(QStringLiteral("Respons Gemini melebihi batas ukuran."));
            return;
        }
        try {
            const QVariantList questions = parseResponse(responseBody);
            saveQuestions(questions);
            emit generated(questions);
        } catch (const std::exception &error) {
            emit failed(QString::fromLocal8Bit(error.what()));
        }
    });
    return true;
}

bool QuizQuestionGenerator::isRunning() const
{
    return reply_ != nullptr;
}

QVariantList QuizQuestionGenerator::parseResponse(const QByteArray &responseBody)
{
    if (responseBody.isEmpty() || responseBody.size() > kMaximumResponseBytes) {
        fail("Respons Gemini kosong atau melebihi batas ukuran.");
    }
    QJsonParseError responseError;
    const QJsonDocument response =
        QJsonDocument::fromJson(responseBody, &responseError);
    if (responseError.error != QJsonParseError::NoError || !response.isObject()) {
        fail("Respons Gemini bukan JSON yang valid.");
    }
    const QJsonArray candidates = response.object().value("candidates").toArray();
    if (candidates.isEmpty()) {
        fail("Gemini tidak mengembalikan kandidat soal.");
    }
    QString output;
    const QJsonArray parts = candidates.first().toObject()
        .value("content").toObject().value("parts").toArray();
    for (const QJsonValue &part : parts) {
        if (part.isObject()) {
            output += part.toObject().value("text").toString();
        }
    }
    output.remove(QRegularExpression(
        QStringLiteral("```(?:json)?"),
        QRegularExpression::CaseInsensitiveOption));
    const qsizetype arrayStart = output.indexOf(QLatin1Char('['));
    const qsizetype arrayEnd = output.lastIndexOf(QLatin1Char(']'));
    if (arrayStart < 0 || arrayEnd < arrayStart) {
        fail("Output Gemini tidak berisi JSON array soal.");
    }

    QJsonParseError arrayError;
    const QJsonDocument questionDocument = QJsonDocument::fromJson(
        output.mid(arrayStart, arrayEnd - arrayStart + 1).toUtf8(),
        &arrayError);
    if (arrayError.error != QJsonParseError::NoError ||
        !questionDocument.isArray()) {
        fail("JSON array soal dari Gemini tidak valid.");
    }

    QVariantList questions;
    QSet<QString> answers;
    const QRegularExpression whitespace(QStringLiteral("\\s+"));
    const QRegularExpression answerCharacters(QStringLiteral("[^\\p{L}\\p{N} ]"));
    const QRegularExpression clueCharacters(QStringLiteral("[^\\p{L}\\p{N}\\s?!.,%:/()+=_-]"));
    for (const QJsonValue &value : questionDocument.array()) {
        if (!value.isObject()) {
            continue;
        }
        const QJsonObject question = value.toObject();
        QString clue = firstString(question, {"clue", "pertanyaan"});
        QString answer = firstString(question, {"answer", "jawaban"});
        clue.replace(QLatin1Char('\n'), QLatin1Char(' '));
        clue.replace(QLatin1Char('\r'), QLatin1Char(' '));
        clue.replace(whitespace, QStringLiteral(" "));
        clue.remove(clueCharacters);
        clue = truncateAtWordBoundary(clue.trimmed(), kMaximumClueLength);
        answer = answer.toLower();
        answer.remove(answerCharacters);
        answer.replace(whitespace, QStringLiteral(" "));
        answer = answer.trimmed();

        const QString answerKey = answer.toCaseFolded();
        const QStringList answerWords = answer.split(
            QLatin1Char(' '), Qt::SkipEmptyParts);
        if (clue.size() <= 3 || answer.size() < 2 ||
            answer.size() > kMaximumAnswerLength ||
            answerWords.isEmpty() || answerWords.size() > 2 ||
            answers.contains(answerKey)) {
            continue;
        }
        answers.insert(answerKey);
        questions.push_back(QVariantMap{
            {"no", questions.size() + 1},
            {"clue", clue},
            {"answer", answer}
        });
        if (questions.size() == kMaximumQuestions) {
            break;
        }
    }

    if (questions.size() < kMinimumQuestions) {
        fail(QStringLiteral("Soal valid dari Gemini kurang dari %1.")
            .arg(kMinimumQuestions));
    }
    return questions;
}

void QuizQuestionGenerator::saveQuestions(const QVariantList &questions) const
{
    const QString parentDirectory = QFileInfo(questionsFilePath_).absolutePath();
    if (!QDir().mkpath(parentDirectory)) {
        fail("Could not create the quiz questions directory.");
    }
    const QByteArray contents = QJsonDocument::fromVariant(QVariant(questions))
        .toJson(QJsonDocument::Indented);
    QSaveFile file(questionsFilePath_);
    if (!file.open(QIODevice::WriteOnly)) {
        fail("Could not open the generated quiz questions file.");
    }
    if (file.write(contents) != contents.size()) {
        file.cancelWriting();
        fail("Could not write the generated quiz questions file.");
    }
    if (!file.commit()) {
        fail("Could not atomically save the generated quiz questions.");
    }
}

QVariantList QuizQuestionGenerator::loadSavedQuestions() const
{
    QFile file(questionsFilePath_);
    if (!file.exists()) {
        return {};
    }
    if (!file.open(QIODevice::ReadOnly)) {
        fail("Could not open the saved quiz questions file.");
    }
    if (file.size() <= 0 || file.size() > kMaximumResponseBytes) {
        fail("Saved quiz questions file has an invalid size.");
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isArray() ||
        document.array().size() > kMaximumQuestions) {
        fail("Saved quiz questions file is invalid.");
    }
    for (const QJsonValue &question : document.array()) {
        if (!question.isObject() ||
            !question.toObject().value("clue").isString() ||
            !question.toObject().value("answer").isString()) {
            fail("Saved quiz questions contain an invalid entry.");
        }
    }
    return document.array().toVariantList();
}

} // namespace jule::games
