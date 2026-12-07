#include "BackendExtraction.h"
#include "Logging.h"
#include "UpdateInstall.h"
#include "UpdatePackage.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <limits>
#include <linux/fs.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace {
enum class StartupCheck { Passed, Failed, CacheUnavailable };

constexpr auto CacheDiagnostic = "The cache for extracting the bundled paraelio-backend is unavailable or out of space.";

int fail(const QString &message, int code = 1)
{
    Logging::write(Logging::Level::Warning, Logging::Component::Updater, message);
    return code;
}

bool relaunch(const QString &root, const QStringList &arguments, const QString &failure)
{
    if (QProcess::startDetached(root + "/bin/paraelio", arguments))
        return true;
    recordLaunchFailure(failure);
    Logging::write(Logging::Level::Warning, Logging::Component::Updater,
                   QStringLiteral("the operation finished, but Paraelio Music could not be relaunched; "
                                  "open it manually from the application menu (%1)").arg(failure));
    return false;
}

struct ProbeResult
{
    QString output;
    bool cacheUnavailable = false;
};

ProbeResult probe(const QString &executable, const QString &argument, const QString &workspace,
                  bool bundledBackend = false)
{
    QTemporaryDir data(workspace + "/probe-XXXXXX");
    if (!data.isValid())
        return {};
    auto environment = QProcessEnvironment::systemEnvironment();
    if (bundledBackend && !setBackendExtractionEnvironment(environment))
        return {{}, true};
    for (const auto *name : {"XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_RUNTIME_DIR"})
        environment.insert(QLatin1String(name), data.path());
    environment.insert("QT_QPA_PLATFORM", "offscreen");
    environment.insert("QT_QUICK_BACKEND", "software");

    QProcess process;
    process.setProcessEnvironment(environment);
    process.start(executable, {argument});
    if (!process.waitForFinished(20000)) {
        process.kill();
        process.waitForFinished(3000);
        Logging::write(Logging::Level::Warning, Logging::Component::Updater,
                       QStringLiteral("startup probe timed out: %1 %2").arg(executable, argument));
        return {};
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        const auto diagnostic = process.readAllStandardError();
        Logging::write(Logging::Level::Warning, Logging::Component::Updater,
                       QStringLiteral("startup probe failed: %1 %2 (exit %3)")
                           .arg(executable, argument).arg(process.exitCode()));
        Logging::writeProcessOutput(Logging::Component::Updater, diagnostic, Logging::Level::Warning);
        return {{}, bundledBackend && backendExtractionFailed(diagnostic)};
    }
    return {QString::fromUtf8(process.readAllStandardOutput()).trimmed()};
}

StartupCheck checkStartup(const QString &root, const QString &version, const QString &workspace)
{
    QFile file(root + "/build-info.json");
    if (!file.open(QIODevice::ReadOnly) || file.size() > 4096)
        return StartupCheck::Failed;
    const auto metadata = QJsonDocument::fromJson(file.readAll()).object();
    const auto backendVersion = metadata.value("muse_backend").toObject().value("version").toString();
    if (metadata.value("paraelio").toObject().value("version").toString() != version
        || backendVersion.isEmpty()
        || probe(root + "/bin/paraelio", "--update-probe", workspace).output != "Paraelio " + version)
        return StartupCheck::Failed;

    const auto backend = probe(root + "/bin/paraelio-runtime/muse-backend", "--version", workspace, true);
    if (backend.cacheUnavailable)
        return StartupCheck::CacheUnavailable;
    return backend.output == "muse-backend, version " + backendVersion
        ? StartupCheck::Passed : StartupCheck::Failed;
}

int reportStartupCheck(StartupCheck check)
{
    if (check == StartupCheck::CacheUnavailable)
        return fail(CacheDiagnostic, BackendExtractionError);
    return check == StartupCheck::Passed ? 0 : fail("The new release failed its startup check.");
}

bool exchange(const QString &first, const QString &second)
{
    const auto a = QFile::encodeName(first);
    const auto b = QFile::encodeName(second);
    return syscall(SYS_renameat2, AT_FDCWD, a.constData(), AT_FDCWD, b.constData(), RENAME_EXCHANGE) == 0;
}

bool bundleIsRunning(const QString &root)
{
    const auto paraelio = QFileInfo(root + "/bin/paraelio").canonicalFilePath();
    const auto backend = QFileInfo(root + "/bin/paraelio-runtime/muse-backend").canonicalFilePath();
    if (paraelio.isEmpty() || backend.isEmpty())
        return true;
    const QDir proc("/proc");
    for (const auto &entry : proc.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool numeric = false;
        const auto pid = entry.fileName().toInt(&numeric);
        if (!numeric || pid == getpid() || entry.ownerId() != getuid())
            continue;
        const auto executable = QFileInfo(entry.filePath() + "/exe").symLinkTarget();
        if (executable == paraelio || executable == backend)
            return true;
    }
    return false;
}

