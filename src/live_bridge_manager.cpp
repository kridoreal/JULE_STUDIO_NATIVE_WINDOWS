#include "live_bridge_manager.h"

#include <QCoreApplication>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>

namespace jule {

LiveBridgeManager::LiveBridgeManager(QObject *parent)
    : QObject(parent)
{
}

LiveBridgeManager::~LiveBridgeManager()
{
    stop();
}

bool LiveBridgeManager::start(const QString &platform, const QString &target)
{
    if (platform != "tiktok" && platform != "youtube") {
        emit errorOccurred(platform, "Platform live tidak didukung.");
        return false;
    }
    const QString cleanTarget = target.trimmed();
    if (cleanTarget.isEmpty()) {
        emit errorOccurred(platform, "Target live wajib diisi.");
        return false;
    }
    stop();

    process_ = new QProcess(this);
    connect(process_, &QProcess::readyReadStandardOutput, this,
            &LiveBridgeManager::processOutput);
    connect(process_, &QProcess::readyReadStandardError, this,
            [this] {
        const QString error =
            QString::fromUtf8(process_->readAllStandardError()).trimmed();
        if (!error.isEmpty()) {
            emit errorOccurred(QString(), error);
        }
    });
    connect(process_, &QProcess::errorOccurred, this,
            [this](QProcess::ProcessError) {
        emit errorOccurred(QString(), "Live bridge Node.js tidak dapat dijalankan.");
    });
    const QString script = QDir(QCoreApplication::applicationDirPath())
        .filePath("live-sidecar/live_bridge.js");
    process_->start("node", {script});
    if (!process_->waitForStarted(5000)) {
        emit errorOccurred(platform, "Node.js tidak tersedia atau live bridge gagal dimulai.");
        stop();
        return false;
    }
    QJsonObject command{
        {"type", platform == "tiktok" ? "start-tiktok" : "start-youtube"},
        {platform == "tiktok" ? "username" : "live", cleanTarget}
    };
    process_->write(QJsonDocument(command).toJson(QJsonDocument::Compact) + "\n");
    return true;
}

void LiveBridgeManager::stop()
{
    if (process_) {
        if (process_->state() != QProcess::NotRunning) {
            process_->write(QJsonDocument(QJsonObject{{"type", "stop"}}).toJson(
                                QJsonDocument::Compact) + "\n");
            process_->waitForBytesWritten(1000);
            process_->waitForFinished(1000);
            if (process_->state() != QProcess::NotRunning) {
                process_->kill();
                process_->waitForFinished(1000);
            }
        }
        process_->deleteLater();
        process_ = nullptr;
    }
    outputBuffer_.clear();
}

bool LiveBridgeManager::isRunning() const
{
    return process_ && process_->state() != QProcess::NotRunning;
}

void LiveBridgeManager::processOutput()
{
    if (!process_) return;
    outputBuffer_.append(process_->readAllStandardOutput());
    while (true) {
        const int newline = outputBuffer_.indexOf('\n');
        if (newline < 0) break;
        const QByteArray line = outputBuffer_.left(newline).trimmed();
        outputBuffer_.remove(0, newline + 1);
        if (line.isEmpty()) continue;
        const QJsonDocument document =
            QJsonDocument::fromJson(line);
        if (!document.isObject()) continue;
        const QJsonObject message = document.object();
        const QString type = message.value("type").toString();
        const QVariantMap payload =
            message.value("payload").toObject().toVariantMap();
        emit eventReceived(type, payload);
        if (type == "live-error") {
            emit errorOccurred(
                payload.value("platform").toString(),
                payload.value("message").toString());
        }
    }
}

} // namespace jule
