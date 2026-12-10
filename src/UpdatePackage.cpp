#include "UpdatePackage.h"
#include "UpdateInstall.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QVersionNumber>
#include <archive.h>
#include <archive_entry.h>
#include <array>
#include <memory>

namespace {
// Keep the published archive layout readable by the v1.6.10 updater.
const QString ArchiveBackend = QStringLiteral("bin/") + LegacyBackendPath;
const QString InstalledBackend = QStringLiteral("bin/") + BackendPath;
const QMap<QString, QString> BundleFiles{
    {"bin/paraelio", "bin/paraelio"},
    {"bin/paraelio-updater", "bin/paraelio-updater"},
    {ArchiveBackend, InstalledBackend},
    {"bin/paraelio-runtime/LICENSE", "bin/paraelio-runtime/LICENSE"},
    {"share/licenses/paraelio/LICENSE", "LICENSE"},
    {"share/licenses/paraelio/ARTWORK.md", "ARTWORK.md"},
    {"share/paraelio/paraelio.desktop", "paraelio.desktop"},
    {"share/paraelio/paraelio.png", "paraelio.png"},
    {"install.sh", "install.sh"},
    {"build-info.json", "build-info.json"}
};

const QSet<QString> BundleDirectories{
    "", "bin", "bin/paraelio-runtime", "share", "share/licenses",
    "share/licenses/paraelio", "share/paraelio"
};

bool executable(const QString &path)
{
    return path == "install.sh" || path == "bin/paraelio" || path == "bin/paraelio-updater"
        || path == ArchiveBackend;
}

bool validBuildInfo(const QString &path, const QString &version)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 4096)
        return false;
    const auto data = QJsonDocument::fromJson(file.readAll()).object();
    const auto frontend = data.value("paraelio").toObject();
    const auto backend = data.value("paraelio_backend").toObject();
    static const QRegularExpression sha("^[0-9a-f]{40}$");
    return frontend.value("version").toString() == version
        && !backend.value("version").toString().isEmpty()
        && sha.match(frontend.value("sha").toString()).hasMatch()
        && sha.match(backend.value("sha").toString()).hasMatch();
}

QString extract(QFile &input, const QString &destination)
{
    std::unique_ptr<archive, decltype(&archive_read_free)> reader(archive_read_new(), &archive_read_free);
    if (!reader || archive_read_support_filter_gzip(reader.get()) != ARCHIVE_OK
        || archive_read_support_format_tar(reader.get()) != ARCHIVE_OK
        || archive_read_open_fd(reader.get(), input.handle(), 64 * 1024) != ARCHIVE_OK)
        return "Cannot open the release archive.";

    QSet<QString> files;
    QSet<QString> directories;
    qint64 extracted = 0;
    constexpr qint64 ExtractedLimit = 768LL * 1024 * 1024;
    archive_entry *entry = nullptr;
    int status = 0;
    while ((status = archive_read_next_header(reader.get(), &entry)) == ARCHIVE_OK) {
        if (archive_entry_hardlink(entry) || archive_entry_symlink(entry))
            return "The release archive contains a link.";
        const QString name = QString::fromUtf8(archive_entry_pathname(entry));
        const auto type = archive_entry_filetype(entry);
        if (!name.startsWith("paraelio-linux/"))
            return "The release archive contains an unexpected path.";
        auto relative = name.mid(QString("paraelio-linux/").size());
        if (type == AE_IFDIR) {
            if (relative.endsWith('/'))
                relative.chop(1);
            if (!BundleDirectories.contains(relative) || directories.contains(relative))
                return "The release archive contains an unexpected directory.";
            directories.insert(relative);
            continue;
        }
        const qint64 size = archive_entry_size(entry);
        if (type != AE_IFREG || !BundleFiles.contains(relative) || files.contains(relative)
            || size <= 0 || size > ExtractedLimit - extracted)
            return "The release archive contains an invalid file.";
        extracted += size;
        const QString path = destination + "/" + BundleFiles.value(relative);
        if (!QDir().mkpath(QFileInfo(path).absolutePath()))
            return "Cannot prepare files in the installation directory.";
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
            return "Cannot stage the release file.";
        std::array<char, 65536> bytes;
        qint64 written = 0;
        while (written < size) {
            const auto count = archive_read_data(reader.get(), bytes.data(), bytes.size());
            if (count <= 0 || count > size - written || file.write(bytes.data(), count) != count)
                return "Cannot extract the release file completely.";
            written += count;
        }
        if (!file.flush() || !file.setPermissions(executable(relative)
                ? QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
                : QFileDevice::ReadOwner | QFileDevice::WriteOwner))
            return "Cannot finish writing the release file.";
        files.insert(relative);
    }
    if (status != ARCHIVE_EOF || files.size() != BundleFiles.size())
        return "The release archive is incomplete.";
    return {};
}
}

bool isStableUpdateVersion(const QString &version)
{
    static const QRegularExpression pattern("^(0|[1-9][0-9]{0,8})\\.(0|[1-9][0-9]{0,8})\\.(0|[1-9][0-9]{0,8})$");
    return pattern.match(version).hasMatch();
}

bool isNewerUpdateVersion(const QString &candidate, const QString &current)
{
    return isStableUpdateVersion(candidate) && isStableUpdateVersion(current)
        && QVersionNumber::fromString(candidate) > QVersionNumber::fromString(current);
}

QString prepareUpdatePackage(const QString &archivePath, const QString &checksumPath,
                             const QString &version, const QString &stage)
{
    if (!isStableUpdateVersion(version))
        return "Invalid release version.";
    QFile checksum(checksumPath);
    if (!checksum.open(QIODevice::ReadOnly) || checksum.size() > 512)
        return "Cannot read the release checksum.";
    const auto filename = "paraelio-" + version + "-linux-x86_64.tar.gz";
    const QRegularExpression format("\\A([0-9a-fA-F]{64}) [ *]"
                                    + QRegularExpression::escape(filename) + "\\n?\\z");
    const auto match = format.match(QString::fromUtf8(checksum.readAll()));
    if (!match.hasMatch())
        return "Invalid release checksum.";
    QFile bundle(archivePath);
    if (!bundle.open(QIODevice::ReadOnly) || bundle.size() > MaxUpdateArchiveSize)
        return "Cannot read the release archive.";
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&bundle) || hash.result().toHex() != match.captured(1).toLatin1().toLower())
        return "The release archive checksum does not match.";
    if (!bundle.seek(0) || !QDir().mkdir(stage))
        return "Cannot prepare the update staging directory.";
    const auto error = extract(bundle, stage);
    if (!error.isEmpty())
        return error;
    if (!validBuildInfo(stage + "/build-info.json", version))
        return "The release version or build information does not match.";
    return {};
}

QString stageDesktopBundle(const QString &source, const QString &destination, const QString &version)
{
    if (!validBuildInfo(source + "/build-info.json", version) || !QDir().mkdir(destination))
        return "Cannot stage this release package.";
    for (auto it = BundleFiles.cbegin(); it != BundleFiles.cend(); ++it) {
        const QFileInfo input(it.key() == ArchiveBackend
            ? bundledBackendPath(source + "/bin") : source + "/" + it.key());
        const auto output = destination + "/" + it.value();
        if (!input.isFile() || input.isSymLink() || input.size() <= 0
            || !QDir().mkpath(QFileInfo(output).absolutePath()) || !QFile::copy(input.filePath(), output))
            return "Cannot stage the complete release package.";
    }
    return {};
}
