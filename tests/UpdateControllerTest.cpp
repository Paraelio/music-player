#include "UpdateController.h"
#include "UpdateInstall.h"
#include "UpdatePackage.h"
#include "UpdateRepository.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>
#include <cstring>
#include <functional>
#include <unistd.h>
#include <utility>

namespace {
class Reply final : public QNetworkReply
{
public:
    Reply(const QNetworkRequest &request, int status, QByteArray body, QObject *parent,
          const QUrl &target = {})
        : QNetworkReply(parent), m_body(std::move(body))
    {
        setRequest(request);
        setUrl(request.url());
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, status);
        if (target.isValid())
            setAttribute(QNetworkRequest::RedirectionTargetAttribute, target);
        open(QIODevice::ReadOnly);
        QTimer::singleShot(0, this, [this] {
            if (isFinished())
                return;
            emit readyRead();
            setFinished(true);
            emit finished();
        });
    }

    void abort() override
    {
        if (!isFinished()) {
            setFinished(true);
            setError(OperationCanceledError, "Cancelled");
            emit finished();
        }
    }

    qint64 bytesAvailable() const override { return m_body.size() + QNetworkReply::bytesAvailable(); }

protected:
    qint64 readData(char *destination, qint64 size) override
    {
        if (m_body.isEmpty())
            return -1;
        const auto count = std::min<qint64>(size, m_body.size());
        std::memcpy(destination, m_body.constData(), count);
        m_body.remove(0, count);
        return count;
    }

private:
    QByteArray m_body;
};

class Releases final : public QNetworkAccessManager
{
public:
    QByteArray body;
    int status = 200;
    bool interruptArchive = false;
    QList<QUrl> requests;

protected:
    QNetworkReply *createRequest(Operation, const QNetworkRequest &request, QIODevice *) override
    {
        requests.append(request.url());
        if (interruptArchive && request.url().path().endsWith(".sha256"))
            return new Reply(request, 200, QByteArray(64, 'a') + "  paraelio-1.5.0-linux-x86_64.tar.gz\n", this);
        if (interruptArchive && request.url().path().endsWith(".tar.gz"))
            return new Reply(request, 200, "short", this);
        return new Reply(request, status, body, this);
    }
};

class Routed final : public QNetworkAccessManager
{
public:
    std::function<QNetworkReply *(const QNetworkRequest &)> route;
    QList<QUrl> requests;

protected:
    QNetworkReply *createRequest(Operation, const QNetworkRequest &request, QIODevice *) override
    {
        requests.append(request.url());
        return route(request);
    }
};

QByteArray release(const QString &version, bool prerelease = false, bool includeAssets = true)
{
    return QJsonDocument(QJsonObject{
        {"schema", 1}, {"version", prerelease ? version + "-rc1" : version},
        {"platform", "linux-x86_64"}, {"archive_size", includeAssets ? 150 : 0},
        {"checksum_size", includeAssets ? 150 : 0}
    }).toJson();
}

bool writeFile(const QString &path)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write("x") == 1;
}

bool createLink(const QString &target, const QString &link)
{
    QDir().mkpath(QFileInfo(link).absolutePath());
    return ::symlink(QFile::encodeName(target).constData(), QFile::encodeName(link).constData()) == 0;
}

bool createInstallation(const QString &root, const QString &data, const QString &linkRoot = {})
{
    for (const auto *directory : {"", "/bin", "/bin/paraelio-runtime"}) {
        if (!QDir().mkpath(root + directory))
            return false;
    }
    for (const auto *file : {"/install.sh", "/bin/paraelio", "/bin/paraelio-runtime/muse-backend",
                             "/bin/paraelio-runtime/LICENSE", "/LICENSE", "/ARTWORK.md",
                             "/paraelio.desktop", "/paraelio.png"}) {
        if (!writeFile(root + file))
            return false;
    }
    const auto targetRoot = linkRoot.isEmpty() ? root : linkRoot;
    return createLink(targetRoot + "/paraelio.desktop", data + "/applications/paraelio.desktop")
        && createLink(targetRoot + "/paraelio.png",
                      data + "/icons/hicolor/scalable/apps/paraelio.png");
}
}

