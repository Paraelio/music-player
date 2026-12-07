#include "Logging.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>

#include <memory>
#include <thread>
#include <vector>

class LoggingTest : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void sanitizesSensitiveData();
    void filtersBelowMinimum();
    void rotatesBoundedFiles();
    void prunesExpiredRotatedFiles();
    void survivesUnwritableDirectory();
    void handlesConcurrentWrites();
    void splitsProcessOutput();
    void capturesSubprocessOutput();
    void defaultDirectoryHonorsXdgStateHome();
    void stopsForwardingAfterShutdown();

private:
    QString contents(const QString &path) const;
    Logging::Options options() const;

    std::unique_ptr<QTemporaryDir> m_dir;
};

void LoggingTest::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
}

void LoggingTest::cleanup()
{
    m_dir.reset();
}

Logging::Options LoggingTest::options() const
{
    Logging::Options value;
    value.directory = m_dir->path();
    value.terminal = false;
    return value;
}

QString LoggingTest::contents(const QString &path) const
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(file.readAll());
}

void LoggingTest::sanitizesSensitiveData()
{
    const auto input = QStringLiteral(
        "Cookie: session=abc123\n"
        "Authorization: Bearer xyz789\n"
        "request https://user:pass@example.com/path?access_token=secret&q=1\n"
        "password=hunter2 cookie=other");
    const auto result = Logging::sanitize(input);
    for (const auto &secret : {"abc123", "xyz789", "secret", "hunter2", "other", "user:pass"})
        QVERIFY2(!result.contains(QLatin1String(secret)), secret);
    QVERIFY(result.contains(QStringLiteral("[redacted]")));
    QVERIFY(result.contains(QStringLiteral("q=1")));
}

void LoggingTest::filtersBelowMinimum()
{
    auto value = options();
    value.minimum = Logging::Level::Warning;
    Logging::Logger logger(value);
    logger.write(Logging::Level::Info, Logging::Component::Application, QStringLiteral("hidden"));
    logger.write(Logging::Level::Warning, Logging::Component::Application, QStringLiteral("visible"));
    const auto text = contents(logger.filePath());
    QVERIFY(!text.contains(QStringLiteral("hidden")));
    QVERIFY(text.contains(QStringLiteral("visible")));
}

void LoggingTest::rotatesBoundedFiles()
{
    auto value = options();
    value.maxBytes = 320;
    value.maxFiles = 2;
    Logging::Logger logger(value);
    for (int index = 0; index < 25; ++index) {
        logger.write(Logging::Level::Info, Logging::Component::Application,
                     QStringLiteral("message %1 with enough content to rotate the file").arg(index));
    }
    logger.flush();
    QVERIFY(QFileInfo::exists(logger.filePath()));
    QVERIFY(QFileInfo::exists(logger.filePath() + ".1"));
    QVERIFY(QFileInfo::exists(logger.filePath() + ".2"));
    QVERIFY(!QFileInfo::exists(logger.filePath() + ".3"));
    qint64 total = 0;
    for (int index = 0; index <= 2; ++index) {
        const auto path = index == 0 ? logger.filePath() : logger.filePath() + '.' + QString::number(index);
        total += QFileInfo(path).size();
    }
    QVERIFY(total <= value.maxBytes * 3);
}

void LoggingTest::prunesExpiredRotatedFiles()
{
    auto value = options();
    value.retentionDays = 1;
    const auto rotated = QDir(m_dir->path()).filePath(value.fileName + ".1");
    {
        QFile file(rotated);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("old\n");
    }
    {
        QFile file(rotated);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(file.setFileTime(QDateTime::currentDateTime().addDays(-30),
                                 QFileDevice::FileModificationTime));
    }
    QVERIFY(QFileInfo(rotated).lastModified() < QDateTime::currentDateTime().addDays(-20));

    Logging::Logger logger(value);
    logger.write(Logging::Level::Info, Logging::Component::Application, QStringLiteral("new"));
    QVERIFY(!QFileInfo::exists(rotated));
}

void LoggingTest::survivesUnwritableDirectory()
{
    const auto blocked = QDir(m_dir->path()).filePath(QStringLiteral("blocked"));
    {
        QFile file(blocked);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("not a directory");
    }
    auto value = options();
    value.directory = blocked;
    Logging::Logger logger(value);
    logger.write(Logging::Level::Warning, Logging::Component::Application, QStringLiteral("first"));
    logger.write(Logging::Level::Warning, Logging::Component::Application, QStringLiteral("second"));
    QVERIFY(!logger.fileAvailable());
    QVERIFY(!QFileInfo(blocked).isDir());
    QVERIFY(!QFileInfo(QDir(blocked).filePath(value.fileName)).exists());
}

