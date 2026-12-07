#include "Logging.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QtGlobal>

#include <atomic>
#include <cstdio>
#include <utility>

#ifdef Q_OS_UNIX
#include <sys/file.h>
#endif

namespace Logging {
namespace {

constexpr qint64 RetryAfterFailureMs = 60 * 1000;

QString normalizedLines(const QString &message)
{
    auto text = sanitize(message);
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(u'\r', u'\n');
    return text;
}

QByteArray formattedRecord(Level level, Component component, const QString &message)
{
    const auto timestamp = QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
    const auto lines = normalizedLines(message).split(u'\n', Qt::KeepEmptyParts);
    QByteArray record;
    record += timestamp.toUtf8();
    record += ' ';
    record += levelName(level).toUtf8();
    record += ' ';
    record += componentName(component).toUtf8();
    record += ": ";
    record += lines.value(0).toUtf8();
    record += '\n';
    for (qsizetype i = 1; i < lines.size(); ++i) {
        record += "    ";
        record += lines.at(i).toUtf8();
        record += '\n';
    }
    return record;
}

void writeTerminal(const QByteArray &record)
{
    std::fwrite(record.constData(), 1, size_t(record.size()), stderr);
    std::fflush(stderr);
}

QMutex &instanceMutex()
{
    static QMutex mutex;
    return mutex;
}

std::unique_ptr<Logger> &instance()
{
    static std::unique_ptr<Logger> logger;
    return logger;
}

thread_local bool handlingQtMessage = false;

// Guards late Qt messages: the message handler stays installed by Qt while
// static objects are destroyed, after the logger itself may be gone.
std::atomic<bool> loggingEnabled{false};
QtMessageHandler previousMessageHandler = nullptr;
bool messageHandlerInstalled = false;

} // namespace

class Logger::Private
{
public:
    explicit Private(Options value) : options(std::move(value))
    {
        if (options.maxBytes < 0)
            options.maxBytes = 0;
        if (options.maxFiles < 0)
            options.maxFiles = 0;
        if (options.retentionDays < 0)
            options.retentionDays = 0;
    }

    QString effectiveDirectory() const
    {
        return options.directory.isEmpty() ? defaultDirectory() : options.directory;
    }

    QString path() const { return QDir(effectiveDirectory()).filePath(options.fileName); }

    bool lockFile()
    {
#ifdef Q_OS_UNIX
        if (!lock.isOpen()) {
            lock.setFileName(path() + QStringLiteral(".lock"));
            if (!lock.open(QIODevice::ReadWrite))
                return false;
        }
        return ::flock(lock.handle(), LOCK_EX) == 0;
#else
        return true;
#endif
    }

    void unlockFile()
    {
#ifdef Q_OS_UNIX
        if (lock.isOpen())
            ::flock(lock.handle(), LOCK_UN);
#endif
    }

    void pruneLocked()
    {
        if (options.retentionDays <= 0)
            return;
        const auto cutoff = QDateTime::currentDateTime().addDays(-options.retentionDays);
        for (int index = 1; index <= options.maxFiles; ++index) {
            const QFileInfo rotated(path() + '.' + QString::number(index));
            if (!rotated.exists())
                continue;
            if (rotated.lastModified() < cutoff)
                QFile::remove(rotated.filePath());
        }
    }

    bool ensureDirectoryLocked()
    {
        const QDir directory(effectiveDirectory());
        if (directory.exists())
            return true;
        if (QDir().mkpath(directory.absolutePath()))
            return true;
        reportFailureLocked(QStringLiteral("cannot create the log directory"));
        return false;
    }

    bool openLocked()
    {
        if (file.isOpen())
            return true;
        if (QDateTime::currentMSecsSinceEpoch() < retryAfter)
            return false;
        if (!ensureDirectoryLocked())
            return false;
        pruneLocked();
        file.setFileName(path());
        if (!file.open(QIODevice::WriteOnly | QIODevice::Append)) {
            reportFailureLocked(QStringLiteral("cannot open the log file"));
            return false;
        }
        size = file.size();
        failureReported = false;
        retryAfter = 0;
        return true;
    }

