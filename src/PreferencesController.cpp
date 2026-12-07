#include "PreferencesController.h"

#include <QLocale>
#include <QRegularExpression>
#include <utility>

PreferencesController::PreferencesController(Request request, std::function<bool()> restart)
    : m_request(std::move(request)), m_restart(std::move(restart))
{
}

bool PreferencesController::Values::operator==(const Values &other) const
{
    return autoplay == other.autoplay && syncHistory == other.syncHistory && mpris == other.mpris
        && cacheEnabled == other.cacheEnabled;
}

std::optional<PreferencesController::Values> PreferencesController::parse(const QJsonValue &reply)
{
    const auto settings = reply.toObject().value("settings").toObject();
    const auto playback = settings.value("playback").toObject();
    const auto autoplay = playback.value("autoplay");
    const auto syncHistory = playback.value("sync_history_to_youtube_music");
    const auto mpris = settings.value("mpris").toObject().value("enabled");
    const auto cacheEnabled = settings.value("cache").toObject().value("enabled");
    if (!autoplay.isBool() || !syncHistory.isBool() || !mpris.isBool() || !cacheEnabled.isBool())
        return std::nullopt;
    return Values{autoplay.toBool(), syncHistory.toBool(), mpris.toBool(), cacheEnabled.toBool()};
}

void PreferencesController::setConnection(bool connected, bool managed, const QString &instance)
{
    if (m_connected == connected && m_managed == managed && m_instance == instance)
        return;
    const bool sameSession = m_connected && connected && m_instance == instance;
    const bool showSavedMessage = sameSession && m_pendingRestart && m_message == savedMessage();
    m_connected = connected;
    m_managed = managed;
    m_instance = instance;
    if (sameSession) {
        if (showSavedMessage)
            m_message = savedMessage();
        emit changed();
        return;
    }

    ++m_generation;
    ++m_versionGeneration;
    m_loaded = false;
    m_cacheUsage.clear();
    m_backendVersion.clear();
    m_hasCachedFiles = false;
    if (m_state == Saving)
        m_checkSave = true;
    if (m_state == ClearingCache)
        m_cacheMessage = tr("O backend não confirmou a limpeza do cache.");
    if (m_state != Restarting || connected)
        m_state = Idle;
    if (connected)
        readBackendVersion();
    if (connected && (m_requestedSettings || m_checkSave || m_checkRestart))
        load();
    else
        emit changed();
}

void PreferencesController::readBackendVersion()
{
    if (!m_connected)
        return;
    const auto generation = ++m_versionGeneration;
    m_request("doctor", {}, [this, generation](const SocketClient::Reply &reply) {
        if (generation != m_versionGeneration)
            return;
        const auto report = reply.data.toObject().value("report").toString();
        static const QRegularExpression version(QStringLiteral("^Version:\\s*(\\S+)"),
                                                QRegularExpression::MultilineOption);
        const auto match = version.match(report);
        m_backendVersion = reply && match.hasMatch() ? match.captured(1) : QString{};
        emit changed();
    });
}

QString PreferencesController::savedMessage() const
{
    return m_managed ? tr("Preferências salvas. Reinicie o backend para aplicar.")
        : tr("Preferências salvas. As mudanças serão aplicadas na próxima vez que o serviço externo iniciar.");
}

void PreferencesController::load()
{
    m_requestedSettings = true;
    if (!m_connected || busy())
        return;
    m_state = Loading;
    m_message = m_checkRestart ? tr("Verificando preferências após o reinício…")
        : m_checkSave ? tr("Conferindo se as preferências foram salvas…") : tr("Carregando preferências…");
    const auto generation = ++m_generation;
    emit changed();
    m_request("config_get", {}, [this, generation](const SocketClient::Reply &reply) {
        if (generation != m_generation)
            return;
        const auto settings = reply ? parse(reply.data) : std::nullopt;
        m_loaded = settings.has_value();
        if (!settings) {
            m_message = tr("Não foi possível ler as preferências. Tente carregar novamente.");
            readCacheUsage();
            return;
        }
        m_values = *settings;
        if (std::exchange(m_checkRestart, false)) {
            if (!m_managed) {
                m_message = savedMessage();
            } else if (m_instance != m_restartFrom && m_values == m_expected) {
                m_pendingRestart = false;
                m_message = tr("Preferências aplicadas após o reinício.");
            } else {
                m_message = tr("Não foi possível confirmar as preferências após o reinício.");
            }
        } else if (std::exchange(m_checkSave, false)) {
            if (m_values == m_expected) {
                m_pendingRestart = true;
                m_message = savedMessage();
            } else {
                m_message = tr("O backend não confirmou todas as mudanças. Confira os valores antes de tentar novamente.");
            }
        } else {
            m_message = m_pendingRestart ? savedMessage() : QString{};
        }
        emit valuesChanged();
        readCacheUsage();
    });
}

