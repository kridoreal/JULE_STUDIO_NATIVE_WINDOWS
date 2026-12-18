#include "diagnostic_log.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QTextStream>
#include <QtGlobal>

#include <cstdlib>
#include <exception>
#include <stdexcept>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace jule {
namespace {

constexpr qint64 kMaximumLogBytes = 1024 * 1024;
constexpr int kRetentionDays = 14;

QMutex logMutex;
QString logPath;

QString severityName(QtMsgType type)
{
    switch (type) {
    case QtWarningMsg: return QStringLiteral("warning");
    case QtCriticalMsg: return QStringLiteral("critical");
    case QtFatalMsg: return QStringLiteral("fatal");
    case QtDebugMsg:
    case QtInfoMsg:
        return {};
    }
    return {};
}

void appendEvent(const QString &event)
{
    QMutexLocker lock(&logMutex);
    if (logPath.isEmpty()) return;

    QFile current(logPath);
    if (current.exists() && current.size() >= kMaximumLogBytes) {
        const QString previousPath = logPath + ".1";
        QFile::remove(previousPath);
        if (!current.rename(previousPath)) return;
    }

    QFile file(logPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        return;
    }
    QTextStream stream(&file);
    stream << QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)
           << " " << event << " version=" << QCoreApplication::applicationVersion()
           << '\n';
}

void handleQtMessage(
    QtMsgType type,
    const QMessageLogContext &,
    const QString &)
{
    const QString severity = severityName(type);
    if (!severity.isEmpty()) {
        appendEvent(QStringLiteral("qt_") + severity);
    }
    if (type == QtFatalMsg) {
        std::abort();
    }
}

void removeExpiredLog(const QString &path)
{
    const QFileInfo info(path);
    if (info.exists() &&
        info.lastModified().secsTo(QDateTime::currentDateTime()) >
            kRetentionDays * 24 * 60 * 60) {
        QFile::remove(path);
    }
}

#ifdef Q_OS_WIN
LONG WINAPI recordUnhandledException(EXCEPTION_POINTERS *exceptionInfo)
{
    const DWORD code = exceptionInfo && exceptionInfo->ExceptionRecord
        ? exceptionInfo->ExceptionRecord->ExceptionCode
        : 0;
    appendEvent(
        QStringLiteral("seh_unhandled_exception code=0x%1")
            .arg(code, 8, 16, QLatin1Char('0')));
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif

} // namespace

void DiagnosticLog::initialize(const QString &appDataDirectory)
{
    const QString directoryPath = QDir(appDataDirectory).filePath("diagnostics");
    if (!QDir().mkpath(directoryPath)) {
        throw std::runtime_error("Could not create the diagnostics directory.");
    }

    {
        QMutexLocker lock(&logMutex);
        logPath = QDir(directoryPath).filePath("diagnostics.log");
    }

    removeExpiredLog(logPath);
    removeExpiredLog(logPath + ".1");

    qInstallMessageHandler(handleQtMessage);
    std::set_terminate([] {
        appendEvent(QStringLiteral("std_terminate"));
        std::abort();
    });
#ifdef Q_OS_WIN
    SetUnhandledExceptionFilter(recordUnhandledException);
#endif
}

void DiagnosticLog::recordStartupFailure()
{
    appendEvent(QStringLiteral("startup_failure"));
}

} // namespace jule