    void reportFailureLocked(const QString &reason)
    {
        retryAfter = QDateTime::currentMSecsSinceEpoch() + RetryAfterFailureMs;
        if (failureReported)
            return;
        failureReported = true;
        if (options.terminal) {
            writeTerminal(QStringLiteral("%1 WARN app: logging to %2 is unavailable (%3); "
                                         "continuing with terminal output only.\n")
                              .arg(QDateTime::currentDateTime().toString(Qt::ISODateWithMs),
                                   path(), reason)
                              .toUtf8());
        }
    }

    void rotateLocked()
    {
        file.close();
        if (options.maxFiles == 0) {
            QFile::remove(path());
        } else {
            QFile::remove(path() + '.' + QString::number(options.maxFiles));
            for (int index = options.maxFiles - 1; index >= 1; --index)
                QFile::rename(path() + '.' + QString::number(index),
                              path() + '.' + QString::number(index + 1));
            QFile::rename(path(), path() + ".1");
        }
        size = 0;
        openLocked();
    }

    void writeLocked(Level level, Component component, const QString &message)
    {
        if (int(level) < int(options.minimum))
            return;
        const auto record = formattedRecord(level, component, message);
        if (options.terminal)
            writeTerminal(record);

        if (!ensureDirectoryLocked())
            return;
        const bool locked = lockFile();
        if (!openLocked()) {
            if (locked)
                unlockFile();
            return;
        }
        if (locked && options.maxBytes > 0 && size > 0
            && size + record.size() > options.maxBytes) {
            rotateLocked();
        }
        const auto written = file.write(record);
        const bool flushed = written == record.size() && file.flush();
        if (written > 0)
            size += written;
        if (locked)
            unlockFile();
        if (!flushed) {
            file.close();
            reportFailureLocked(QStringLiteral("cannot write the log file"));
        }
    }

