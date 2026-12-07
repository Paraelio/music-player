#include "Appearance.h"
#include "Logging.h"
#include "PlayerController.h"
#include "UpdateController.h"
#include "UpdateInstall.h"

#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QTextStream>
#include <QTimer>

namespace {
QString launchFailureMessage(const QString &code)
{
    if (code == "update-success-restart")
        return QObject::tr("A atualização foi instalada, mas o Paraelio Music não pôde ser reaberto "
                           "automaticamente. Abra o aplicativo manualmente.");
    if (code == "update-failure-restart")
        return QObject::tr("A atualização não foi concluída e o Paraelio Music não pôde ser reaberto. "
                           "Abra o aplicativo manualmente e tente novamente.");
    if (code == "uninstall-failure-restart")
        return QObject::tr("A desinstalação falhou e o Paraelio Music não pôde ser reaberto. "
                           "Abra o aplicativo manualmente para consultar o diagnóstico.");
    return {};
}
}

int main(int argc, char *argv[])
{
#ifdef Q_OS_LINUX
    if (qEnvironmentVariableIsEmpty("QSG_RHI_BACKEND")) {
        qputenv("QSG_RHI_BACKEND", "vulkan");
    }
#endif

    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName("Paraelio");
    QGuiApplication::setApplicationDisplayName("Paraelio Music");
    QGuiApplication::setApplicationVersion(PARAELIO_VERSION);
    QGuiApplication::setDesktopFileName("paraelio");
    QGuiApplication::setWindowIcon(QIcon::fromTheme(QStringLiteral("paraelio")));

    QCommandLineParser parser;
    parser.setApplicationDescription("Paraelio Music, a Qt music player for paraelio-backend");
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption socketOption("socket", "Connect to a specific Unix socket.", "path",
                                          SocketClient::defaultPath());
    const QCommandLineOption fullscreenOption("fullscreen", "Start in fullscreen mode.");
    QCommandLineOption probeOption("update-probe");
    probeOption.setFlags(QCommandLineOption::HiddenFromHelp);
    QCommandLineOption resultOption("update-result", {}, "status");
    resultOption.setFlags(QCommandLineOption::HiddenFromHelp);
    QCommandLineOption uninstallResultOption("uninstall-result", {}, "status");
    uninstallResultOption.setFlags(QCommandLineOption::HiddenFromHelp);
    parser.addOptions({socketOption, fullscreenOption, probeOption, resultOption, uninstallResultOption});
    parser.process(app);
    Logging::initialize();
    Logging::installQtMessageHandler();
    const auto loggingShutdown = qScopeGuard([] { Logging::shutdown(); });

    if (QFontDatabase::hasFamily("Noto Sans"))
        QGuiApplication::setFont(QFont("Noto Sans"));
    QQuickStyle::setStyle("Basic");
    QString backendPath;
#ifdef PARAELIO_BACKEND_PATH
    if (!parser.isSet(socketOption))
        backendPath = QDir(app.applicationDirPath()).filePath(QStringLiteral(PARAELIO_BACKEND_PATH));
#endif
    const bool probing = parser.isSet(probeOption);
    Logging::write(probing ? Logging::Level::Debug : Logging::Level::Info,
                   Logging::Component::Application,
                   QStringLiteral("Paraelio %1 starting").arg(app.applicationVersion()));
    const auto installRoot = updateInstallationRoot();
    auto eligibility = UpdateEligibility::UnmanagedExecutable;
    if (!probing) {
        if (!isManagedExecutable(app.applicationFilePath(), installRoot))
            eligibility = UpdateEligibility::UnmanagedExecutable;
        else if (!isManagedInstallation(installRoot))
            eligibility = UpdateEligibility::InvalidInstallation;
        else if (!QFileInfo(app.applicationDirPath() + "/paraelio-updater").isExecutable())
            eligibility = UpdateEligibility::MissingUpdater;
        else
            eligibility = UpdateEligibility::Eligible;
    }
    const bool managed = eligibility == UpdateEligibility::Eligible;
    if (managed && lockUpdateInstallation(false) == -1) {
        Logging::write(Logging::Level::Critical, Logging::Component::Application,
                       QStringLiteral("Paraelio Music is being updated or its installation lock is unavailable."));
        return 1;
    }
    UpdateController updater(eligibility);
    Appearance appearance;
    PlayerController controller(parser.value(socketOption), backendPath);
    QObject::connect(&updater, &UpdateController::restartRequested, &controller, &PlayerController::shutdown);
    QObject::connect(&updater, &UpdateController::uninstallRequested, &controller, &PlayerController::shutdown);
    app.setQuitOnLastWindowClosed(false);
    QObject::connect(&app, &QGuiApplication::lastWindowClosed, &controller, &PlayerController::shutdown);
    QObject::connect(&controller, &PlayerController::shutdownFinished, &app, &QCoreApplication::quit,
                     Qt::QueuedConnection);
    QQmlEngine::setObjectOwnership(&controller, QQmlEngine::CppOwnership);
    QQmlEngine::setObjectOwnership(&appearance, QQmlEngine::CppOwnership);
    QQmlApplicationEngine engine;
    engine.addImageProvider("artwork", controller.createArtworkProvider());
    engine.setInitialProperties({{"updater", QVariant::fromValue(&updater)},
                                 {"startupProbe", probing},
                                 {"player", QVariant::fromValue(&controller)},
                                 {"appearance", QVariant::fromValue(&appearance)},
                                 {"startFullscreen", parser.isSet(fullscreenOption)}});
    engine.loadFromModule("Paraelio", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;

    if (probing) {
        QTextStream(stdout) << "Paraelio " << app.applicationVersion() << '\n';
        return 0;
    }
    if (!parser.isSet(resultOption) && !parser.isSet(uninstallResultOption)) {
        const auto message = launchFailureMessage(takeLaunchFailure());
        if (!message.isEmpty()) {
            QTimer::singleShot(0, &controller, [&controller, message] {
                emit controller.notice(message);
            });
        }
    }
    if (parser.isSet(resultOption)) {
        const auto outcome = parser.value(resultOption);
        QTimer::singleShot(0, &controller, [&controller, outcome] {
            emit controller.notice(outcome == "success" ? QObject::tr("O Paraelio Music foi atualizado.")
                : outcome == "rollback-cache" ? QObject::tr("O cache do paraelio-backend está indisponível ou sem espaço. "
                                                             "A versão anterior foi restaurada.")
                : outcome == "rollback" ? QObject::tr("A atualização falhou. A versão anterior foi restaurada.")
                : QObject::tr("Não foi possível instalar a atualização."));
        });
    }
    if (parser.isSet(uninstallResultOption)) {
        QTimer::singleShot(0, &controller, [&controller] {
            emit controller.notice(QObject::tr("Não foi possível desinstalar o Paraelio Music."));
        });
    }
    return app.exec();
}
