#include "media_share_engine.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStringList>
#include <QUrl>
#include <QUrlQuery>
#include <QUuid>

#include <utility>

namespace jule::games {
namespace {

constexpr int kMaximumQueueSize = 25;
constexpr int kMaximumHistorySize = 100;
constexpr qint64 kMaximumStoreBytes = 1024 * 1024;
constexpr int kMinimumDurationSeconds = 5;
constexpr int kMaximumDurationSeconds = 120;
constexpr int kMaximumUsernameLength = 64;
constexpr int kMaximumMessageLength = 140;

bool validVideoId(const QString &value)
{
    static const QRegularExpression expression(QStringLiteral("^[A-Za-z0-9_-]{11}$"));
    return expression.match(value).hasMatch();
}

bool validSpotifyId(const QString &value)
{
    static const QRegularExpression expression(QStringLiteral("^[A-Za-z0-9]{22}$"));
    return expression.match(value).hasMatch();
}

QVariantMap normalizeMediaUrl(const QString &rawUrl)
{
    const QUrl url(rawUrl.trimmed(), QUrl::StrictMode);
    if (!url.isValid() || url.scheme() != QStringLiteral("https") ||
        !url.userName().isEmpty() || !url.password().isEmpty() ||
        (url.port(-1) != -1 && url.port(-1) != 443)) {
        return {};
    }

    const QString host = url.host().toLower();
    const QStringList youtubeHosts = {
        QStringLiteral("youtube.com"), QStringLiteral("www.youtube.com"),
        QStringLiteral("m.youtube.com"), QStringLiteral("music.youtube.com"),
        QStringLiteral("youtube-nocookie.com"), QStringLiteral("www.youtube-nocookie.com"),
        QStringLiteral("youtu.be")
    };
    if (youtubeHosts.contains(host)) {
        QString videoId;
        const QStringList segments = url.path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
        if (host == QStringLiteral("youtu.be") && !segments.isEmpty()) {
            videoId = segments.first();
        } else if (segments.size() >= 2 &&
                   (segments.first().toLower() == QStringLiteral("shorts") ||
                    segments.first().toLower() == QStringLiteral("embed") ||
                    segments.first().toLower() == QStringLiteral("live") ||
                    segments.first().toLower() == QStringLiteral("v"))) {
            videoId = segments.at(1);
        } else if (segments.isEmpty() || segments.first() == QStringLiteral("watch")) {
            videoId = QUrlQuery(url).queryItemValue(QStringLiteral("v"));
        }
        if (!validVideoId(videoId)) {
            return {};
        }
        return {
            {"platform", !segments.isEmpty() &&
                     segments.first().toLower() == QStringLiteral("shorts")
                 ? QStringLiteral("youtube_shorts") : QStringLiteral("youtube")},
            {"provider", QStringLiteral("youtube")},
            {"playbackType", QStringLiteral("youtube_iframe")},
            {"videoId", videoId},
            {"mediaUrl", QStringLiteral("https://www.youtube.com/watch?v=%1").arg(videoId)},
            {"normalizedUrl", QStringLiteral("https://www.youtube.com/watch?v=%1").arg(videoId)},
            {"embedUrl", QStringLiteral("https://www.youtube-nocookie.com/embed/%1?enablejsapi=1&autoplay=1&rel=0&modestbranding=1")
                 .arg(videoId)},
            {"title", QStringLiteral("YouTube video")}
        };
    }

    const QStringList tiktokHosts = {
        QStringLiteral("tiktok.com"), QStringLiteral("www.tiktok.com"),
        QStringLiteral("m.tiktok.com")
    };
    if (tiktokHosts.contains(host)) {
        static const QRegularExpression expression(
            QStringLiteral("^/@([^/]{1,64})/video/([0-9]{1,32})/?$"),
            QRegularExpression::CaseInsensitiveOption);
        const auto match = expression.match(url.path());
        if (!match.hasMatch()) {
            return {};
        }
        const QString videoId = match.captured(2);
        return {
            {"platform", QStringLiteral("tiktok")},
            {"provider", QStringLiteral("tiktok")},
            {"playbackType", QStringLiteral("tiktok_embed")},
            {"videoId", videoId},
            {"mediaUrl", QStringLiteral("https://www.tiktok.com/@%1/video/%2")
                 .arg(match.captured(1), videoId)},
            {"normalizedUrl", QStringLiteral("https://www.tiktok.com/@%1/video/%2")
                 .arg(match.captured(1), videoId)},
            {"embedUrl", QStringLiteral("https://www.tiktok.com/player/v1/%1?autoplay=1&loop=0&music_info=0&description=0")
                 .arg(videoId)},
            {"title", QStringLiteral("TikTok video")}
        };
    }

    const QStringList spotifyHosts = {
        QStringLiteral("spotify.com"), QStringLiteral("open.spotify.com")
    };
    if (spotifyHosts.contains(host)) {
        const QStringList segments = url.path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
        qsizetype typeIndex = 0;
        if (!segments.isEmpty() &&
            QRegularExpression(QStringLiteral("^intl-[a-z]{2}(?:-[a-z]{2})?$"),
                QRegularExpression::CaseInsensitiveOption).match(segments.first()).hasMatch()) {
            typeIndex = 1;
        }
        if (typeIndex + 1 >= segments.size()) {
            return {};
        }
        const QString type = segments.at(typeIndex);
        const QString id = segments.at(typeIndex + 1);
        if ((type != QStringLiteral("track") && type != QStringLiteral("episode")) ||
            !validSpotifyId(id)) {
            return {};
        }
        return {
            {"platform", QStringLiteral("spotify")},
            {"provider", QStringLiteral("spotify")},
            {"playbackType", QStringLiteral("spotify_embed")},
            {"mediaMode", QStringLiteral("audio")},
            {"videoId", QString()},
            {"mediaUrl", QStringLiteral("https://open.spotify.com/%1/%2").arg(type, id)},
            {"normalizedUrl", QStringLiteral("https://open.spotify.com/%1/%2").arg(type, id)},
            {"embedUrl", QStringLiteral("https://open.spotify.com/embed/%1/%2").arg(type, id)},
            {"title", QStringLiteral("Spotify %1").arg(type)}
        };
    }
    return {};
}

bool validPersistedItem(const QVariantMap &item)
{
    const QVariantMap media = normalizeMediaUrl(item.value("mediaUrl").toString());
    const QString username = item.value("username").toString();
    const QString message = item.value("message").toString();
    return !item.value("id").toString().isEmpty() && !media.isEmpty() &&
        item.value("id").toString().size() <= 64 &&
        !username.trimmed().isEmpty() && username.size() <= kMaximumUsernameLength &&
        !username.contains(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f<>]"))) &&
        message.size() <= kMaximumMessageLength &&
        !message.contains(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f<>]"))) &&
        media.value("embedUrl") == item.value("embedUrl") &&
        media.value("playbackType") == item.value("playbackType") &&
        media.value("platform") == item.value("platform") &&
        item.value("durationSeconds").toInt() >= kMinimumDurationSeconds &&
        item.value("durationSeconds").toInt() <= kMaximumDurationSeconds;
}

} // namespace

MediaShareEngine::MediaShareEngine(QString filePath, QObject *parent)
    : QObject(parent),
      filePath_(std::move(filePath))
{
    load();
}

MediaShareResult MediaShareEngine::submit(
    const QString &url,
    const QString &username,
    const QString &message,
    int durationSeconds)
{
    if (storageLoadFailed_) {
        return {false, QStringLiteral("storage_error"),
                QStringLiteral("Data Media Share lokal tidak valid; antrean tidak diubah.")};
    }
    const QString cleanUsername = username.trimmed();
    QString cleanMessage = message;
    if (cleanUsername.isEmpty() || cleanUsername.size() > kMaximumUsernameLength ||
        cleanUsername.contains(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f<>]")))) {
        return {false, QStringLiteral("invalid_username"),
                QStringLiteral("Nama pengguna tidak valid.")};
    }
    cleanMessage.replace(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f]")),
                         QStringLiteral(" "));
    cleanMessage.remove(QRegularExpression(QStringLiteral("[<>]")));
    cleanMessage.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));
    cleanMessage = cleanMessage.trimmed();
    if (cleanMessage.size() > kMaximumMessageLength) {
        cleanMessage = cleanMessage.left(kMaximumMessageLength - 1) +
            QStringLiteral("…");
    }
    if (durationSeconds < kMinimumDurationSeconds ||
        durationSeconds > kMaximumDurationSeconds) {
        return {false, QStringLiteral("invalid_duration"),
                QStringLiteral("Durasi harus antara 5 dan 120 detik.")};
    }
    if (queue_.size() >= kMaximumQueueSize) {
        return {false, QStringLiteral("queue_full"),
                QStringLiteral("Antrean Media Share sudah penuh.")};
    }

    const QVariantMap media = normalizeMediaUrl(url);
    if (media.isEmpty()) {
        return {false, QStringLiteral("unsupported_url"),
                QStringLiteral("Gunakan URL publik YouTube, TikTok, atau track/episode Spotify yang valid.")};
    }

    QVariantMap item = media;
    item.insert("id", QUuid::createUuid().toString(QUuid::WithoutBraces));
    item.insert("username", cleanUsername);
    item.insert("message", cleanMessage);
    item.insert("durationSeconds", durationSeconds);
    item.insert("status", QStringLiteral("queued"));
    item.insert("createdAt", QDateTime::currentMSecsSinceEpoch());
    queue_.push_back(item);
    if (!publishMutation()) {
        queue_.removeLast();
        return {false, QStringLiteral("storage_error"),
                QStringLiteral("Media tidak ditambahkan karena penyimpanan lokal gagal.")};
    }
    return {true, {}, QStringLiteral("Media ditambahkan ke antrean."), item};
}