    Options options;
    mutable QMutex mutex;
    QFile file;
    QFile lock;
    qint64 size = 0;
    qint64 retryAfter = 0;
    bool failureReported = false;
};

Logger::Logger(Options options) : d(std::make_unique<Private>(std::move(options))) {}

Logger::~Logger()
{
    if (d->file.isOpen())
        d->file.flush();
}

void Logger::write(Level level, Component component, const QString &message)
{
    if (message.isEmpty())
        return;
    QMutexLocker locker(&d->mutex);
    d->writeLocked(level, component, message);
}

void Logger::writeProcessOutput(Component component, const QByteArray &output, Level level)
{
    if (output.isEmpty())
        return;
    auto text = QString::fromUtf8(output);
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(u'\r', u'\n');
    for (const auto &line : text.split(u'\n')) {
        if (!line.trimmed().isEmpty())
            write(level, component, line);
    }
}

void Logger::setMinimumLevel(Level level)
{
    QMutexLocker locker(&d->mutex);
    d->options.minimum = level;
}

Level Logger::minimumLevel() const
{
    QMutexLocker locker(&d->mutex);
    return d->options.minimum;
}

QString Logger::directory() const
{
    return d->effectiveDirectory();
}

QString Logger::filePath() const
{
    return d->path();
}

bool Logger::fileAvailable() const
{
    QMutexLocker locker(&d->mutex);
    return d->file.isOpen();
}

void Logger::flush()
{
    QMutexLocker locker(&d->mutex);
    if (d->file.isOpen())
        d->file.flush();
}

QString defaultDirectory()
{
    const auto state = qEnvironmentVariable("XDG_STATE_HOME");
    const auto base = !state.isEmpty() && QDir::isAbsolutePath(state)
        ? state : QDir::homePath() + QStringLiteral("/.local/state");
    return QDir(base).filePath(QStringLiteral("paraelio/logs"));
}

QString sanitize(const QString &message)
{
    static const QRegularExpression header(
        QStringLiteral(R"((?im)\b((?:set-)?cookie|authorization|proxy-authorization|x-api-key)\s*:\s*[^\r\n]*)"));
    static const QRegularExpression bearer(
        QStringLiteral(R"((?i)\bBearer\s+[A-Za-z0-9._~+/=-]+)"));
    static const QRegularExpression userInfo(
        QStringLiteral(R"((https?://)[^/\s@]+@)"));
    static const QRegularExpression secret(
        QStringLiteral(R"((?i)\b(access[_-]?token|refresh[_-]?token|id[_-]?token|token|cookie|password|passwd|secret|api[_-]?key|session[_-]?(?:id|key)|sapisid|authorization)\b(\s*[=:]\s*)(?:"[^"]*"|'[^']*'|[^\s&,;]+))"));

    auto result = message;
    result.replace(header, QStringLiteral("\\1: [redacted]"));
    result.replace(bearer, QStringLiteral("Bearer [redacted]"));
    result.replace(userInfo, QStringLiteral("\\1[redacted]@"));
    result.replace(secret, QStringLiteral("\\1\\2[redacted]"));
    return result;
}

QString levelName(Level level)
{
    switch (level) {
    case Level::Debug:
        return QStringLiteral("DEBUG");
    case Level::Info:
        return QStringLiteral("INFO");
    case Level::Warning:
        return QStringLiteral("WARN");
    case Level::Critical:
        return QStringLiteral("CRIT");
    }
    return QStringLiteral("INFO");
}

QString componentName(Component component)
{
    switch (component) {
    case Component::Application:
        return QStringLiteral("app");
    case Component::Backend:
        return QStringLiteral("backend");
    case Component::Updater:
        return QStringLiteral("updater");
    case Component::Network:
        return QStringLiteral("network");
    }
    return QStringLiteral("app");
}

bool parseLevel(const QString &name, Level *level)
{
    const auto normalized = name.trimmed().toLower();
    if (normalized == "debug")
        *level = Level::Debug;
    else if (normalized == "info")
        *level = Level::Info;
    else if (normalized == "warning" || normalized == "warn")
        *level = Level::Warning;
    else if (normalized == "critical" || normalized == "error")
        *level = Level::Critical;
    else
        return false;
    return true;
}

Logger &logger()
{
    QMutexLocker locker(&instanceMutex());
    auto &value = instance();
    if (!value)
        value = std::make_unique<Logger>();
    return *value;
}

void initialize(const Options &options)
{
    auto effective = options;
    Level environmentLevel;
    if (parseLevel(qEnvironmentVariable("PARAELIO_LOG_LEVEL"), &environmentLevel))
        effective.minimum = environmentLevel;
    auto replacement = std::make_unique<Logger>(effective);
    {
        QMutexLocker locker(&instanceMutex());
        instance() = std::move(replacement);
    }
    loggingEnabled.store(true, std::memory_order_relaxed);
}

void write(Level level, Component component, const QString &message)
{
    if (!loggingEnabled.load(std::memory_order_relaxed))
        return;
    logger().write(level, component, message);
}

void writeProcessOutput(Component component, const QByteArray &output, Level level)
{
    if (!loggingEnabled.load(std::memory_order_relaxed))
        return;
    logger().writeProcessOutput(component, output, level);
}

void installQtMessageHandler()
{
    messageHandlerInstalled = true;
    previousMessageHandler = qInstallMessageHandler([](QtMsgType type, const QMessageLogContext &context, const QString &message) {
        if (!loggingEnabled.load(std::memory_order_relaxed) || handlingQtMessage)
            return;
        handlingQtMessage = true;
        Level level = Level::Info;
        switch (type) {
        case QtDebugMsg:
            level = Level::Debug;
            break;
        case QtInfoMsg:
            level = Level::Info;
            break;
        case QtWarningMsg:
            level = Level::Warning;
            break;
        case QtCriticalMsg:
        case QtFatalMsg:
            level = Level::Critical;
            break;
        }
        auto text = message;
        if (context.category && *context.category && qstrcmp(context.category, "default") != 0)
            text = QStringLiteral("[%1] %2").arg(QLatin1String(context.category), message);
        write(level, Component::Application, text);
        handlingQtMessage = false;
    });
}

void shutdown()
{
    loggingEnabled.store(false, std::memory_order_relaxed);
    if (std::exchange(messageHandlerInstalled, false)) {
        qInstallMessageHandler(previousMessageHandler);
        previousMessageHandler = nullptr;
    }
    // The logger instance is kept alive on purpose: Qt may still emit messages
    // while static objects are destroyed, and the handler must never reach a
    // destroyed logger. Its own static lifetime ends after those objects.
}

} // namespace Logging