bool validWorkspace(const QString &path, const QString &root)
{
    const QFileInfo workspace(QDir::cleanPath(path));
    const auto canonicalRoot = QFileInfo(root).canonicalFilePath();
    if (canonicalRoot.isEmpty() || !workspace.isDir() || workspace.isSymLink()
        || workspace.ownerId() != getuid()
        || !workspace.fileName().startsWith(".paraelio-update-")
        || (workspace.permissions() & (QFileDevice::ReadGroup | QFileDevice::WriteGroup
             | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::WriteOther
             | QFileDevice::ExeOther)))
        return false;
    const auto canonicalParent = QFileInfo(canonicalRoot).absolutePath();
    return workspace.canonicalFilePath() == canonicalParent + "/" + workspace.fileName();
}

bool waitForExit(qint64 parent)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 20000) {
        if (kill(static_cast<pid_t>(parent), 0) == -1 && errno == ESRCH)
            return true;
        QThread::msleep(100);
    }
    return false;
}

bool validRequester(qint64 parent, const QString &root)
{
    const auto expected = QFileInfo(root + "/bin/paraelio").canonicalFilePath();
    const QFileInfo process(QStringLiteral("/proc/%1").arg(parent));
    if (expected.isEmpty() || parent < 2 || !process.isDir() || process.ownerId() != getuid())
        return false;
    if (QFileInfo(process.filePath() + "/exe").symLinkTarget() == expected)
        return true;
    QFile commandLine(process.filePath() + "/cmdline");
    if (!commandLine.open(QIODevice::ReadOnly) || commandLine.size() > 65536)
        return false;
    for (const auto &argument : commandLine.readAll().split('\0')) {
        if (!argument.isEmpty()
            && QFileInfo(QFile::decodeName(argument)).canonicalFilePath() == expected)
            return true;
    }
    return false;
}

QString uninstallDiagnosticPath()
{
    const auto state = qEnvironmentVariable("XDG_STATE_HOME");
    const auto home = QDir::isAbsolutePath(state) ? state : QDir::homePath() + "/.local/state";
    return QDir(home).absoluteFilePath("paraelio/uninstall-error.log");
}

void recordUninstallFailure(const QString &message)
{
    Logging::write(Logging::Level::Warning, Logging::Component::Updater,
                   QStringLiteral("uninstall failure: %1").arg(message));
    const QFileInfo diagnostic(uninstallDiagnosticPath());
    if (!QDir().mkpath(diagnostic.absolutePath()))
        return;
    QFile file(diagnostic.filePath());
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        QTextStream(&file) << message << '\n';
}

int uninstall(pid_t parent)
{
    const auto root = updateInstallationRoot();
    if (!isManagedInstallation(root))
        return fail("This installation cannot be uninstalled.");
    const auto installer = root + "/install.sh";
    if (!QFileInfo(installer).isExecutable())
        return fail("The uninstaller is not available.");
    if (!validRequester(parent, root))
        return fail("The requesting application could not be verified.");

    // Serialize with update transactions without taking the runtime lock that
    // the installer acquires after this process has exited.
    QLockFile transaction(root + ".update");
    if (!transaction.tryLock())
        return fail("Another installation transaction is running.");
    if (!waitForExit(parent))
        return fail("Paraelio Music did not stop in time.");
    if (!isManagedInstallation(root))
        return fail("The installation changed while uninstalling.");

    QProcess process;
    process.setProgram(installer);
    process.setArguments({"--uninstall"});
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.start();
    if (!process.waitForStarted(10000))
        return fail("The uninstaller could not be started.");
    if (!process.waitForFinished(60000)) {
        process.kill();
        process.waitForFinished(3000);
        return fail("The uninstaller did not finish in time.");
    }
    const auto output = QString::fromUtf8(process.readAll()).trimmed();
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        if (!output.isEmpty())
            QTextStream(stderr) << output << '\n';
        const auto message = QStringLiteral("The installation was not removed.");
        recordUninstallFailure(output.isEmpty() ? message : message + "\n" + output);
        if (isManagedInstallation(root))
            relaunch(root, {"--uninstall-result", "failed"}, QStringLiteral("uninstall-failure-restart"));
        return fail(message);
    }
    if (!output.isEmpty())
        QTextStream(stdout) << output << '\n';
    return 0;
}

