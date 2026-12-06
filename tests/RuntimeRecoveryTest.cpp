#include "PlayerController.h"

#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPointer>
#include <QSaveFile>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QtTest>
#include <csignal>

namespace {
void respond(QLocalSocket *socket, const QJsonValue &data)
{
    const QJsonObject response{{"ok", true}, {"data", data}};
    socket->write(QJsonDocument(response).toJson(QJsonDocument::Compact) + '\n');
    socket->disconnectFromServer();
}

class TestBackend
{
public:
    TestBackend()
    {
        QObject::connect(&server, &QLocalServer::newConnection, &server, [this] {
            while (auto *socket = server.nextPendingConnection()) {
                QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
                QObject::connect(socket, &QLocalSocket::readyRead, socket, [this, socket] { receive(socket); });
                receive(socket);
            }
        });
    }

    QJsonObject event() const { return {{"instance", instance}, {"revision", 0}}; }
    QJsonObject queue() const
    {
        return {{"instance", instance}, {"entry_ids", QJsonArray{1}},
                {"tracks", QJsonArray{QJsonObject{{"video_id", instance}}}}, {"current_index", 0}};
    }

    QLocalServer server;
    QString instance = "first";
    QString settingsPath;
    QPointer<QLocalSocket> longPoll;
    std::function<bool(const QString &, QLocalSocket *)> handle;

private:
    void receive(QLocalSocket *socket)
    {
        if (!socket->canReadLine())
            return;
        const auto request = QJsonDocument::fromJson(socket->readLine()).object();
        const auto command = request.value("command").toString();
        if (handle && handle(command, socket))
            return;
        if (command == "events") {
            if (request.value("args").toObject().value("instance").toString() == instance)
                longPoll = socket;
            else
                respond(socket, event());
        } else if (command == "status") {
            respond(socket, QJsonObject{{"is_playing", true}, {"queue_length", 1},
                                       {"track", QJsonObject{{"video_id", instance}}}});
        } else if (command == "queue") {
            respond(socket, queue());
        } else if (command == "auth_status") {
            respond(socket, QJsonObject{{"configured", true}});
        } else if (command == "config_get" && !settingsPath.isEmpty()) {
            QFile file(settingsPath);
            const auto settings = file.open(QIODevice::ReadOnly)
                ? QJsonDocument::fromJson(file.readAll()).object()
                : QJsonObject{{"playback", QJsonObject{{"autoplay", true},
                                                         {"sync_history_to_youtube_music", true}}},
                              {"mpris", QJsonObject{{"enabled", true}}},
                              {"cache", QJsonObject{{"enabled", true}}}};
            respond(socket, QJsonObject{{"settings", settings}});
        } else if (command == "config_update" && !settingsPath.isEmpty()) {
            QSaveFile file(settingsPath);
            const auto settings = request.value("args").toObject().value("settings").toObject();
            const auto data = QJsonDocument(settings).toJson(QJsonDocument::Compact);
            if (file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit())
                respond(socket, QJsonObject{{"restart_required", true}});
            else
                socket->disconnectFromServer();
        } else if (command == "cache_status") {
            respond(socket, QJsonObject{{"file_count", 0}, {"total_bytes", 0}});
        } else {
            respond(socket, QJsonValue::Null);
        }
    }
};
}

class RuntimeRecoveryTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QLocalServer server;
        QVERIFY2(server.listen(directory.filePath("probe.sock")), qPrintable(server.errorString()));
    }

    void reportsUnavailableExtractionCacheAndAllowsRetry()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QFile blockedCache(directory.filePath("cache"));
        QVERIFY(blockedCache.open(QIODevice::WriteOnly));
        blockedCache.close();
        const auto previousCache = qgetenv("XDG_CACHE_HOME");
        const auto restoreEnvironment = qScopeGuard([previousCache] {
            if (previousCache.isNull())
                qunsetenv("XDG_CACHE_HOME");
            else
                qputenv("XDG_CACHE_HOME", previousCache);
            qunsetenv("PARAELIO_TEST_BACKEND_SOCKET");
        });
        const auto path = directory.filePath("backend.sock");
        qputenv("XDG_CACHE_HOME", QFile::encodeName(blockedCache.fileName()));
        qputenv("PARAELIO_TEST_BACKEND_SOCKET", path.toUtf8());
        PlayerController player(path, QCoreApplication::applicationFilePath());
        player.start();
        QTRY_VERIFY(player.retryRequired());
        QVERIFY(player.connectionError().contains("cache"));
        QVERIFY(!player.connected());

        QVERIFY(blockedCache.remove());
        player.retryConnection();
        QTRY_VERIFY(player.connected());
        QSignalSpy finished(&player, &PlayerController::shutdownFinished);
        player.shutdown();
        QTRY_COMPARE(finished.size(), 1);
    }

    void appliesPreferencesByRestartingOwnedBackend()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("backend.sock");
        qputenv("PARAELIO_TEST_BACKEND_SOCKET", path.toUtf8());
        PlayerController player(path, QCoreApplication::applicationFilePath());
        player.start();
        QTRY_VERIFY(player.connected());
        auto *preferences = player.preferences();
        QVERIFY(preferences->managed());
        const auto original = player.track().value("videoId").toString();
        QVERIFY(!original.isEmpty());
        preferences->load();
        QTRY_VERIFY(preferences->loaded() && !preferences->busy());
        QVERIFY(preferences->autoplay());
        QVERIFY(preferences->syncHistory());
        QVERIFY(preferences->mpris());
        QVERIFY(preferences->cacheEnabled());

        preferences->save(false, false, false, false);
        QTRY_VERIFY(preferences->restartRequired());
        QCOMPARE(player.track().value("videoId").toString(), original);
        preferences->restartBackend();
        QTRY_VERIFY(player.connected() && preferences->loaded() && !preferences->busy()
                    && !preferences->restartRequired());
        QVERIFY(preferences->managed());
        QVERIFY(player.track().value("videoId").toString() != original);
        QVERIFY(!preferences->autoplay());
        QVERIFY(!preferences->syncHistory());
        QVERIFY(!preferences->mpris());
        QVERIFY(!preferences->cacheEnabled());

        QSignalSpy finished(&player, &PlayerController::shutdownFinished);
        player.shutdown();
        QTRY_COMPARE(finished.size(), 1);
        qunsetenv("PARAELIO_TEST_BACKEND_SOCKET");
    }

    void restartsOwnedProcessAndOffersManualRetry()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("backend.sock");
        qputenv("PARAELIO_TEST_BACKEND_SOCKET", path.toUtf8());
        PlayerController player(path, QCoreApplication::applicationFilePath());
        player.start();
        QString lastInstance;
        for (int start = 0; start < 3; ++start) {
            QTRY_VERIFY(player.connected());
            QVERIFY(player.playing());
            QCOMPARE(player.queue().size(), 1);
            const auto instance = player.queue().first().toMap().value("instance").toString();
            QVERIFY(instance != lastInstance);
            QCOMPARE(player.track().value("videoId").toString(), instance);
            lastInstance = instance;
            player.next();
            QTRY_VERIFY(!player.connected());
        }
        QTRY_VERIFY(player.retryRequired());
        QTest::qWait(1500);
        QVERIFY(player.retryRequired());
        QVERIFY(!player.connected());
        QVERIFY(player.queue().isEmpty());

        player.retryConnection();
        QTRY_VERIFY(player.connected());
        QVERIFY(!player.retryRequired());
        QSignalSpy finished(&player, &PlayerController::shutdownFinished);
        player.shutdown();
        QTRY_COMPARE(finished.size(), 1);
        qunsetenv("PARAELIO_TEST_BACKEND_SOCKET");
    }

    void preservesIndependentBackend_data()
    {
        QTest::addColumn<QString>("backendPath");
        QTest::newRow("default-socket") << QCoreApplication::applicationFilePath();
        QTest::newRow("explicit-socket") << QString();
    }

    void preservesIndependentBackend()
    {
        QFETCH(QString, backendPath);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("backend.sock");
        qputenv("PARAELIO_TEST_BACKEND_SOCKET", path.toUtf8());
        QProcess external;
        external.start(QCoreApplication::applicationFilePath(), {"serve"});
        QVERIFY(external.waitForStarted());
        QTRY_VERIFY(QFileInfo::exists(path));

        PlayerController player(path, backendPath);
        player.start();
        QTRY_VERIFY(player.connected());
        QCOMPARE(player.track().value("videoId").toString(), QString::number(external.processId()));
        QVERIFY(!player.preferences()->managed());
        auto *preferences = player.preferences();
        preferences->load();
        QTRY_VERIFY(preferences->loaded() && !preferences->busy());
        preferences->save(false, false, false, false);
        QTRY_VERIFY(preferences->restartRequired());
        preferences->restartBackend();
        QVERIFY(player.connected());
        QCOMPARE(player.track().value("videoId").toString(), QString::number(external.processId()));

        external.kill();
        QVERIFY(external.waitForFinished());
        QTRY_VERIFY(!player.connected());
        QTest::qWait(1500);
        QVERIFY(!player.connected());
        external.start(QCoreApplication::applicationFilePath(), {"serve"});
        QVERIFY(external.waitForStarted());
        QTRY_VERIFY(player.connected());
        QCOMPARE(player.track().value("videoId").toString(), QString::number(external.processId()));
        QSignalSpy finished(&player, &PlayerController::shutdownFinished);
        player.shutdown();
        QCOMPARE(finished.size(), 1);
        QCOMPARE(external.state(), QProcess::Running);
        external.terminate();
        QVERIFY(external.waitForFinished());
        qunsetenv("PARAELIO_TEST_BACKEND_SOCKET");
    }

    void incompatibleReplies_data()
    {
        QTest::addColumn<QString>("command");
        QTest::addColumn<QByteArray>("reply");
        QTest::newRow("malformed-json") << QString("events") << QByteArray("invalid\n");
        QTest::newRow("unsupported-events")
            << QString("events") << QByteArray("{\"ok\":false,\"error\":\"unknown command\"}\n");
        QTest::newRow("wrong-status") << QString("status") << QByteArray("{\"ok\":true,\"data\":{}}\n");
        QTest::newRow("wrong-queue") << QString("queue") << QByteArray("{\"ok\":true,\"data\":{}}\n");
    }

    void incompatibleReplies()
    {
        QFETCH(QString, command);
        QFETCH(QByteArray, reply);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("backend.sock");
        TestBackend backend;
        QVERIFY(backend.server.listen(path));
        backend.handle = [&](const QString &name, QLocalSocket *socket) {
            if (name != command)
                return false;
            socket->write(reply);
            socket->disconnectFromServer();
            return true;
        };

        PlayerController player(path, {});
        player.start();
        QTRY_VERIFY(player.retryRequired());
        QVERIFY(player.connectionError().contains("paraelio-backend"));
        QVERIFY(!player.connected());
        backend.handle = {};
        player.retryConnection();
        QTRY_VERIFY(player.connected());
    }

    void dropsRepliesAfterInstanceChanges()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("backend.sock");
        TestBackend backend;
        QVERIFY(backend.server.listen(path));
        QPointer<QLocalSocket> oldMutation;
        backend.handle = [&](const QString &command, QLocalSocket *socket) {
            if (command != "volume")
                return false;
            oldMutation = socket;
            return true;
        };
        PlayerController player(path, {});
        player.start();
        QTRY_VERIFY(player.connected() && backend.longPoll);
        const auto oldRow = player.queue().first().toMap();
        player.setVolume(25);
        QTRY_VERIFY(oldMutation);

        backend.instance = "replacement";
        respond(backend.longPoll, backend.event());
        QTRY_COMPARE(player.queue().value(0).toMap().value("instance").toString(), backend.instance);
        QTRY_VERIFY(player.connected());
        QVERIFY(!player.busy());
        QVERIFY(oldMutation);
        oldMutation->write("invalid\n");
        oldMutation->disconnectFromServer();
        QTRY_VERIFY(!oldMutation);
        QVERIFY(player.connected());
        QVERIFY(!player.retryRequired());
        player.removeQueue(oldRow.value("entryId").toLongLong(), oldRow.value("instance").toString());
        QVERIFY(!player.busy());
    }

    void refreshesQueueBeforeAllowingRetryWithoutReplayingMutation()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("backend.sock");
        TestBackend backend;
        QVERIFY(backend.server.listen(path));
        QPointer<QLocalSocket> queueReply;
        int mutations = 0;
        backend.handle = [&](const QString &command, QLocalSocket *socket) {
            if (command == "queue_clear") {
                ++mutations;
                if (mutations == 1)
                    socket->disconnectFromServer();
                else
                    respond(socket, QJsonValue::Null);
                return true;
            }
            if (command == "queue" && mutations == 1) {
                queueReply = socket;
                return true;
            }
            return false;
        };
        PlayerController player(path, {});
        player.start();
        QTRY_VERIFY(player.connected());
        player.clearQueue();
        QTRY_VERIFY(queueReply);
        QVERIFY(!player.connected());
        player.clearQueue();
        QCOMPARE(mutations, 1);
        respond(queueReply, QJsonObject{{"instance", backend.instance}, {"tracks", QJsonArray{}},
                                        {"entry_ids", QJsonArray{}}, {"current_index", -1}});
        QTRY_VERIFY(player.connected());
        QVERIFY(player.queue().isEmpty());
        QCOMPARE(mutations, 1);
        player.clearQueue();
        QTRY_COMPARE(mutations, 2);
    }
};

int main(int argc, char **argv)
{
    if (argc == 2 && QByteArray(argv[1]) == "serve") {
        QCoreApplication app(argc, argv);
        TestBackend backend;
        backend.instance = QString::number(app.applicationPid());
        backend.handle = [](const QString &command, QLocalSocket *) {
            if (command == "next")
                std::raise(SIGKILL);
            return false;
        };
        const auto path = qEnvironmentVariable("PARAELIO_TEST_BACKEND_SOCKET");
        if (path.isEmpty())
            return 1;
        backend.settingsPath = path + ".settings";
        QLocalServer::removeServer(path);
        return backend.server.listen(path) ? app.exec() : 1;
    }
    QGuiApplication app(argc, argv);
    RuntimeRecoveryTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "RuntimeRecoveryTest.moc"