void PreferencesController::save(bool autoplay, bool syncHistory, bool mpris, bool cacheEnabled)
{
    if (!m_connected || !m_loaded || busy())
        return;
    QJsonObject playback;
    QJsonObject settings;
    if (autoplay != m_values.autoplay)
        playback.insert("autoplay", autoplay);
    if (syncHistory != m_values.syncHistory)
        playback.insert("sync_history_to_youtube_music", syncHistory);
    if (!playback.isEmpty())
        settings.insert("playback", playback);
    if (mpris != m_values.mpris)
        settings.insert("mpris", QJsonObject{{"enabled", mpris}});
    if (cacheEnabled != m_values.cacheEnabled)
        settings.insert("cache", QJsonObject{{"enabled", cacheEnabled}});
    if (settings.isEmpty())
        return;

    m_expected = {autoplay, syncHistory, mpris, cacheEnabled};
    m_state = Saving;
    m_message = tr("Salvando preferências…");
    const auto generation = ++m_generation;
    emit changed();
    m_request("config_update", {{"settings", settings}}, [this, generation](const SocketClient::Reply &reply) {
        if (generation != m_generation)
            return;
        m_state = Idle;
        if (reply && reply.data.toObject().value("restart_required").toBool()) {
            m_values = m_expected;
            m_pendingRestart = true;
            m_message = savedMessage();
            emit valuesChanged();
        } else if (reply.failure == SocketClient::Reply::Backend) {
            m_message = tr("O backend recusou as preferências. Confira os valores e tente novamente.");
        } else {
            m_loaded = false;
            m_checkSave = true;
            load();
            return;
        }
        emit changed();
    });
}

void PreferencesController::refreshCacheUsage()
{
    if (!m_connected || busy())
        return;
    m_cacheMessage.clear();
    readCacheUsage();
}

void PreferencesController::readCacheUsage()
{
    m_state = ReadingCache;
    m_cacheUsage.clear();
    const auto generation = ++m_generation;
    emit changed();
    m_request("cache_status", {}, [this, generation](const SocketClient::Reply &reply) {
        if (generation != m_generation)
            return;
        m_state = Idle;
        const auto data = reply.data.toObject();
        const auto files = data.value("file_count").toInteger(-1);
        const auto bytes = data.value("total_bytes").toInteger(-1);
        m_hasCachedFiles = reply && files > 0 && bytes >= 0;
        m_cacheUsage = reply && files >= 0 && bytes >= 0
            ? QLocale().formattedDataSize(bytes) : QString{};
        emit changed();
    });
}

void PreferencesController::clearCache()
{
    if (!canClearCache())
        return;
    m_state = ClearingCache;
    m_cacheMessage = tr("Limpando o cache de áudio…");
    const auto generation = ++m_generation;
    emit changed();
    m_request("cache_clear", {{"confirm", true}}, [this, generation](const SocketClient::Reply &reply) {
        if (generation != m_generation)
            return;
        const auto removed = reply.data.toObject().value("removed_files").toInteger(-1);
        if (reply && removed >= 0)
            m_cacheMessage = removed == 0 ? tr("Nenhum arquivo foi removido.") : tr("Limpeza concluída.");
        else
            m_cacheMessage = tr("O backend não confirmou a limpeza do cache.");
        // Even an unsuccessful response may follow a partial cleanup.
        readCacheUsage();
    });
}

void PreferencesController::restartBackend()
{
    if (!m_connected || !m_managed || !m_pendingRestart || !m_loaded || busy())
        return;
    m_expected = m_values;
    m_restartFrom = m_instance;
    m_checkRestart = true;
    m_state = Restarting;
    m_message = tr("Reiniciando o backend…");
    emit changed();
    if (!m_restart()) {
        m_checkRestart = false;
        m_state = Idle;
        m_message = tr("Não foi possível iniciar o reinício. Aguarde a operação atual ou confira a conexão.");
        emit changed();
    }
}

void PreferencesController::restartFailed()
{
    if (m_state != Restarting)
        return;
    m_state = Idle;
    m_message = tr("As preferências foram salvas. Reconecte para confirmar o reinício.");
    emit changed();
}
