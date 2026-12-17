#pragma once

#include <QObject>
#include <QAudioSource>
#include <QIODevice>
#include <QProcess>
#include <QTimer>

namespace jule {

class SpeechTranscriptionManager final : public QObject
{
    Q_OBJECT

public:
    explicit SpeechTranscriptionManager(QObject *parent = nullptr);
    ~SpeechTranscriptionManager() override;

    bool start(const QString &apiKey, const QString &language = "id");
    void stop();
    bool isRunning() const;
    QVariantMap state() const;

signals:
    void captionReceived(const QVariantMap &caption);
    void statusChanged(const QString &status, const QString &message = {});

private slots:
    void captureAudio();
    void processOutput();

private:
    QProcess *process_ = nullptr;
    QAudioSource *audioSource_ = nullptr;
    QIODevice *audioDevice_ = nullptr;
    QTimer captureTimer_;
    QByteArray outputBuffer_;
    QString status_ = "stopped";
    QString lastError_;
};

} // namespace jule
