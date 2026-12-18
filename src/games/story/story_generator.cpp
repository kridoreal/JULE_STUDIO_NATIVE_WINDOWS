#include "story_generator.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QStringList>
#include <QTimer>
#include <QUrl>

#include <stdexcept>

namespace jule::games {
namespace {

constexpr qsizetype kMaximumResponseBytes = 512 * 1024;
constexpr qsizetype kMaximumStoryCharacters = 200000;
constexpr qsizetype kMaximumParts = 200;

QString generatedText(const QJsonObject &object)
{
    QString output;
    const QJsonArray candidates = object.value("candidates").toArray();
    if (candidates.isEmpty()) return output;
    const QJsonArray parts = candidates.first().toObject()
        .value("content").toObject().value("parts").toArray();
    for (const QJsonValue &part : parts) {
        if (part.isObject()) output += part.toObject().value("text").toString();
    }
    return output;
}

} // namespace

StoryGenerator::StoryGenerator(QObject *parent)
    : QObject(parent),
      networkAccessManager_(this)
{
}

bool StoryGenerator::generate(
    const QString &rawTopic,
    const QString &apiKey,
    const QString &model)
{
    if (reply_) {
        emit failed(QStringLiteral("Pembuatan cerita Gemini sedang berjalan."));
        return false;
    }
    const QString topic = rawTopic.trimmed().isEmpty()
        ? QStringLiteral("Petualangan")
        : rawTopic.trimmed();
    const QString safeModel = model.trimmed();
    if (topic.size() > 120 || apiKey.trimmed().isEmpty() ||
        safeModel.isEmpty() || safeModel.size() > 128) {
        emit failed(QStringLiteral("Tema, API key, atau model Gemini tidak valid."));
        return false;
    }

    const QString prompt = QStringLiteral(
        "Tulis cerita original berbahasa Indonesia berdasarkan topik: \"%1\". "
        "Buat alur utuh dengan karakter dan dialog alami, resolusi yang hangat, "
        "tanpa markdown atau emoji. Bagi cerita menjadi paragraf narasi berurutan; "
        "setiap paragraf maksimal empat kalimat. Panjang total sekitar 3000 kata. "
        "Jangan meniru karya atau karakter berhak cipta. Keluarkan JSON saja "
        "dengan bentuk {\"title\":\"...\",\"genre\":\"...\","
        "\"parts\":[{\"text\":\"paragraf\"}]}.")
        .arg(topic);
    const QJsonObject requestBody{
        {"contents", QJsonArray{
            QJsonObject{{"parts", QJsonArray{
                QJsonObject{{"text", prompt}}
            }}}
        }},
        {"generationConfig", QJsonObject{
            {"temperature", 0.8},
            {"maxOutputTokens", 8192},
            {"responseMimeType", "application/json"},
            {"responseSchema", QJsonObject{
                {"type", "OBJECT"},
                {"properties", QJsonObject{
                    {"title", QJsonObject{{"type", "STRING"}}},
                    {"genre", QJsonObject{{"type", "STRING"}}},
                    {"parts", QJsonObject{
                        {"type", "ARRAY"},
                        {"items", QJsonObject{
                            {"type", "OBJECT"},
                            {"properties", QJsonObject{
                                {"text", QJsonObject{{"type", "STRING"}}}
                            }},
                            {"required", QJsonArray{"text"}}
                        }}
                    }}
                }},
                {"required", QJsonArray{"title", "genre", "parts"}}
            }}
        }}
    };
    const QString encodedModel = QString::fromLatin1(
        QUrl::toPercentEncoding(safeModel));
    QNetworkRequest request(QUrl(QStringLiteral(
        "https://generativelanguage.googleapis.com/v1beta/models/%1:generateContent")
            .arg(encodedModel)));
    request.setHeader(
        QNetworkRequest::ContentTypeHeader,
        QStringLiteral("application/json"));
    request.setAttribute(
        QNetworkRequest::RedirectPolicyAttribute,
        QNetworkRequest::ManualRedirectPolicy);
    request.setRawHeader("x-goog-api-key", apiKey.trimmed().toUtf8());
    reply_ = networkAccessManager_.post(
        request, QJsonDocument(requestBody).toJson(QJsonDocument::Compact));
    emit runningChanged(true);
    QTimer::singleShot(90000, reply_, [reply = reply_] {
        if (reply->isRunning()) reply->abort();
    });
    connect(reply_, &QNetworkReply::finished, this, [this] {
        QNetworkReply *finishedReply = reply_;
        reply_ = nullptr;
        finishedReply->deleteLater();
        emit runningChanged(false);
        if (finishedReply->error() != QNetworkReply::NoError) {
            emit failed(QStringLiteral("Permintaan cerita Gemini gagal: %1")
                            .arg(finishedReply->errorString()));
            return;
        }
        const QByteArray responseBody = finishedReply->readAll();
        if (responseBody.size() > kMaximumResponseBytes) {
            emit failed(QStringLiteral("Respons cerita Gemini melebihi batas ukuran."));
            return;
        }
        try {
            emit generated(parseResponse(responseBody));
        } catch (const std::exception &error) {
            emit failed(QString::fromLocal8Bit(error.what()));
        }
    });
    return true;
}

bool StoryGenerator::isRunning() const
{
    return reply_ != nullptr;
}

QVariantMap StoryGenerator::parseResponse(const QByteArray &responseBody)
{
    const auto fail = [](const char *message) -> void {
        throw std::runtime_error(message);
    };
    if (responseBody.isEmpty() || responseBody.size() > kMaximumResponseBytes) {
        fail("Respons cerita Gemini kosong atau melebihi batas.");
    }
    QJsonParseError parseError;
    const QJsonDocument wrapper =
        QJsonDocument::fromJson(responseBody, &parseError);
    if (parseError.error != QJsonParseError::NoError || !wrapper.isObject()) {
        fail("Respons Gemini untuk cerita bukan JSON yang valid.");
    }

    QString output = generatedText(wrapper.object());
    output.remove(QRegularExpression(
        QStringLiteral("```(?:json)?"), QRegularExpression::CaseInsensitiveOption));
    const qsizetype objectStart = output.indexOf(QLatin1Char('{'));
    const qsizetype objectEnd = output.lastIndexOf(QLatin1Char('}'));
    if (objectStart < 0 || objectEnd < objectStart) {
        fail("Output Gemini tidak berisi objek cerita JSON.");
    }
    const QByteArray json = output.mid(
        objectStart, objectEnd - objectStart + 1).toUtf8();
    QJsonParseError storyError;
    const QJsonDocument storyDocument =
        QJsonDocument::fromJson(json, &storyError);
    if (storyError.error != QJsonParseError::NoError ||
        !storyDocument.isObject()) {
        fail("Objek cerita Gemini tidak valid.");
    }
    const QJsonObject source = storyDocument.object();
    const QString title = source.value("title").toString().trimmed();
    const QString genre = source.value("genre").toString().trimmed();
    const QJsonArray parts = source.value("parts").toArray();
    if (title.isEmpty() || title.size() > 200 ||
        genre.isEmpty() || genre.size() > 80 ||
        parts.isEmpty() || parts.size() > kMaximumParts) {
        fail("Metadata atau jumlah bagian cerita Gemini tidak valid.");
    }

    QStringList textParts;
    qsizetype totalCharacters = 0;
    for (const QJsonValue &value : parts) {
        if (!value.isObject()) continue;
        const QString text = value.toObject().value("text").toString().trimmed();
        if (text.isEmpty()) continue;
        totalCharacters += text.size();
        if (totalCharacters > kMaximumStoryCharacters) {
            fail("Cerita Gemini melebihi batas karakter.");
        }
        textParts.push_back(text);
    }
    if (textParts.isEmpty()) fail("Cerita Gemini tidak memiliki teks.");
    return {
        {"title", title},
        {"genre", genre},
        {"text", textParts.join(QLatin1Char('\n'))},
        {"parts", textParts},
        {"author", QStringLiteral("Gemini")}
    };
}

} // namespace jule::games
