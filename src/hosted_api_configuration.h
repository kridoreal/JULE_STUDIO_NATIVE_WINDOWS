#pragma once

#include <QProcessEnvironment>
#include <QString>
#include <QUrl>

namespace jule {

class HostedApiConfiguration final
{
public:
    enum class State
    {
        NotConfigured,
        Ready,
        Invalid
    };

    static HostedApiConfiguration fromEnvironment(
        const QProcessEnvironment &environment);
    static HostedApiConfiguration fromApplicationEnvironment(
        const QProcessEnvironment &environment);

    State state() const;
    QString message() const;
    QUrl projectUrl() const;
    QString publishableKey() const;

private:
    HostedApiConfiguration(
        State state,
        QString message,
        QUrl projectUrl = {},
        QString publishableKey = {});

    State state_;
    QString message_;
    QUrl projectUrl_;
    QString publishableKey_;
};

} // namespace jule
