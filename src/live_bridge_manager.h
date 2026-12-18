#pragma once

#include <QObject>
#include <QProcess>
#include <QString>
#include <QTimer>

namespace jule {

class LiveBridgeManager final : public QObject
{
    Q_OBJECT

public:
    explicit LiveBridgeManager(QObject *parent = nullptr);
    LiveBridgeManager(
        QString nodeExecutable,
        QString sidecarScript,
        QObject *parent = nullptr);
    ~LiveBridgeManager() override;

    bool start(const QString &platform, const QString &target);
    void stop();
    bool isRunning() const;
    QString platform() const;
    QString status() const;
    QString lastError() const;

signals:
    void eventReceived(const QString &type, const QVariantMap &payload);
    void errorOccurred(const QString &platform, const QString &message);

private slots:
    void handleProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);

private:
    bool launchProcess();
    void processOutput();
    void scheduleRestart();

    QProcess *process_ = nullptr;
    QTimer restartTimer_;
    QByteArray outputBuffer_;
    QString nodeExecutable_;
    QString sidecarScript_;
    QString platform_;
    QString target_;
    QString status_ = "idle";
    QString lastError_;
    bool stopRequested_ = false;
    int restartAttempt_ = 0;
};

} // namespace jule