QVariantMap MediaShareEngine::control(const QString &rawAction)
{
    if (storageLoadFailed_) {
        return {{"success", false}, {"reason", "storage_error"}};
    }
    const QString action = rawAction.trimmed().toLower();
    const QVariantList previousQueue = queue_;
    const QVariantList previousHistory = history_;
    const QVariantMap previousCurrent = current_;
    const QString previousPlaybackStatus = playbackStatus_;
    if (action == QStringLiteral("next") || action == QStringLiteral("start")) {
        if (current_.isEmpty()) {
            if (queue_.isEmpty()) {
                return {{"success", false}, {"reason", "queue_empty"}};
            }
            current_ = queue_.takeFirst().toMap();
        } else {
            finishCurrent(QStringLiteral("skipped"));
            if (queue_.isEmpty()) {
                playbackStatus_ = QStringLiteral("idle");
                if (!publishMutation()) {
                    queue_ = previousQueue;
                    history_ = previousHistory;
                    current_ = previousCurrent;
                    playbackStatus_ = previousPlaybackStatus;
                    return {{"success", false}, {"reason", "storage_error"}};
                }
                return {{"success", true}, {"state", publicState()}};
            }
            current_ = queue_.takeFirst().toMap();
        }
        current_.insert("status", QStringLiteral("playing"));
        playbackStatus_ = QStringLiteral("playing");
    } else if (action == QStringLiteral("pause")) {
        if (current_.isEmpty() || playbackStatus_ != QStringLiteral("playing")) {
            return {{"success", false}, {"reason", "not_playing"}};
        }
        playbackStatus_ = QStringLiteral("paused");
        current_.insert("status", playbackStatus_);
    } else if (action == QStringLiteral("resume")) {
        if (current_.isEmpty() || playbackStatus_ != QStringLiteral("paused")) {
            return {{"success", false}, {"reason", "not_paused"}};
        }
        playbackStatus_ = QStringLiteral("playing");
        current_.insert("status", playbackStatus_);
    } else if (action == QStringLiteral("skip") || action == QStringLiteral("stop")) {
        if (current_.isEmpty()) {
            return {{"success", false}, {"reason", "nothing_playing"}};
        }
        finishCurrent(action == QStringLiteral("skip")
            ? QStringLiteral("skipped") : QStringLiteral("stopped"));
        playbackStatus_ = QStringLiteral("idle");
    } else if (action == QStringLiteral("clear")) {
        queue_.clear();
    } else {
        return {{"success", false}, {"reason", "unknown_action"}};
    }

    if (!publishMutation()) {
        queue_ = previousQueue;
        history_ = previousHistory;
        current_ = previousCurrent;
        playbackStatus_ = previousPlaybackStatus;
        return {{"success", false}, {"reason", "storage_error"}};
    }
    return {{"success", true}, {"state", publicState()}};
}