void LoggingTest::handlesConcurrentWrites()
{
    auto value = options();
    value.maxBytes = 8 * 1024 * 1024;
    Logging::Logger logger(value);
    constexpr int Threads = 8;
    constexpr int Messages = 40;
    std::vector<std::thread> workers;
    workers.reserve(Threads);
    for (int thread = 0; thread < Threads; ++thread) {
        workers.emplace_back([&logger, thread] {
            for (int message = 0; message < Messages; ++message) {
                logger.write(Logging::Level::Info, Logging::Component::Application,
                             QStringLiteral("worker-%1-message-%2").arg(thread).arg(message));
            }
        });
    }
    for (auto &worker : workers)
        worker.join();
    logger.flush();

    const auto text = contents(logger.filePath());
    for (int thread = 0; thread < Threads; ++thread) {
        for (int message = 0; message < Messages; ++message) {
            const auto marker = QStringLiteral("worker-%1-message-%2").arg(thread).arg(message);
            QCOMPARE(text.count(marker + '\n'), 1);
        }
    }
}

void LoggingTest::splitsProcessOutput()
{
    auto value = options();
    value.minimum = Logging::Level::Debug;
    Logging::Logger logger(value);
    logger.writeProcessOutput(Logging::Component::Backend,
                              QByteArrayLiteral("first token=abc\r\n\r\nsecond\n"));
    const auto text = contents(logger.filePath());
    QVERIFY(text.contains(QStringLiteral("first")));
    QVERIFY(text.contains(QStringLiteral("second")));
    QVERIFY(!text.contains(QStringLiteral("abc")));
    QVERIFY(text.contains(QStringLiteral("token=[redacted]")));
}

void LoggingTest::capturesSubprocessOutput()
{
    auto value = options();
    value.minimum = Logging::Level::Debug;
    Logging::Logger logger(value);

    QProcess process;
    process.start(QStringLiteral("/bin/sh"),
                  {QStringLiteral("-c"), QStringLiteral("printf 'out token=abc\\n'; printf 'err\\n' >&2")});
    QVERIFY(process.waitForFinished(10000));
    QCOMPARE(process.exitStatus(), QProcess::NormalExit);
    QCOMPARE(process.exitCode(), 0);
    logger.writeProcessOutput(Logging::Component::Backend, process.readAllStandardOutput());
    logger.writeProcessOutput(Logging::Component::Backend, process.readAllStandardError(),
                              Logging::Level::Warning);

    const auto text = contents(logger.filePath());
    QVERIFY(text.contains(QStringLiteral("out")));
    QVERIFY(text.contains(QStringLiteral("err")));
    QVERIFY(!text.contains(QStringLiteral("abc")));
    QVERIFY(text.contains(QStringLiteral("token=[redacted]")));
}

void LoggingTest::defaultDirectoryHonorsXdgStateHome()
{
    const auto previous = qgetenv("XDG_STATE_HOME");
    qputenv("XDG_STATE_HOME", m_dir->path().toUtf8());
    QCOMPARE(Logging::defaultDirectory(), QDir(m_dir->path()).filePath(QStringLiteral("paraelio/logs")));
    if (previous.isEmpty())
        qunsetenv("XDG_STATE_HOME");
    else
        qputenv("XDG_STATE_HOME", previous);
}

void LoggingTest::stopsForwardingAfterShutdown()
{
    const auto previous = qgetenv("XDG_STATE_HOME");
    qputenv("XDG_STATE_HOME", m_dir->path().toUtf8());
    const auto restore = qScopeGuard([previous] {
        if (previous.isEmpty())
            qunsetenv("XDG_STATE_HOME");
        else
            qputenv("XDG_STATE_HOME", previous);
    });
    Logging::initialize();
    Logging::installQtMessageHandler();
    Logging::shutdown();
    // Qt keeps its message handler installed while static objects are
    // destroyed, after the logger itself is gone. Late messages must be
    // dropped instead of recreating or touching the logger.
    qWarning("late Qt message after logging shutdown");
    Logging::write(Logging::Level::Warning, Logging::Component::Application,
                   QStringLiteral("late write after logging shutdown"));
    const auto path = QDir(m_dir->path()).filePath(QStringLiteral("paraelio/logs/paraelio.log"));
    QVERIFY(!contents(path).contains(QStringLiteral("logging shutdown")));
}

QTEST_GUILESS_MAIN(LoggingTest)

#include "LoggingTest.moc"
