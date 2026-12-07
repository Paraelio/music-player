#pragma once

#include <QByteArray>
#include <QString>
#include <QtLogging>
#include <memory>

namespace Logging {

enum class Level { Debug = 0, Info, Warning, Critical };

enum class Component { Application, Backend, Updater, Network };

struct Options {
    // Empty selects the XDG state directory used by the application.
    QString directory;
    QString fileName = QStringLiteral("paraelio.log");
    qint64 maxBytes = 1024 * 1024;
    // Number of rotated files kept besides the active one.
    int maxFiles = 3;
    int retentionDays = 14;
    Level minimum = Level::Info;
    bool terminal = true;
};

// Thread-safe, dependency-free logger with size-based rotation.
class Logger final
{
public:
    explicit Logger(Options options = {});
    ~Logger();
    Logger(const Logger &) = delete;
    Logger &operator=(const Logger &) = delete;

    void write(Level level, Component component, const QString &message);
    void writeProcessOutput(Component component, const QByteArray &output,
                            Level level = Level::Info);

    void setMinimumLevel(Level level);
    Level minimumLevel() const;
    QString directory() const;
    QString filePath() const;
    bool fileAvailable() const;
    void flush();

private:
    class Private;
    std::unique_ptr<Private> d;
};

QString defaultDirectory();
// Removes credentials, cookies, tokens, authorization headers and the
// sensitive parts of URLs before a message is written or forwarded.
QString sanitize(const QString &message);
QString levelName(Level level);
QString componentName(Component component);
bool parseLevel(const QString &name, Level *level);

// Process-wide instance used by the application, backend integration and
// updater. initialize() replaces it and is expected to run before threads.
Logger &logger();
void initialize(const Options &options = {});
void write(Level level, Component component, const QString &message);
void writeProcessOutput(Component component, const QByteArray &output,
                        Level level = Level::Info);
// Forwards Qt messages to the same destination. Call after initialize().
void installQtMessageHandler();
// Restores the previous Qt message handler and stops forwarding messages.
// Call before the process exits: Qt keeps the handler installed while static
// objects are destroyed, which is after the logger's own static lifetime.
void shutdown();

}