bool MediaShareEngine::removeQueuedItem(const QString &id)
{
    if (storageLoadFailed_) {
        return false;
    }
    for (qsizetype index = 0; index < queue_.size(); ++index) {
        if (queue_.at(index).toMap().value("id").toString() != id) {
            continue;
        }
        const QVariant removed = queue_.takeAt(index);
        if (!publishMutation()) {
            queue_.insert(index, removed);
            return false;
        }
        return true;
    }
    return false;
}

QVariantMap MediaShareEngine::publicState() const
{
    return {
        {"success", true},
        {"playbackStatus", playbackStatus_},
        {"current", current_},
        {"queue", queue_},
        {"history", history_},
        {"queueLimit", kMaximumQueueSize},
        {"historyLimit", kMaximumHistorySize},
        {"storageError", storageError_}
    };
}

bool MediaShareEngine::load()
{
    if (filePath_.isEmpty() || !QFileInfo::exists(filePath_)) {
        return true;
    }
    if (QFileInfo(filePath_).size() > kMaximumStoreBytes) {
        storageLoadFailed_ = true;
        storageError_ = QStringLiteral("Data Media Share lokal terlalu besar untuk dibaca.");
        emit persistenceError(storageError_);
        return false;
    }
    QFile file(filePath_);
    if (!file.open(QIODevice::ReadOnly)) {
        storageLoadFailed_ = true;
        storageError_ = QStringLiteral("Tidak dapat membaca data Media Share lokal.");
        emit persistenceError(storageError_);
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject() ||
        document.object().value("version").toInt() != 1) {
        storageLoadFailed_ = true;
        storageError_ = QStringLiteral("Format data Media Share lokal tidak valid.");
        emit persistenceError(storageError_);
        return false;
    }

    const QJsonObject root = document.object();
    if (!root.value("queue").isArray() ||
        !root.value("history").isArray() ||
        !root.value("current").isObject()) {
        storageLoadFailed_ = true;
        storageError_ = QStringLiteral("Struktur data Media Share lokal tidak valid.");
        emit persistenceError(storageError_);
        return false;
    }
    QVariantList loadedQueue = root.value("queue").toArray().toVariantList();
    QVariantList loadedHistory = root.value("history").toArray().toVariantList();
    QVariantMap loadedCurrent = root.value("current").toObject().toVariantMap();
    if (loadedQueue.size() > kMaximumQueueSize ||
        loadedHistory.size() > kMaximumHistorySize ||
        (!loadedCurrent.isEmpty() && !validPersistedItem(loadedCurrent))) {
        storageLoadFailed_ = true;
        storageError_ = QStringLiteral("Data Media Share lokal melampaui batas atau tidak valid.");
        emit persistenceError(storageError_);
        return false;
    }
    for (const QVariant &entry : loadedQueue) {
        if (!validPersistedItem(entry.toMap())) {
            storageLoadFailed_ = true;
            storageError_ = QStringLiteral("Item antrean Media Share lokal tidak valid.");
            emit persistenceError(storageError_);
            return false;
        }
    }
    for (const QVariant &entry : loadedHistory) {
        if (!validPersistedItem(entry.toMap())) {
            storageLoadFailed_ = true;
            storageError_ = QStringLiteral("Item riwayat Media Share lokal tidak valid.");
            emit persistenceError(storageError_);
            return false;
        }
    }
    if (!loadedCurrent.isEmpty()) {
        loadedCurrent.insert("status", QStringLiteral("queued"));
        loadedQueue.prepend(loadedCurrent);
        if (loadedQueue.size() > kMaximumQueueSize + 1) {
            storageLoadFailed_ = true;
            storageError_ = QStringLiteral("Antrean pemulihan Media Share melebihi batas.");
            emit persistenceError(storageError_);
            return false;
        }
    }
    queue_ = loadedQueue;
    history_ = loadedHistory;
    current_.clear();
    playbackStatus_ = QStringLiteral("idle");
    return true;
}

