#include "UpdateController.h"
#include "BackendExtraction.h"
#include "Logging.h"
#include "UpdateInstall.h"
#include "UpdatePackage.h"
#include "UpdateRepository.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QStorageInfo>
#include <QSysInfo>
#include <QTimer>

namespace {
constexpr qint64 MetadataLimit = 16 * 1024;

bool secureUrl(const QUrl &url)
{
    return url.isValid() && url.scheme() == "https" && url.userInfo().isEmpty()
        && url.port(443) == 443 && !url.hasFragment();
}
}

UpdateController::UpdateController(UpdateEligibility eligibility, QNetworkAccessManager *network)
    : m_network(network ? network : new QNetworkAccessManager(this)), m_eligibility(eligibility)
{
    switch (eligibility) {
    case UpdateEligibility::Eligible:
        break;
    case UpdateEligibility::UnmanagedExecutable:
        m_ineligibleReason = tr("O Paraelio Music em execução não pertence à instalação gerenciada.");
        break;
    case UpdateEligibility::InvalidInstallation:
        m_ineligibleReason = tr("A instalação gerenciada do Paraelio Music não pôde ser validada.");
        break;
    case UpdateEligibility::MissingUpdater:
        m_ineligibleReason = tr("O atualizador não está disponível nesta instalação.");
        break;
    }
    connect(&m_helper, &QProcess::readyReadStandardOutput, this, [this] {
        Logging::writeProcessOutput(Logging::Component::Updater, m_helper.readAllStandardOutput());
    });
    connect(&m_helper, &QProcess::readyReadStandardError, this, [this] {
        Logging::writeProcessOutput(Logging::Component::Updater, m_helper.readAllStandardError(),
                                    Logging::Level::Warning);
    });
    connect(&m_helper, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        Logging::write(code == 0 && status == QProcess::NormalExit ? Logging::Level::Info
                                                                  : Logging::Level::Warning,
                       Logging::Component::Updater,
                       QStringLiteral("update helper finished: exit=%1 status=%2")
                           .arg(code)
                           .arg(status == QProcess::NormalExit ? QStringLiteral("normal")
                                                              : QStringLiteral("crashed")));
        if (m_state != "preparing")
            return;
        if (code == 0 && status == QProcess::NormalExit)
            setState("ready");
        else if (code == BackendExtractionError && status == QProcess::NormalExit)
            fail(tr("O cache para extrair o paraelio-backend está indisponível ou sem espaço."));
        else
            fail(tr("Não foi possível verificar ou preparar o pacote de atualização."));
    });
    connect(&m_helper, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            Logging::write(Logging::Level::Critical, Logging::Component::Updater,
                           QStringLiteral("update helper failed to start: %1").arg(m_helper.errorString()));
        if (m_state == "preparing" && error == QProcess::FailedToStart)
            fail(tr("Não foi possível iniciar o verificador de atualizações."));
    });
}

QString UpdateController::current() const
{
    return QCoreApplication::applicationVersion();
}

bool UpdateController::uninstallSupported() const
{
    return m_eligibility == UpdateEligibility::Eligible && !m_uninstalling
        && QFileInfo(QCoreApplication::applicationDirPath() + "/paraelio-updater").isExecutable()
        && QFileInfo(updateInstallationRoot() + "/install.sh").isExecutable();
}

bool UpdateController::canUninstall() const
{
    if (!uninstallSupported() || m_helper.state() != QProcess::NotRunning)
        return false;
    return m_state != "checking" && m_state != "downloading" && m_state != "preparing"
        && m_state != "ready" && m_state != "installing" && m_state != "uninstalling";
}

void UpdateController::setState(const QString &state)
{
    Logging::write(Logging::Level::Debug, Logging::Component::Updater,
                   QStringLiteral("state %1 -> %2").arg(m_state, state));
    m_state = state;
    emit changed();
}

void UpdateController::reset()
{
    if (m_reply) {
        disconnect(m_reply, nullptr, this, nullptr);
        m_reply->abort();
        m_reply->deleteLater();
        m_reply.clear();
    }
    m_output.close();
    m_metadata.clear();
    m_workspace.reset();
    m_progress = 0;
}

void UpdateController::fail(const QString &message)
{
    Logging::write(Logging::Level::Warning, Logging::Component::Updater, message);
    reset();
    m_message = message;
    setState("error");
}

void UpdateController::check()
{
    if (m_reply || m_helper.state() != QProcess::NotRunning || m_state == "installing"
        || m_uninstalling)
        return;
    reset();
    m_message.clear();
    m_candidate.clear();
    m_releaseUrl = QUrl(UpdateRepository::releaseRoot());
    m_checksumUrl.clear();
    m_archiveUrl.clear();
    m_archiveSize = 0;
    Logging::write(Logging::Level::Info, Logging::Component::Updater, QStringLiteral("checking for updates"));
    setState("checking");
    request(UpdateRepository::latestManifest(), Step::Metadata);
}

