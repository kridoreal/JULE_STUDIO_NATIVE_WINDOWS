#include "singer_audio_player.h"

#include <QPointer>
#include <QUrl>

#include <utility>

namespace jule::games {

SingerAudioPlayer::SingerAudioPlayer(WindowsSapiTts &sapi, QObject *parent)
    : QObject(parent),
      sapi_(sapi)
{
    player_.setAudioOutput(&audioOutput_);
    connect(&player_, &QMediaPlayer::mediaStatusChanged,
            this, [this](QMediaPlayer::MediaStatus status) {
        if (status == QMediaPlayer::EndOfMedia) finish(true);
    });
    connect(&player_, &QMediaPlayer::errorOccurred, this,
            [this](QMediaPlayer::Error error, const QString &message) {
        if (error != QMediaPlayer::NoError) finish(false, message);
    });
}

SingerAudioPlayer::~SingerAudioPlayer()
{
    stop();
}

void SingerAudioPlayer::speak(
    const QString &text,
    const QString &voice,
    double rate,
    double volume,
    Completion completion)
{
    stop();
    const quint64 generation = ++generation_;
    completion_ = std::move(completion);
    paused_ = false;
    ready_ = false;
    audioOutput_.setVolume(static_cast<float>(qBound(0.0, volume, 1.0)));

    const QPointer<SingerAudioPlayer> guard(this);
    sapi_.synthesize(
        text, voice, rate, volume,
        [guard, generation](bool success,
                            const QByteArray &wav,
                            const QString &error) {
            if (!guard || generation != guard->generation_) return;
            if (!success || wav.isEmpty()) {
                guard->finish(
                    false,
                    error.isEmpty()
                        ? QStringLiteral("Windows SAPI menghasilkan audio kosong.")
                        : error);
                return;
            }

            guard->audioBuffer_.close();
            guard->audioBuffer_.setData(wav);
            if (!guard->audioBuffer_.open(QIODevice::ReadOnly)) {
                guard->finish(false, QStringLiteral("Audio Singer tidak dapat dibuka."));
                return;
            }
            guard->player_.setSourceDevice(
                &guard->audioBuffer_, QUrl(QStringLiteral("singer.wav")));
            guard->ready_ = true;
            if (!guard->paused_) guard->player_.play();
        });
}

void SingerAudioPlayer::pause()
{
    paused_ = true;
    if (ready_) player_.pause();
}

void SingerAudioPlayer::resume()
{
    if (!paused_) return;
    paused_ = false;
    if (ready_) player_.play();
}

void SingerAudioPlayer::stop()
{
    ++generation_;
    paused_ = false;
    ready_ = false;
    completion_ = {};
    player_.stop();
    player_.setSource(QUrl());
    audioBuffer_.close();
    audioBuffer_.setData({});
}

void SingerAudioPlayer::finish(bool success, const QString &error)
{
    if (!completion_) return;
    Completion completion = std::move(completion_);
    ready_ = false;
    player_.stop();
    player_.setSource(QUrl());
    audioBuffer_.close();
    audioBuffer_.setData({});
    if (!success) {
        emit playbackFailed(error.isEmpty()
            ? QStringLiteral("Pemutaran audio Singer gagal.")
            : error);
    }
    completion();
}

} // namespace jule::games