bool MediaShareEngine::save()
{
    if (storageLoadFailed_) {
        return false;
    }
    if (filePath_.isEmpty()) {
        storageError_ = QStringLiteral("Lokasi penyimpanan Media Share tidak dikonfigurasi.");
        emit persistenceError(storageError_);
        return false;
    }
    if (!QDir().mkpath(QFileInfo(filePath_).absolutePath())) {
        storageError_ = QStringLiteral("Tidak dapat membuat direktori data Media Share.");
        emit persistenceError(storageError_);
        return false;
    }
    QSaveFile file(filePath_);
    if (!file.open(QIODevice::WriteOnly)) {
        storageError_ = QStringLiteral("Tidak dapat membuka penyimpanan Media Share lokal.");
        emit persistenceError(storageError_);
        return false;
    }
    const QVariantMap root = {
        {"version", 1},
        {"queue", queue_},
        {"current", current_},
        {"history", history_}
    };
    const QByteArray data = QJsonDocument::fromVariant(root).toJson(QJsonDocument::Compact);
    if (data.size() > kMaximumStoreBytes ||
        file.write(data) != data.size() || !file.commit()) {
        storageError_ = QStringLiteral("Gagal menyimpan data Media Share secara atomik.");
        emit persistenceError(storageError_);
        return false;
    }
    storageError_.clear();
    return true;
}

bool MediaShareEngine::publishMutation()
{
    if (!save()) {
        return false;
    }
    emit stateChanged();
    return true;
}

void MediaShareEngine::finishCurrent(const QString &status)
{
    if (current_.isEmpty()) {
        return;
    }
    current_.insert("status", status);
    history_.prepend(current_);
    if (history_.size() > kMaximumHistorySize) {
        history_.removeLast();
    }
    current_.clear();
}

} // namespace jule::games
