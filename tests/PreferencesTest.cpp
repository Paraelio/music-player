#include "Appearance.h"
#include "PreferencesController.h"

#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QtTest>
#include <utility>

namespace {
QJsonObject settings(bool autoplay, bool syncHistory, bool mpris, bool cacheEnabled)
{
    return {{"playback", QJsonObject{{"autoplay", autoplay}, {"sync_history_to_youtube_music", syncHistory}}},
            {"mpris", QJsonObject{{"enabled", mpris}}},
            {"cache", QJsonObject{{"enabled", cacheEnabled}}}};
}

struct Backend {
    QString command;
    QJsonObject args;
    SocketClient::Callback callback;
    int requests = 0;
    int restarts = 0;
    int versionRequests = 0;
    bool versionAvailable = true;
    QString versionReport = "=== paraelio-backend diagnostics ===\nVersion: 2.1.0\n";
    PreferencesController preferences{
        [this](const QString &name, const QJsonObject &payload, SocketClient::Callback complete) {
            if (name == "doctor") {
                ++versionRequests;
                complete(versionAvailable
                    ? SocketClient::Reply{SocketClient::Reply::None,
                                          QJsonObject{{"report", versionReport}}, {}}
                    : SocketClient::Reply{SocketClient::Reply::Backend, {}, "unknown command"});
                return;
            }
            QVERIFY(!callback);
            ++requests;
            command = name;
            args = payload;
            callback = std::move(complete);
        },
        [this] {
            ++restarts;
            preferences.setConnection(false);
            return true;
        }};

    void respond(const SocketClient::Reply &reply)
    {
        QVERIFY(callback);
        std::exchange(callback, {})(reply);
    }

    void returnSettings(bool autoplay, bool syncHistory, bool mpris, bool cacheEnabled = true,
                        int cachedFiles = 0, int cachedBytes = 0)
    {
        QCOMPARE(command, QString("config_get"));
        respond({SocketClient::Reply::None,
                 QJsonObject{{"settings", settings(autoplay, syncHistory, mpris, cacheEnabled)}}, {}});
        returnCacheUsage(cachedFiles, cachedBytes);
    }

    void returnCacheUsage(int files, int bytes)
    {
        QCOMPARE(command, QString("cache_status"));
        QVERIFY(args.isEmpty());
        respond({SocketClient::Reply::None, QJsonObject{{"file_count", files}, {"total_bytes", bytes}}, {}});
    }

    void returnSaved()
    {
        QCOMPARE(command, QString("config_update"));
        respond({SocketClient::Reply::None, QJsonObject{{"restart_required", true}}, {}});
    }
};

QQuickItem *findControl(QObject *dialog, const QString &text)
{
    for (auto *item : dialog->findChildren<QQuickItem *>()) {
        if (item->property("text").toString() == text && item->metaObject()->indexOfSignal("clicked()") != -1)
            return item;
    }
    return nullptr;
}

QQuickItem *findText(QObject *dialog, const QString &text)
{
    for (auto *item : dialog->findChildren<QQuickItem *>()) {
        if (item->property("text").toString() == text)
            return item;
    }
    return nullptr;
}
}

class PreferencesTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QQuickStyle::setStyle("Basic");
    }

    void loadsValuesAndRejectsInvalidReply()
    {
        Backend backend;
        auto &prefs = backend.preferences;
        prefs.setConnection(true, false, "external");
        prefs.load();
        QVERIFY(prefs.busy());
        backend.respond({SocketClient::Reply::None, QJsonObject{{"settings", QJsonObject{}}}, {}});
        QVERIFY(!prefs.loaded());
        QVERIFY(!prefs.message().isEmpty());
        backend.returnCacheUsage(0, 0);
        prefs.save(true, true, true, true);
        QCOMPARE(backend.requests, 2);

        prefs.load();
        backend.returnSettings(true, false, true);
        QVERIFY(prefs.loaded());
        QVERIFY(prefs.autoplay());
        QVERIFY(!prefs.syncHistory());
        QVERIFY(prefs.mpris());
    }

    void reportsBackendVersionAndRefreshesOnReconnect()
    {
        Backend backend;
        auto &prefs = backend.preferences;
        prefs.setConnection(true, false, "first");
        QCOMPARE(backend.versionRequests, 1);
        QCOMPARE(prefs.backendVersion(), QString("2.1.0"));

        prefs.setConnection(true, false, "first");
        QCOMPARE(backend.versionRequests, 1);

        prefs.setConnection(false);
        QVERIFY(prefs.backendVersion().isEmpty());

        backend.versionAvailable = false;
        prefs.setConnection(true, false, "second");
        QCOMPARE(backend.versionRequests, 2);
        QVERIFY(prefs.backendVersion().isEmpty());

        backend.versionAvailable = true;
        backend.versionReport = "Version: 1.3.2\n";
        prefs.setConnection(true, false, "third");
        QCOMPARE(backend.versionRequests, 3);
        QCOMPARE(prefs.backendVersion(), QString("1.3.2"));
    }

    void savesOnlyChangedValuesAndPreservesExternalService()
    {
        Backend backend;
        auto &prefs = backend.preferences;
        prefs.setConnection(true, false, "external");
        prefs.load();
        backend.returnSettings(true, true, true);
        prefs.save(true, true, true, true);
        QCOMPARE(backend.requests, 2);

        prefs.save(true, false, false, true);
        const QJsonObject expected{{"settings", QJsonObject{
            {"playback", QJsonObject{{"sync_history_to_youtube_music", false}}},
            {"mpris", QJsonObject{{"enabled", false}}}}}};
        QCOMPARE(backend.args, expected);
        backend.returnSaved();
        QVERIFY(!prefs.syncHistory());
        QVERIFY(!prefs.mpris());
        QVERIFY(prefs.restartRequired());
        QVERIFY(prefs.message().contains("serviço externo"));
        prefs.restartBackend();
        QCOMPARE(backend.restarts, 0);
    }

    void savesOnlyTheCacheOptionUsingTheExistingRestartContract()
    {
        Backend backend;
        auto &prefs = backend.preferences;
        prefs.setConnection(true, false, "external");
        prefs.load();
        backend.returnSettings(true, false, true);
        QVERIFY(prefs.cacheEnabled());

        prefs.save(true, false, true, false);
        const QJsonObject expected{{"settings", QJsonObject{{"cache", QJsonObject{{"enabled", false}}}}}};
        QCOMPARE(backend.args, expected);
        backend.returnSaved();
        QVERIFY(!prefs.cacheEnabled());
        QVERIFY(prefs.restartRequired());
        QVERIFY(prefs.message().contains("serviço externo"));
    }

    void reportsSaveRejectionAndReadsBackLostReply()
    {
        Backend backend;
        auto &prefs = backend.preferences;
        prefs.setConnection(true, true, "owned");
        prefs.load();
        backend.returnSettings(true, true, true);
        prefs.save(false, true, true, true);
        backend.respond({SocketClient::Reply::Backend, {}, "private backend diagnostic"});
        QVERIFY(prefs.autoplay());
        QVERIFY(prefs.loaded());
        QVERIFY(!prefs.restartRequired());
        QVERIFY(!prefs.message().contains("private backend diagnostic"));
        QVERIFY(!prefs.message().isEmpty());

        prefs.save(false, true, true, true);
        backend.respond({SocketClient::Reply::Transport, {}, {}});
        QVERIFY(prefs.busy());
        prefs.save(false, true, true, true);
        QCOMPARE(backend.requests, 5);
        backend.returnSettings(false, true, true);
        QVERIFY(!prefs.autoplay());
        QVERIFY(prefs.restartRequired());
    }

    void checksNewOwnedInstanceAndSavedValues_data()
    {
        QTest::addColumn<bool>("managed");
        QTest::addColumn<QString>("instance");
        QTest::addColumn<bool>("autoplay");
        QTest::addColumn<bool>("applied");
        QTest::addColumn<bool>("cacheEnabled");
        QTest::newRow("matching") << true << QString("replacement") << false << true << false;
        QTest::newRow("different-settings") << true << QString("replacement") << true << false << false;
        QTest::newRow("different-cache-setting") << true << QString("replacement") << false << false << true;
        QTest::newRow("same-instance") << true << QString("owned") << false << false << false;
        QTest::newRow("external-takeover") << false << QString("external") << false << false << false;
    }

    void checksNewOwnedInstanceAndSavedValues()
    {
        QFETCH(bool, managed);
        QFETCH(QString, instance);
        QFETCH(bool, autoplay);
        QFETCH(bool, applied);
        QFETCH(bool, cacheEnabled);
        Backend backend;
        auto &prefs = backend.preferences;
        prefs.setConnection(true, true, "owned");
        prefs.load();
        backend.returnSettings(true, true, true);
        prefs.save(false, true, true, false);
        backend.returnSaved();
        prefs.restartBackend();
        QCOMPARE(backend.restarts, 1);
        QVERIFY(prefs.busy());
        QVERIFY(!prefs.connected());
        prefs.setConnection(true, managed, instance);
        QVERIFY(prefs.busy());
        backend.returnSettings(autoplay, true, true, cacheEnabled);
        QVERIFY(prefs.connected());
        QVERIFY(prefs.loaded());
        QVERIFY(!prefs.busy());
        QCOMPARE(prefs.restartRequired(), !applied);
    }

    void dialogKeepsEditsOnRejectionAndOffersManagedRestartAfterSave()
    {
        Backend backend;
        auto &prefs = backend.preferences;
        prefs.setConnection(true, true, "owned");
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        Appearance appearance(directory.filePath("settings.ini"), directory.filePath("colors.json"));
        QQmlEngine::setObjectOwnership(&prefs, QQmlEngine::CppOwnership);
        QQmlEngine::setObjectOwnership(&appearance, QQmlEngine::CppOwnership);
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"preferences", QVariant::fromValue(&prefs)},
                                     {"appearance", QVariant::fromValue(&appearance)}});
        engine.loadFromModule("PreferencesTestUi", "PreferencesDialogWindow");
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *dialog = engine.rootObjects().first()->findChild<QObject *>("preferencesDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());

        backend.returnSettings(true, true, true);
        auto *autoplay = findControl(dialog, QStringLiteral("Recomendações ao fim da fila"));
        auto *save = findControl(dialog, QStringLiteral("Salvar"));
        auto *restart = findControl(dialog, QStringLiteral("Reiniciar e aplicar"));
        QVERIFY(autoplay && save && restart);
        QVERIFY(findText(dialog, QStringLiteral("Backend: Versão 2.1.0")));
        QVERIFY(autoplay->property("checked").toBool());
        QVERIFY(!save->isEnabled());
        QVERIFY(!restart->isVisible());

        QVERIFY(autoplay->setProperty("checked", false));
        QVERIFY(save->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(save, "clicked"));
        backend.respond({SocketClient::Reply::Backend, {}, "write denied"});
        QVERIFY(!autoplay->property("checked").toBool());
        QVERIFY(save->isEnabled());
        QVERIFY(!restart->isVisible());

        QVERIFY(QMetaObject::invokeMethod(save, "clicked"));
        backend.returnSaved();
        QVERIFY(!save->isEnabled());
        QVERIFY(restart->isVisible() && restart->isEnabled());
        const auto content = dialog->property("contentItem").value<QQuickItem *>();
        QVERIFY(content);
        QTRY_VERIFY(restart->mapToItem(content, QPointF(restart->width(), 0)).x() <= content->width());
        QVERIFY(QMetaObject::invokeMethod(restart, "clicked"));
        QCOMPARE(backend.restarts, 1);
    }

    void cacheClearRequiresConfirmationAndRefreshesUsage_data()
    {
        QTest::addColumn<int>("failure");
        QTest::addColumn<int>("remainingFiles");
        QTest::addColumn<int>("remainingBytes");
        QTest::newRow("success") << int(SocketClient::Reply::None) << 0 << 0;
        QTest::newRow("rejected") << int(SocketClient::Reply::Backend) << 2 << 3072;
        QTest::newRow("lost-reply") << int(SocketClient::Reply::Transport) << 1 << 1024;
    }

    void cacheClearRequiresConfirmationAndRefreshesUsage()
    {
        QFETCH(int, failure);
        QFETCH(int, remainingFiles);
        QFETCH(int, remainingBytes);
        Backend backend;
        auto &prefs = backend.preferences;
        prefs.setConnection(true, false, "external");
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        Appearance appearance(directory.filePath("settings.ini"), directory.filePath("colors.json"));
        QQmlEngine::setObjectOwnership(&prefs, QQmlEngine::CppOwnership);
        QQmlEngine::setObjectOwnership(&appearance, QQmlEngine::CppOwnership);
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"preferences", QVariant::fromValue(&prefs)},
                                     {"appearance", QVariant::fromValue(&appearance)}});
        engine.loadFromModule("PreferencesTestUi", "PreferencesDialogWindow");
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *dialog = engine.rootObjects().first()->findChild<QObject *>("preferencesDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        backend.returnSettings(true, false, true, false, 2, 3072);

        auto *cache = findControl(dialog, QStringLiteral("Usar cache de áudio"));
        auto *clear = findControl(dialog, QStringLiteral("Limpar cache"));
        auto *confirm = findControl(dialog, QStringLiteral("Confirmar limpeza"));
        auto *cancel = findControl(dialog, QStringLiteral("Cancelar"));
        QVERIFY(cache && clear && confirm && cancel);
        QVERIFY(!cache->property("checked").toBool());
        QVERIFY(clear->isEnabled());
        QVERIFY(!confirm->isVisible());
        QCOMPARE(prefs.cacheUsage(), QLocale().formattedDataSize(3072));
        QVERIFY(cache->setProperty("checked", true));

        const int beforeClear = backend.requests;
        QVERIFY(QMetaObject::invokeMethod(clear, "clicked"));
        QVERIFY(confirm->isVisible() && confirm->isEnabled());
        QVERIFY(cancel->isVisible() && cancel->isEnabled());
        QCOMPARE(backend.requests, beforeClear);
        QVERIFY(QMetaObject::invokeMethod(cancel, "clicked"));
        QVERIFY(!confirm->isVisible());
        QCOMPARE(backend.requests, beforeClear);
        QCOMPARE(prefs.cacheUsage(), QLocale().formattedDataSize(3072));

        QVERIFY(QMetaObject::invokeMethod(clear, "clicked"));
        QVERIFY(QMetaObject::invokeMethod(confirm, "clicked"));
        QCOMPARE(backend.command, QString("cache_clear"));
        const QJsonObject confirmation{{"confirm", true}};
        QCOMPARE(backend.args, confirmation);
        QVERIFY(!clear->isEnabled());
        if (failure == SocketClient::Reply::None)
            backend.respond({SocketClient::Reply::None, QJsonObject{{"removed_files", 2}}, {}});
        else
            backend.respond({static_cast<SocketClient::Reply::Failure>(failure), {}, "backend detail"});
        QCOMPARE(backend.requests, beforeClear + 2);
        QVERIFY(!clear->isEnabled());
        backend.returnCacheUsage(remainingFiles, remainingBytes);

        QCOMPARE(prefs.cacheUsage(), QLocale().formattedDataSize(remainingBytes));
        QCOMPARE(clear->isEnabled(), remainingFiles > 0);
        QCOMPARE(prefs.cacheMessage(), failure == SocketClient::Reply::None ? QString("Limpeza concluída.")
            : QString("O backend não confirmou a limpeza do cache."));
        QVERIFY(!prefs.cacheEnabled());
        QVERIFY(cache->property("checked").toBool());
    }

    void refreshesAfterReconnectAndIgnoresThePreviousClearReply()
    {
        Backend backend;
        auto &prefs = backend.preferences;
        prefs.setConnection(true, false, "first");
        prefs.load();
        backend.returnSettings(true, true, true, true, 1, 1024);
        prefs.clearCache();
        auto stale = std::exchange(backend.callback, {});
        QVERIFY(stale);

        prefs.setConnection(false);
        QVERIFY(!prefs.canClearCache());
        QVERIFY(prefs.cacheUsage().isEmpty());
        prefs.setConnection(true, false, "second");
        backend.returnSettings(true, true, true, true, 2, 4096);
        const int requests = backend.requests;
        stale({SocketClient::Reply::None, QJsonObject{{"removed_files", 1}}, {}});
        QCOMPARE(backend.requests, requests);
        QCOMPARE(prefs.cacheUsage(), QLocale().formattedDataSize(4096));
        QCOMPARE(prefs.cacheMessage(), QString("O backend não confirmou a limpeza do cache."));
    }

    void invalidUsageDisablesClearUntilManualRefreshSucceeds()
    {
        Backend backend;
        auto &prefs = backend.preferences;
        prefs.setConnection(true, false, "external");
        prefs.refreshCacheUsage();
        backend.respond({SocketClient::Reply::None, QJsonObject{{"file_count", 1}, {"total_bytes", -1}}, {}});
        QVERIFY(prefs.cacheUsage().isEmpty());
        QVERIFY(!prefs.canClearCache());
        prefs.clearCache();
        QCOMPARE(backend.requests, 1);

        prefs.refreshCacheUsage();
        backend.returnCacheUsage(1, 2048);
        QVERIFY(prefs.canClearCache());
        QCOMPARE(prefs.cacheUsage(), QLocale().formattedDataSize(2048));
    }

    void appearanceCanBeSavedWithoutABackend()
    {
        Backend backend;
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto settingsPath = directory.filePath("settings.ini");
        const auto palettePath = directory.filePath("colors.json");
        Appearance appearance(settingsPath, palettePath);
        QQmlEngine::setObjectOwnership(&backend.preferences, QQmlEngine::CppOwnership);
        QQmlEngine::setObjectOwnership(&appearance, QQmlEngine::CppOwnership);
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"preferences", QVariant::fromValue(&backend.preferences)},
                                     {"appearance", QVariant::fromValue(&appearance)}});
        engine.loadFromModule("PreferencesTestUi", "PreferencesDialogWindow");
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        auto *dialog = window->findChild<QObject *>("preferencesDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        auto *pywal = findControl(dialog, QStringLiteral("Usar tema do pywal"));
        QVERIFY(pywal && pywal->isVisible() && pywal->isEnabled());
        QVERIFY(findText(dialog, QStringLiteral("Backend: Versão indisponível")));
        QVERIFY(!pywal->property("checked").toBool());
        const auto center = pywal->mapToScene(QPointF(pywal->width() / 2, pywal->height() / 2)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, center);
        QVERIFY(appearance.usePywal());
        QVERIFY(appearance.colors().isEmpty());
        QVERIFY(appearance.message().contains("Reabra"));
        QCOMPARE(backend.requests, 0);
        Appearance relaunched(settingsPath, palettePath);
        QVERIFY(relaunched.usePywal());
        QVERIFY(relaunched.message().contains("indisponível"));
    }
};

QTEST_MAIN(PreferencesTest)
#include "PreferencesTest.moc"
