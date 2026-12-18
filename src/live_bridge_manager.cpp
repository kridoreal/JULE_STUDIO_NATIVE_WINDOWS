#include "live_bridge_manager.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcessEnvironment>
#include <utility>

namespace jule {
namespace {

constexpr int kMaximumRestartAttempts = 5;
constexpr int kRestartBaseDelayMs = 1000;
constexpr int kRestartMaximumDelayMs = 30000;

QString defaultNodeExecutable()
{
    const QString bundledNode = QDir(QCoreApplication::applicationDirPath())
        .filePath("node.exe");
    return QFileInfo(bundledNode).isFile()
        ? bundledNode
        : QStringLiteral("node");
}

int restartDelayMs(int attempt)
{
    const int exponent = qMin(attempt - 1, 5);
    return qMin(kRestartMaximumDelayMs, kRestartBaseDelayMs * (1 << exponent));
}

} // namespace

LiveBridgeManager::LiveBridgeManager(QObject *parent)
    : LiveBridgeManager(defaultNodeExecutable(), {}, parent)
{
}

LiveBridgeManager::LiveBridgeManager(
    QString nodeExecutable,
    QString sidecarScript,
    QObject *parent)
    : QObject(parent),
      nodeExecutable_(std::move(nodeExecutable)),
      sidecarScript_(std::move(sidecarScript))
{
    restartTimer_.setSingleShot(true);
    connect(&restartTimer_, &QTimer::timeout, this, [this] {
        if (stopRequested_ || platform_.isEmpty() || target_.isEmpty()) {
            return;
        }
        if (!launchProcess()) {
            scheduleRestart();
        }
    });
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
    platform_ = platform;
    target_ = cleanTarget;
    stopRequested_ = false;
    restartAttempt_ = 0;
    return launchProcess();
}

bool LiveBridgeManager::launchProcess()
{
    if (process_) {
        process_->deleteLater();
        process_ = nullptr;
    }
    status_ = "starting";
    lastError_.clear();
    process_ = new QProcess(this);
    const QPointer<QProcess> guardedProcess(process_);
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
            [this, guardedProcess](QProcess::ProcessError error) {
        if (!guardedProcess || process_ != guardedProcess ||
            error == QProcess::Crashed ||
            error == QProcess::FailedToStart) {
            return;
        }
        status_ = "error";
        lastError_ = "Live bridge Node.js tidak dapat dijalankan.";
        emit errorOccurred(platform_, lastError_);
    });
    connect(process_, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
            this, [this, guardedProcess](int exitCode,
                                         QProcess::ExitStatus exitStatus) {
        if (!guardedProcess || process_ != guardedProcess) {
            return;
        }
        handleProcessFinished(exitCode, exitStatus);
        process_ = nullptr;
        guardedProcess->deleteLater();
    });
    const QString script = sidecarScript_.isEmpty()
        ? QDir(QCoreApplication::applicationDirPath())
              .filePath("live-sidecar/live_bridge.js")
        : sidecarScript_;
    process_->start(nodeExecutable_, {script});
    if (!process_->waitForStarted(5000)) {
        status_ = "error";
        lastError_ = "Node.js tidak tersedia atau live bridge gagal dimulai.";
        emit errorOccurred(platform_, lastError_);
        QProcess *failedProcess = process_;
        process_ = nullptr;
        failedProcess->deleteLater();
        return false;
    }
    QJsonObject command{
        {"type", platform_ == "tiktok" ? "start-tiktok" : "start-youtube"},
        {platform_ == "tiktok" ? "username" : "live", target_}
    };
    process_->write(QJsonDocument(command).toJson(QJsonDocument::Compact) + "\n");
    return true;
}

void LiveBridgeManager::stop()
{
    stopRequested_ = true;
    restartTimer_.stop();
    QProcess *process = process_;
    process_ = nullptr;
    if (process) {
        if (process->state() != QProcess::NotRunning) {
            process->write(QJsonDocument(QJsonObject{{"type", "stop"}}).toJson(
                               QJsonDocument::Compact) + "\n");
            process->waitForBytesWritten(1000);
            process->waitForFinished(1000);
            if (process->state() != QProcess::NotRunning) {
                process->kill();
                process->waitForFinished(1000);
            }
        }
        process->deleteLater();
    }
    status_ = "idle";
    lastError_.clear();
    outputBuffer_.clear();
    target_.clear();
}

bool LiveBridgeManager::isRunning() const
{
    return process_ && process_->state() != QProcess::NotRunning;
}

QString LiveBridgeManager::platform() const
{
    return platform_;
}

QString LiveBridgeManager::status() const
{
    return status_;
}

QString LiveBridgeManager::lastError() const
{
    return lastError_;
}

void LiveBridgeManager::handleProcessFinished(
    int exitCode,
    QProcess::ExitStatus exitStatus)
{
    if (stopRequested_) {
        return;
    }
    lastError_ = exitStatus == QProcess::CrashExit
        ? QStringLiteral("Live bridge berhenti tidak terduga (crash, exit code %1).")
              .arg(exitCode)
        : QStringLiteral("Live bridge berhenti tidak terduga (exit code %1).")
              .arg(exitCode);
    emit errorOccurred(platform_, lastError_);
    scheduleRestart();
}

void LiveBridgeManager::scheduleRestart()
{
    if (restartAttempt_ >= kMaximumRestartAttempts) {
        status_ = "error";
        return;
    }
    ++restartAttempt_;
    status_ = "restarting";
    restartTimer_.start(restartDelayMs(restartAttempt_));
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
        if (type == "live-status") {
            if (payload.value("connected").toBool()) {
                status_ = "connected";
                lastError_.clear();
                restartAttempt_ = 0;
                restartTimer_.stop();
            } else {
                status_ = payload.value("reconnecting").toBool()
                    ? "reconnecting"
                    : "disconnected";
            }
        }
        if (type == "live-retry") {
            status_ = "reconnecting";
            lastError_ = payload.value("message").toString();
        }
        if (type == "live-warning") {
            lastError_ = payload.value("message").toString();
        }
        if (type == "live-error") {
            status_ = "error";
            lastError_ = payload.value("message").toString();
            emit errorOccurred(
                payload.value("platform").toString(),
                lastError_);
        }
    }
}

} // namespace jule
