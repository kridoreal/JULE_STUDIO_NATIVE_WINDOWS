#pragma once

#include <QByteArray>
#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QString>
#include <QVariantList>

namespace jule::games {

class QuizQuestionGenerator final : public QObject
{
    Q_OBJECT

public:
    explicit QuizQuestionGenerator(QString questionsFilePath);

    bool generate(
        const QString &topic,
        const QString &apiKey,
        const QString &model);
    bool isRunning() const;
    static QVariantList parseResponse(const QByteArray &responseBody);
    QVariantList loadSavedQuestions() const;

signals:
    void generated(const QVariantList &questions);
    void failed(const QString &message);
    void runningChanged(bool running);

private:
    void saveQuestions(const QVariantList &questions) const;

    QString questionsFilePath_;
    QNetworkAccessManager networkAccessManager_;
    QNetworkReply *reply_ = nullptr;
};

} // namespace jule::games