class UpdateControllerTest : public QObject
{
    Q_OBJECT

private slots:
    void numericStableVersions()
    {
        QVERIFY(isNewerUpdateVersion("1.10.0", "1.9.9"));
        QVERIFY(!isNewerUpdateVersion("1.4.0", "1.4.0"));
        QVERIFY(!isNewerUpdateVersion("1.5.0-rc1", "1.4.0"));
        QVERIFY(!isStableUpdateVersion("1.04.0"));
    }

    void relaunchFailureMarkerRoundTrip()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto previous = qgetenv("XDG_STATE_HOME");
        qputenv("XDG_STATE_HOME", directory.path().toUtf8());
        recordLaunchFailure("update-success-restart");
        const auto marker = QDir(directory.path()).filePath("paraelio/relaunch-failure");
        QVERIFY(QFileInfo::exists(marker));
        QCOMPARE(takeLaunchFailure(), QStringLiteral("update-success-restart"));
        QVERIFY(!QFileInfo::exists(marker));
        QCOMPARE(takeLaunchFailure(), QString());
        if (previous.isNull())
            qunsetenv("XDG_STATE_HOME");
        else
            qputenv("XDG_STATE_HOME", previous);
    }

    void checksAvailableAndCurrent()
    {
        QCoreApplication::setApplicationVersion("1.4.0");
        Releases network;
        UpdateController updates(UpdateEligibility::Eligible, &network);
        network.body = release("1.10.0");
        updates.check();
        QTRY_COMPARE(updates.state(), "available");
        QCOMPARE(updates.candidate(), "1.10.0");
        QCOMPARE(network.requests.constFirst(), UpdateRepository::latestManifest());

        network.body = release("1.4.0");
        updates.check();
        QTRY_COMPARE(updates.state(), "current");
    }

    void followsCanonicalReleaseRedirects()
    {
        QCoreApplication::setApplicationVersion("1.5.0");
        const auto latest = UpdateRepository::latestManifest();
        const auto tagged = QUrl("https://github.com/Paraelio/music-player/releases/download/v1.6.0/update.json");
        Routed network;
        network.route = [&network, latest, tagged](const QNetworkRequest &request) -> QNetworkReply * {
            if (request.url() == latest)
                return new Reply(request, 302, {}, &network, tagged);
            if (request.url() == tagged)
                return new Reply(request, 200, release("1.6.0"), &network);
            return new Reply(request, 404, {}, &network);
        };
        UpdateController updates(UpdateEligibility::Eligible, &network);
        updates.check();
        QTRY_COMPARE(updates.state(), "available");
        QCOMPARE(network.requests, (QList<QUrl>{latest, tagged}));
    }

    void followsAssetHostRedirects()
    {
        QTemporaryDir data;
        QVERIFY(data.isValid());
        const auto previous = qgetenv("XDG_DATA_HOME");
        qputenv("XDG_DATA_HOME", data.path().toUtf8());
        QCoreApplication::setApplicationVersion("1.5.0");
        const auto latest = UpdateRepository::latestManifest();
        const auto checksum = UpdateRepository::checksum("v1.6.0", "1.6.0");
        const auto archive = UpdateRepository::archive("v1.6.0", "1.6.0");
        const QUrl checksumAsset("https://release-assets.githubusercontent.com/checksum");
        const QUrl archiveAsset("https://objects.githubusercontent.com/archive");
        const QByteArray manifest = QJsonDocument(QJsonObject{
            {"schema", 1}, {"version", "1.6.0"}, {"platform", "linux-x86_64"},
            {"archive_size", 4}, {"checksum_size", 150}
        }).toJson();
        Routed network;
        network.route = [&network, latest, checksum, archive, checksumAsset, archiveAsset, manifest](
                            const QNetworkRequest &request) -> QNetworkReply * {
            if (request.url() == latest)
                return new Reply(request, 200, manifest, &network);
            if (request.url() == checksum)
                return new Reply(request, 302, {}, &network, checksumAsset);
            if (request.url() == checksumAsset)
                return new Reply(request, 200, QByteArray(64, 'a')
                    + "  paraelio-1.6.0-linux-x86_64.tar.gz\n", &network);
            if (request.url() == archive)
                return new Reply(request, 302, {}, &network, archiveAsset);
            if (request.url() == archiveAsset)
                return new Reply(request, 200, "data", &network);
            return new Reply(request, 404, {}, &network);
        };
        UpdateController updates(UpdateEligibility::Eligible, &network);
        updates.check();
        QTRY_COMPARE(updates.state(), "available");
        updates.download();
        QTRY_COMPARE(updates.state(), "error");
        QCOMPARE(network.requests,
                 (QList<QUrl>{latest, checksum, checksumAsset, archive, archiveAsset}));
        if (previous.isNull())
            qunsetenv("XDG_DATA_HOME");
        else
            qputenv("XDG_DATA_HOME", previous);
    }

    void rejectsUnrelatedRepositoryRedirect()
    {
        QCoreApplication::setApplicationVersion("1.5.0");
        const auto latest = UpdateRepository::latestManifest();
        Routed network;
        network.route = [&network, latest](const QNetworkRequest &request) -> QNetworkReply * {
            if (request.url() == latest)
                return new Reply(request, 302, {}, &network,
                                 QUrl("https://github.com/Other/paraelio/releases/download/v1.6.0/update.json"));
            return new Reply(request, 404, {}, &network);
        };
        UpdateController updates(UpdateEligibility::Eligible, &network);
        updates.check();
        QTRY_COMPARE(updates.state(), "error");
        QCOMPARE(network.requests.size(), 1);
        QVERIFY(!updates.message().isEmpty());
    }

    void rejectsInsecureRedirect()
    {
        QCoreApplication::setApplicationVersion("1.5.0");
        const auto latest = UpdateRepository::latestManifest();
        Routed network;
        network.route = [&network, latest](const QNetworkRequest &request) -> QNetworkReply * {
            if (request.url() == latest)
                return new Reply(request, 302, {}, &network,
                                 QUrl("http://github.com/Paraelio/music-player/releases/download/v1.6.0/update.json"));
            return new Reply(request, 404, {}, &network);
        };
        UpdateController updates(UpdateEligibility::Eligible, &network);
        updates.check();
        QTRY_COMPARE(updates.state(), "error");
        QCOMPARE(network.requests.size(), 1);
    }

    void rejectsRedirectLoops()
    {
        QCoreApplication::setApplicationVersion("1.5.0");
        const auto latest = UpdateRepository::latestManifest();
        Routed network;
        network.route = [&network, latest](const QNetworkRequest &request) -> QNetworkReply * {
            return new Reply(request, 302, {}, &network, latest);
        };
        UpdateController updates(UpdateEligibility::Eligible, &network);
        updates.check();
        QTRY_COMPARE(updates.state(), "error");
        QCOMPARE(network.requests.size(), 5);
    }

    void rejectsChecksumRedirectToUnknownHost()
    {
        QTemporaryDir data;
        QVERIFY(data.isValid());
        const auto previous = qgetenv("XDG_DATA_HOME");
        qputenv("XDG_DATA_HOME", data.path().toUtf8());
        QCoreApplication::setApplicationVersion("1.5.0");
        const auto latest = UpdateRepository::latestManifest();
        const auto checksum = UpdateRepository::checksum("v1.6.0", "1.6.0");
        const QByteArray manifest = QJsonDocument(QJsonObject{
            {"schema", 1}, {"version", "1.6.0"}, {"platform", "linux-x86_64"},
            {"archive_size", 4}, {"checksum_size", 150}
        }).toJson();
        Routed network;
        network.route = [&network, latest, checksum, manifest](
                            const QNetworkRequest &request) -> QNetworkReply * {
            if (request.url() == latest)
                return new Reply(request, 200, manifest, &network);
            if (request.url() == checksum)
                return new Reply(request, 302, {}, &network, QUrl("https://example.com/checksum"));
            return new Reply(request, 404, {}, &network);
        };
        UpdateController updates(UpdateEligibility::Eligible, &network);
        updates.check();
        QTRY_COMPARE(updates.state(), "available");
        updates.download();
        QTRY_COMPARE(updates.state(), "error");
        QCOMPARE(network.requests, (QList<QUrl>{latest, checksum}));
        if (previous.isNull())
            qunsetenv("XDG_DATA_HOME");
        else
            qputenv("XDG_DATA_HOME", previous);
    }

    void cancellationAndInterruptedDownloadRemoveStaging()
    {
        QCoreApplication::setApplicationVersion("1.4.0");
        QTemporaryDir data;
        QVERIFY(data.isValid());
        const auto previous = qgetenv("XDG_DATA_HOME");
        qputenv("XDG_DATA_HOME", data.path().toUtf8());
        Releases network;
        network.body = release("1.5.0");
        network.interruptArchive = true;
        UpdateController updates(UpdateEligibility::Eligible, &network);
        updates.check();
        QTRY_COMPARE(updates.state(), "available");
        updates.download();
        QCOMPARE(updates.state(), "downloading");
        updates.cancel();
        QCOMPARE(updates.state(), "available");
        QCOMPARE(QDir(data.path()).entryList(QDir::Hidden | QDir::NoDotAndDotDot | QDir::Dirs).size(), 0);

        updates.download();
        QTRY_COMPARE(updates.state(), "error");
        QCOMPARE(QDir(data.path()).entryList(QDir::Hidden | QDir::NoDotAndDotDot | QDir::Dirs).size(), 0);
        if (previous.isNull())
            qunsetenv("XDG_DATA_HOME");
        else
            qputenv("XDG_DATA_HOME", previous);
    }

    void downloadsUnderSymlinkedDataDirectory()
    {
        QCoreApplication::setApplicationVersion("1.4.0");
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto realData = temp.path() + "/real-data";
        const auto linkedData = temp.path() + "/linked-data";
        QVERIFY(QDir().mkpath(realData));
        QVERIFY(::symlink(QFile::encodeName(realData).constData(),
                          QFile::encodeName(linkedData).constData()) == 0);
        const auto previous = qgetenv("XDG_DATA_HOME");
        qputenv("XDG_DATA_HOME", linkedData.toUtf8());
        Releases network;
        network.body = release("1.5.0");
        network.interruptArchive = true;
        UpdateController updates(UpdateEligibility::Eligible, &network);
        updates.check();
        QTRY_COMPARE(updates.state(), "available");
        updates.download();
        QCOMPARE(updates.state(), "downloading");
        QCOMPARE(QDir(linkedData).entryList(QDir::Hidden | QDir::NoDotAndDotDot | QDir::Dirs).size(), 1);
        updates.cancel();
        QCOMPARE(updates.state(), "available");
        QCOMPARE(QDir(linkedData).entryList(QDir::Hidden | QDir::NoDotAndDotDot | QDir::Dirs).size(), 0);
        if (previous.isNull())
            qunsetenv("XDG_DATA_HOME");
        else
            qputenv("XDG_DATA_HOME", previous);
    }

    void showsTheAvailableRelease()
    {
        QCoreApplication::setApplicationVersion("1.4.0");
        Releases network;
        network.body = release("1.4.1");
        UpdateController updates(UpdateEligibility::Eligible, &network);
        updates.check();
        QTRY_COMPARE(updates.state(), "available");
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"controller", QVariant::fromValue(&updates)}});
        engine.loadFromModule("UpdateTestUi", "UpdateDialogWindow");
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        const auto image = window->grabWindow();
        QVERIFY(!image.isNull());
        const auto output = qEnvironmentVariable("PARAELIO_UPDATE_SCREENSHOTS");
        if (!output.isEmpty())
            QVERIFY(image.save(QDir(output).filePath("github-update.png")));
    }

    void ignoresPrereleasesAndHandlesUnavailableAssets()
    {
        QCoreApplication::setApplicationVersion("1.4.0");
        Releases network;
        UpdateController updates(UpdateEligibility::Eligible, &network);
        network.body = release("1.5.0", true);
        updates.check();
        QTRY_COMPARE(updates.state(), "error");

        network.body = release("1.5.0", false, false);
        updates.check();
        QTRY_COMPARE(updates.state(), "incompatible");
        QVERIFY(!updates.message().isEmpty());

        network.status = 403;
        updates.check();
        QTRY_COMPARE(updates.state(), "error");

        network.status = 429;
        updates.check();
        QTRY_COMPARE(updates.state(), "rate-limited");

        network.status = 200;
        network.body = release("1.5.0");
        UpdateController manual(UpdateEligibility::InvalidInstallation, &network);
        manual.check();
        QTRY_COMPARE(manual.state(), "incompatible");
        QVERIFY(!manual.message().isEmpty());
        QCOMPARE(manual.releaseUrl().host(), "github.com");
    }

    void rejectsIncompatiblePlatformAndMalformedManifest()
    {
        QCoreApplication::setApplicationVersion("1.5.0");
        Releases network;
        UpdateController updates(UpdateEligibility::Eligible, &network);
        network.body = QJsonDocument(QJsonObject{
            {"schema", 1}, {"version", "1.6.0"}, {"platform", "linux-arm64"},
            {"archive_size", 150}, {"checksum_size", 150}
        }).toJson();
        updates.check();
        QTRY_COMPARE(updates.state(), "incompatible");
        QVERIFY(!updates.message().isEmpty());
        QCOMPARE(network.requests.size(), 1);

        network.body = QJsonDocument(QJsonObject{
            {"schema", 2}, {"version", "1.6.0"}, {"platform", "linux-x86_64"},
            {"archive_size", 150}, {"checksum_size", 150}
        }).toJson();
        updates.check();
        QTRY_COMPARE(updates.state(), "error");
    }

    void reportsDistinctIneligibilityReasons()
    {
        QCoreApplication::setApplicationVersion("1.4.0");
        Releases network;
        network.body = release("1.5.0");
        UpdateController invalid(UpdateEligibility::InvalidInstallation, &network);
        invalid.check();
        QTRY_COMPARE(invalid.state(), "incompatible");
        UpdateController missing(UpdateEligibility::MissingUpdater, &network);
        missing.check();
        QTRY_COMPARE(missing.state(), "incompatible");
        QVERIFY(!invalid.message().isEmpty());
        QVERIFY(!missing.message().isEmpty());
        QVERIFY(invalid.message() != missing.message());
    }

    void recognizesInstallationsUnderSymlinkedParent()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto realData = temp.path() + "/real-data";
        const auto linkedData = temp.path() + "/linked-data";
        QVERIFY(QDir().mkpath(realData));
        QVERIFY(::symlink(QFile::encodeName(realData).constData(),
                          QFile::encodeName(linkedData).constData()) == 0);
        const auto root = linkedData + "/paraelio-installation";
        QVERIFY(createInstallation(root, linkedData));
        QVERIFY(isManagedInstallation(root));
        QVERIFY(isManagedExecutable(root + "/bin/paraelio", root));
        QVERIFY(!isManagedExecutable(temp.path() + "/paraelio", root));

        const auto canonicalRoot = QFileInfo(root).canonicalFilePath();
        QVERIFY(!canonicalRoot.isEmpty());
        QVERIFY(QFile::remove(linkedData + "/applications/paraelio.desktop"));
        QVERIFY(QFile::remove(linkedData + "/icons/hicolor/scalable/apps/paraelio.png"));
        QVERIFY(createLink(canonicalRoot + "/paraelio.desktop",
                           linkedData + "/applications/paraelio.desktop"));
        QVERIFY(createLink(canonicalRoot + "/paraelio.png",
                           linkedData + "/icons/hicolor/scalable/apps/paraelio.png"));
        QVERIFY(isManagedInstallation(root));
    }

    void rejectsInstallationRootSymlink()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto data = temp.path() + "/data";
        QVERIFY(QDir().mkpath(data));
        const auto realRoot = data + "/real-installation";
        QVERIFY(createInstallation(realRoot, data));
        const auto root = data + "/paraelio-installation";
        QVERIFY(::symlink(QFile::encodeName(realRoot).constData(),
                          QFile::encodeName(root).constData()) == 0);
        QVERIFY(!isManagedInstallation(root));
    }

    void rejectsInternalSymlinks()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto data = temp.path() + "/data";
        const auto root = data + "/paraelio-installation";
        QVERIFY(createInstallation(root, data));
        QVERIFY(QDir(root).rename("bin", "bin-real"));
        QVERIFY(::symlink(QFile::encodeName(root + "/bin-real").constData(),
                          QFile::encodeName(root + "/bin").constData()) == 0);
        QVERIFY(!isManagedInstallation(root));
    }

    void rejectsUnexpectedFilesAndLinkTargets()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto data = temp.path() + "/data";
        const auto root = data + "/paraelio-installation";
        QVERIFY(createInstallation(root, data));
        QVERIFY(writeFile(root + "/unexpected"));
        QVERIFY(!isManagedInstallation(root));
        QVERIFY(QFile::remove(root + "/unexpected"));

        const auto link = data + "/applications/paraelio.desktop";
        QVERIFY(QFile::remove(link));
        QVERIFY(writeFile(data + "/outside.desktop"));
        QVERIFY(createLink(data + "/outside.desktop", link));
        QVERIFY(!isManagedInstallation(root));
    }

    void uninstallRequiresAManagedInstallation()
    {
        QTemporaryDir data;
        QVERIFY(data.isValid());
        const auto previous = qgetenv("XDG_DATA_HOME");
        qputenv("XDG_DATA_HOME", data.path().toUtf8());
        Releases network;
        UpdateController updates(UpdateEligibility::UnmanagedExecutable, &network);
        QVERIFY(!updates.uninstallSupported());
        QVERIFY(!updates.canUninstall());
        QSignalSpy requested(&updates, &UpdateController::uninstallRequested);
        updates.uninstall();
        QCOMPARE(requested.count(), 0);
        QCOMPARE(updates.state(), QString("idle"));
        if (previous.isNull())
            qunsetenv("XDG_DATA_HOME");
        else
            qputenv("XDG_DATA_HOME", previous);
    }

    void uninstallRechecksTheRunningExecutable()
    {
        if (!QFileInfo(QCoreApplication::applicationDirPath() + "/paraelio-updater").isExecutable())
            QSKIP("the updater executable is not built next to this test");
        QTemporaryDir data;
        QVERIFY(data.isValid());
        const auto root = data.path() + "/paraelio-installation";
        QVERIFY(createInstallation(root, data.path()));
        QVERIFY(QFile::setPermissions(root + "/install.sh", QFileDevice::ReadOwner
            | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        const auto previous = qgetenv("XDG_DATA_HOME");
        qputenv("XDG_DATA_HOME", data.path().toUtf8());
        Releases network;
        UpdateController updates(UpdateEligibility::Eligible, &network);
        QVERIFY(updates.uninstallSupported());
        QVERIFY(updates.canUninstall());
        QSignalSpy requested(&updates, &UpdateController::uninstallRequested);
        updates.uninstall();
        QCOMPARE(requested.count(), 0);
        QCOMPARE(updates.state(), QString("error"));
        QVERIFY(!updates.message().isEmpty());
        if (previous.isNull())
            qunsetenv("XDG_DATA_HOME");
        else
            qputenv("XDG_DATA_HOME", previous);
    }
};

QTEST_MAIN(UpdateControllerTest)
#include "UpdateControllerTest.moc"
