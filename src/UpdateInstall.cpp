#include "UpdateInstall.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QStringList>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

QString bundledBackendPath(const QString &binDirectory)
{
    const QDir bin(binDirectory);
    const auto backend = bin.filePath(BackendPath);
    // The v1.6.10 updater installs the archive member under its legacy name.
    const QFileInfo info(backend);
    return info.exists() || info.isSymLink() ? backend : bin.filePath(LegacyBackendPath);
}

QString updateInstallationRoot()
{
    const auto dataPath = qEnvironmentVariable("XDG_DATA_HOME");
    const auto home = QDir::isAbsolutePath(dataPath) ? dataPath : QDir::homePath() + "/.local/share";
    return QDir(home).absoluteFilePath("paraelio-installation");
}

namespace {
QString launchFailurePath()
{
    const auto state = qEnvironmentVariable("XDG_STATE_HOME");
    const auto home = QDir::isAbsolutePath(state) ? state : QDir::homePath() + "/.local/state";
    return QDir(home).absoluteFilePath("paraelio/relaunch-failure");
}
}

void recordLaunchFailure(const QString &code)
{
    const auto identifier = code.trimmed().left(64);
    if (identifier.isEmpty() || identifier.contains(u'\n'))
        return;
    const QFileInfo marker(launchFailurePath());
    if (!QDir().mkpath(marker.absolutePath()))
        return;
    QFile file(marker.filePath());
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(identifier.toUtf8() + '\n');
}

QString takeLaunchFailure()
{
    QFile file(launchFailurePath());
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const auto code = QString::fromUtf8(file.read(1024)).trimmed();
    file.close();
    QFile::remove(launchFailurePath());
    return code;
}

bool isManagedExecutable(const QString &executable, const QString &root)
{
    const auto expected = QFileInfo(root + "/bin/paraelio").canonicalFilePath();
    return !expected.isEmpty() && QFileInfo(executable).canonicalFilePath() == expected;
}

bool isManagedInstallation(const QString &root)
{
    if (getuid() == 0 || root.isEmpty() || !QDir::isAbsolutePath(root))
        return false;
    const auto cleanRoot = QDir::cleanPath(root);
    const QFileInfo rootInfo(cleanRoot);
    if (!rootInfo.isDir() || rootInfo.isSymLink() || !rootInfo.isWritable())
        return false;
    const auto canonicalRoot = rootInfo.canonicalFilePath();
    if (canonicalRoot.isEmpty())
        return false;
    const QStringList directories{"", "/bin", "/bin/paraelio-runtime"};
    const auto backend = bundledBackendPath(cleanRoot + "/bin").mid(cleanRoot.size());
    const QStringList files{"/install.sh", "/bin/paraelio", backend,
                           "/bin/paraelio-runtime/LICENSE", "/LICENSE", "/ARTWORK.md",
                           "/paraelio.desktop", "/paraelio.png"};
    for (const auto &relative : directories) {
        const QFileInfo info(cleanRoot + relative);
        if (!info.isDir() || info.isSymLink() || info.ownerId() != getuid())
            return false;
    }
    for (const auto &relative : files) {
        const QFileInfo info(cleanRoot + relative);
        if (!info.isFile() || info.isSymLink() || info.ownerId() != getuid())
            return false;
    }
    QDirIterator contents(cleanRoot, QDir::AllEntries | QDir::Hidden | QDir::System
                                          | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (contents.hasNext()) {
        const auto path = contents.next().mid(cleanRoot.size());
        if (!directories.contains(path) && !files.contains(path)) {
            const auto info = contents.fileInfo();
            if (!info.isFile() || info.isSymLink() || info.ownerId() != getuid()
                || (path != "/build-info.json" && path != "/bin/paraelio-updater"))
                return false;
        }
    }
    const QDir data(QFileInfo(cleanRoot).absolutePath());
    const auto desktop = data.filePath("applications/paraelio.desktop");
    const auto icon = data.filePath("icons/hicolor/scalable/apps/paraelio.png");
    const auto expectedDesktop = QFileInfo(canonicalRoot + "/paraelio.desktop").canonicalFilePath();
    const auto expectedIcon = QFileInfo(canonicalRoot + "/paraelio.png").canonicalFilePath();
    return !expectedDesktop.isEmpty() && !expectedIcon.isEmpty()
        && QFileInfo(desktop).isSymLink()
        && QFileInfo(desktop).canonicalFilePath() == expectedDesktop
        && QFileInfo(icon).isSymLink()
        && QFileInfo(icon).canonicalFilePath() == expectedIcon;
}

int lockUpdateInstallation(bool exclusive)
{
    const auto path = QFile::encodeName(updateInstallationRoot() + ".lock");
    const int descriptor = open(path.constData(), O_CREAT | O_CLOEXEC | O_NOFOLLOW | O_RDWR, 0600);
    if (descriptor == -1)
        return -1;
    struct stat info{};
    if (fstat(descriptor, &info) == 0 && S_ISREG(info.st_mode) && info.st_uid == getuid()
        && flock(descriptor, (exclusive ? LOCK_EX : LOCK_SH) | LOCK_NB) == 0)
        return descriptor;
    close(descriptor);
    return -1;
}