int commit(const QString &workspace, const QString &version, bool restart, const QStringList &arguments)
{
    const auto root = updateInstallationRoot();
    const auto stage = workspace + "/bundle";
    const QFileInfo stageInfo(stage);
    const auto canonicalWorkspace = QFileInfo(workspace).canonicalFilePath();
    const bool validStage = stageInfo.isDir() && !stageInfo.isSymLink()
        && !canonicalWorkspace.isEmpty()
        && stageInfo.canonicalFilePath() == canonicalWorkspace + "/bundle";
    QLockFile transaction(root + ".update");
    if (!transaction.tryLock()) {
        QDir(workspace).removeRecursively();
        return fail("Another installation transaction is running.");
    }
    const int runtimeLock = lockUpdateInstallation(true);
    if (runtimeLock == -1 || bundleIsRunning(root)) {
        if (runtimeLock != -1)
            close(runtimeLock);
        QDir(workspace).removeRecursively();
        if (restart)
            relaunch(root, arguments + QStringList{"--update-result", "failed"},
                     QStringLiteral("update-failure-restart"));
        return fail("Close all Paraelio Music windows before updating.");
    }

    QString outcome = "failed";
    bool preserveBackup = false;
    bool cacheUnavailable = false;
    const auto active = probe(root + "/bin/paraelio", "--version", workspace).output;
    if (isManagedInstallation(root) && validStage && active.startsWith("Paraelio ")
        && isNewerUpdateVersion(version, active.mid(active.indexOf(u' ') + 1))
        && exchange(stage, root)) {
        const auto check = checkStartup(root, version, workspace);
        cacheUnavailable = check == StartupCheck::CacheUnavailable;
        if (check == StartupCheck::Passed) {
            outcome = "success";
        } else if (exchange(stage, root)) {
            outcome = cacheUnavailable ? "rollback-cache" : "rollback";
        } else {
            preserveBackup = true;
        }
    }
    close(runtimeLock);

    if (restart)
        relaunch(root, arguments + QStringList{"--update-result", outcome},
                 outcome == "success" ? QStringLiteral("update-success-restart")
                                      : QStringLiteral("update-failure-restart"));
    if (!preserveBackup)
        QDir(workspace).removeRecursively();
    if (preserveBackup)
        return fail("The previous bundle remains in " + stage
                    + (cacheUnavailable ? QStringLiteral("\n") + CacheDiagnostic : QString()));
    if (cacheUnavailable)
        return fail(CacheDiagnostic, BackendExtractionError);
    if (outcome != "success")
        return fail("The installation was not updated.");
    return 0;
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    Logging::initialize();
    Logging::installQtMessageHandler();
    const auto loggingShutdown = qScopeGuard([] { Logging::shutdown(); });
    const auto args = app.arguments();
    if (args.size() < 2)
        return fail("Invalid update arguments.");
    const auto command = args.at(1);
    Logging::write(Logging::Level::Info, Logging::Component::Updater,
                   QStringLiteral("update helper started: %1").arg(command));
    const auto root = updateInstallationRoot();
    if (command == "uninstall") {
        bool validParent = false;
        const auto parent = args.size() == 3 ? args.at(2).toLongLong(&validParent) : 0;
        if (!validParent || parent < 2 || parent > std::numeric_limits<pid_t>::max())
            return fail("Invalid uninstall arguments.");
        return uninstall(static_cast<pid_t>(parent));
    }
    if (args.size() < 4)
        return fail("Invalid update arguments.");
    const auto version = args.at(3);
    if (!isStableUpdateVersion(version) || !isManagedInstallation(root))
        return fail("This installation cannot be updated.");
    if (command == "migrate" && args.size() == 4) {
        QTemporaryDir workspace(QFileInfo(root).absolutePath() + "/.paraelio-update-XXXXXX");
        if (!workspace.isValid())
            return fail("Cannot create the installation staging directory.");
        const auto error = stageDesktopBundle(args.at(2), workspace.filePath("bundle"), version);
        if (!error.isEmpty())
            return fail(error);
        const int check = reportStartupCheck(checkStartup(workspace.filePath("bundle"), version, workspace.path()));
        if (check != 0)
            return check;
        workspace.setAutoRemove(false);
        return commit(workspace.path(), version, false, {});
    }

    const auto workspace = args.at(2);
    if (!validWorkspace(workspace, root))
        return fail("Invalid update staging directory.");
    if (command == "prepare" && args.size() == 4) {
        const auto error = prepareUpdatePackage(workspace + "/download.tar.gz", workspace + "/download.sha256",
                                                version, workspace + "/bundle");
        if (!error.isEmpty())
            return fail(error);
        return reportStartupCheck(checkStartup(workspace + "/bundle", version, workspace));
    }
    if (command == "commit" && args.size() >= 5) {
        bool validParent = false;
        const auto parent = args.at(4).toInt(&validParent);
        if (!validParent || parent < 2 || !waitForExit(parent)) {
            QDir(workspace).removeRecursively();
            return fail("Paraelio Music did not stop in time.");
        }
        return commit(workspace, version, true, args.mid(5));
    }
    return fail("Invalid update arguments.");
}