void UpdateController::request(const QUrl &url, Step step, int redirects)
{
    const auto host = url.host();
    const auto expected = step == Step::Metadata ? UpdateRepository::latestManifest()
        : step == Step::Archive ? m_archiveUrl : m_checksumUrl;
    const bool assetHost = UpdateRepository::isAssetHost(host);
    const bool taggedManifest = step == Step::Metadata && UpdateRepository::isTaggedManifest(url);
    if (!secureUrl(url) || redirects > 4
        || (redirects == 0 ? url != expected
            : url != expected && !assetHost && !taggedManifest)) {
        fail(tr("O GitHub retornou um endereço de download inválido."));
        return;
    }

    m_step = step;
    m_received = 0;
    QNetworkRequest request(url);
    request.setTransferTimeout(15000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setRawHeader("User-Agent", "Paraelio/" + current().toUtf8());
    request.setRawHeader("Accept-Encoding", "identity");
    m_reply = m_network->get(request);
    QTimer::singleShot(step == Step::Archive ? 300000 : 20000, m_reply, &QNetworkReply::abort);
    m_reply->setReadBufferSize(128 * 1024);
    connect(m_reply, &QNetworkReply::readyRead, this, &UpdateController::receive);
    connect(m_reply, &QNetworkReply::finished, this, [this, url, redirects] { finished(url, redirects); });
}

void UpdateController::receive()
{
    while (m_reply && m_reply->bytesAvailable()) {
        const auto data = m_reply->read(64 * 1024);
        if (data.isEmpty())
            break;
        if (m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200)
            continue;
        const auto limit = m_step == Step::Metadata ? MetadataLimit
            : m_step == Step::Checksum ? 512 : m_archiveSize;
        if (data.size() > limit - m_received) {
            fail(tr("A resposta do GitHub ultrapassou o tamanho esperado."));
            return;
        }
        m_received += data.size();
        if (m_step == Step::Metadata)
            m_metadata += data;
        else if (m_output.write(data) != data.size()) {
            fail(tr("Não foi possível gravar o pacote no disco."));
            return;
        }
    }
    if (m_step == Step::Archive && m_archiveSize > 0) {
        m_progress = double(m_received) / double(m_archiveSize);
        emit changed();
    }
}

void UpdateController::finished(const QUrl &url, int redirects)
{
    receive();
    if (!m_reply)
        return;
    auto *reply = m_reply.data();
    m_reply.clear();
    reply->deleteLater();
    const auto target = reply->attribute(QNetworkRequest::RedirectionTargetAttribute);
    const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (target.isValid() && code >= 300 && code < 400) {
        request(url.resolved(target.toUrl()), m_step, redirects + 1);
        return;
    }

    if (m_step == Step::Metadata && (code == 429 || (code == 403
        && (reply->rawHeader("X-RateLimit-Remaining") == "0" || reply->hasRawHeader("Retry-After"))))) {
        m_message = tr("O GitHub limitou as consultas. Tente novamente mais tarde.");
        setState("rate-limited");
        return;
    }
    if (code != 200 || reply->error() != QNetworkReply::NoError) {
        Logging::write(Logging::Level::Warning, Logging::Component::Network,
                       QStringLiteral("request to %1 failed: %2 (HTTP %3)")
                           .arg(url.host(), reply->errorString()).arg(code));
        fail(tr("Não foi possível concluir a consulta ou o download do GitHub."));
        return;
    }
    if (m_step == Step::Metadata) {
        parseRelease();
        return;
    }
    if (!m_output.flush() || (m_step == Step::Archive && m_received != m_archiveSize)) {
        fail(tr("O download ficou incompleto."));
        return;
    }
    m_output.close();
    if (m_step == Step::Checksum) {
        m_output.setFileName(m_workspace->filePath("download.tar.gz"));
        if (!m_output.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
            fail(tr("Não foi possível iniciar o download."));
            return;
        }
        request(m_archiveUrl, Step::Archive);
    } else {
        prepare();
    }
}

void UpdateController::parseRelease()
{
    const auto manifest = QJsonDocument::fromJson(m_metadata).object();
    m_metadata.clear();
    const auto version = manifest.value("version").toString();
    if (manifest.value("schema").toInt() != 1 || !isStableUpdateVersion(version)) {
        fail(tr("O GitHub não retornou um manifesto de atualização válido."));
        return;
    }
    m_candidate = version;
    const auto tag = "v" + version;
    m_releaseUrl = UpdateRepository::releaseTag(tag);
    if (!isNewerUpdateVersion(m_candidate, current())) {
        setState("current");
        return;
    }
    const auto size = manifest.value("archive_size").toInteger();
    const auto checksumSize = manifest.value("checksum_size").toInteger();
    if (manifest.value("platform").toString() == "linux-x86_64"
        && size > 0 && size <= MaxUpdateArchiveSize
        && checksumSize > 0 && checksumSize <= 512) {
        m_archiveUrl = UpdateRepository::archive(tag, version);
        m_checksumUrl = UpdateRepository::checksum(tag, version);
        m_archiveSize = size;
    }
    if (m_eligibility != UpdateEligibility::Eligible) {
        m_message = m_ineligibleReason.isEmpty()
            ? tr("Esta instalação não pode ser atualizada automaticamente.")
            : m_ineligibleReason;
        setState("incompatible");
        return;
    }
    if (QSysInfo::currentCpuArchitecture() != "x86_64") {
        m_message = tr("Esta arquitetura não é compatível com atualizações automáticas.");
        setState("incompatible");
        return;
    }
    if (m_checksumUrl.isEmpty() || m_archiveUrl.isEmpty()) {
        m_message = tr("O release não oferece um pacote compatível para esta plataforma.");
        setState("incompatible");
        return;
    }
    setState("available");
}

void UpdateController::download()
{
    if (m_state != "available")
        return;
    const auto directory = QFileInfo(updateInstallationRoot()).absolutePath();
    const QStorageInfo storage(directory);
    if (!storage.isValid() || storage.bytesAvailable() < m_archiveSize * 3) {
        fail(tr("Espaço insuficiente para preparar a atualização."));
        return;
    }
    m_workspace = std::make_unique<QTemporaryDir>(directory + "/.paraelio-update-XXXXXX");
    if (!m_workspace->isValid()) {
        fail(tr("Não foi possível preparar o diretório da atualização."));
        return;
    }
    m_output.setFileName(m_workspace->filePath("download.sha256"));
    if (!m_output.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        fail(tr("Não foi possível gravar o checksum da atualização."));
        return;
    }
    setState("downloading");
    Logging::write(Logging::Level::Info, Logging::Component::Updater,
                   QStringLiteral("downloading update %1").arg(m_candidate));
    request(m_checksumUrl, Step::Checksum);
}

void UpdateController::prepare()
{
    Logging::write(Logging::Level::Info, Logging::Component::Updater,
                   QStringLiteral("preparing update %1").arg(m_candidate));
    setState("preparing");
    m_helper.start(QCoreApplication::applicationDirPath() + "/paraelio-updater",
                   {"prepare", m_workspace->path(), m_candidate});
}

void UpdateController::cancel()
{
    if (m_state == "downloading" || m_state == "preparing" || m_state == "ready") {
        if (m_helper.state() != QProcess::NotRunning) {
            setState("cancelling");
            connect(&m_helper, &QProcess::finished, this, [this] {
                reset();
                setState("available");
            }, Qt::SingleShotConnection);
            m_helper.kill();
        } else {
            reset();
            setState("available");
        }
    }
}

void UpdateController::install()
{
    if (m_state != "ready" || m_uninstalling)
        return;
    auto originalArgs = QCoreApplication::arguments().mid(1);
    const auto resultAt = originalArgs.indexOf("--update-result");
    if (resultAt >= 0 && resultAt + 1 < originalArgs.size()) {
        originalArgs.removeAt(resultAt + 1);
        originalArgs.removeAt(resultAt);
    }
    if (!QProcess::startDetached(QCoreApplication::applicationDirPath() + "/paraelio-updater",
                QStringList{"commit", m_workspace->path(), m_candidate,
                            QString::number(QCoreApplication::applicationPid())} + originalArgs)) {
        fail(tr("Não foi possível iniciar a instalação da atualização."));
        return;
    }
    m_workspace->setAutoRemove(false);
    Logging::write(Logging::Level::Info, Logging::Component::Updater,
                   QStringLiteral("installing update %1").arg(m_candidate));
    setState("installing");
    emit restartRequested();
}

void UpdateController::uninstall()
{
    if (!canUninstall())
        return;
    const auto root = updateInstallationRoot();
    if (!isManagedExecutable(QCoreApplication::applicationFilePath(), root)
        || !isManagedInstallation(root)
        || !QFileInfo(root + "/install.sh").isExecutable()) {
        fail(tr("Não foi possível validar a instalação para desinstalação."));
        return;
    }
    m_message.clear();
    m_uninstalling = true;
    Logging::write(Logging::Level::Info, Logging::Component::Updater, QStringLiteral("uninstalling application"));
    emit changed();
    if (!QProcess::startDetached(QCoreApplication::applicationDirPath() + "/paraelio-updater",
            QStringList{"uninstall", QString::number(QCoreApplication::applicationPid())})) {
        m_uninstalling = false;
        fail(tr("Não foi possível iniciar a desinstalação."));
        return;
    }
    setState("uninstalling");
    emit uninstallRequested();
}
