#pragma once

#include <QObject>
#include <QProcess>
#include <QString>

namespace jule {

class LiveBridgeManager final : public QObject
{
    Q_OBJECT

public:
    explicit LiveBridgeManager(QObject *parent = nullptr);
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

private:
    void processOutput();

    QProcess *process_ = nullptr;
    QByteArray outputBuffer_;
    QString platform_;
    QString status_ = "idle";
    QString lastError_;
};

} // namespace jule
