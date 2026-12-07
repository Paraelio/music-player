#include "PlayerController.h"
#include "BackendExtraction.h"
#include "Logging.h"

#include <QJsonDocument>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <signal.h>
#include <unistd.h>
#include <utility>

namespace {
constexpr int SnapshotTimeout = 5000;
constexpr int EventTimeout = 32000;
constexpr int BackendStartupTimeout = 15000;
constexpr int StableConnectionTime = 30000;
constexpr int MaxBackendStarts = 3;
constexpr int PageSize = 30;
constexpr qsizetype BatchSize = 60 * 1024;

QString videoId(const QJsonObject &item)
{
    return item.value("videoId").toString(item.value("video_id").toString()).trimmed();
}

QString itemName(const QJsonValue &value)
{
    return value.isObject() ? value.toObject().value("name").toString() : value.toString();
}

QString artists(const QJsonObject &item)
{
    QStringList names;
    for (const auto &entry : item.value("artists").toArray()) {
        const auto name = itemName(entry);
        if (!name.isEmpty())
            names.append(name);
    }
    return names.isEmpty() ? itemName(item.value("artist")) : names.join(", ");
}

QUrl thumbnail(const QJsonObject &item)
{
    auto url = Artwork::thumbnailUrl(item.value("thumbnail_url").toString());
    if (!url.isEmpty())
        return url;
    const auto thumbnails = item.value("thumbnails").toArray(item.value("thumbnail").toArray());
    int bestWidth = -1;
    for (const auto &entry : thumbnails) {
        const auto image = entry.toObject();
        const auto candidate = Artwork::thumbnailUrl(image.value("url").toString());
        const int width = image.value("width").toInt();
        if (!candidate.isEmpty() && width >= bestWidth) {
            bestWidth = width;
            url = candidate;
        }
    }
    return url;
}

QString kindForCategory(const QString &category)
{
    if (category == "albums")
        return "album";
    if (category == "artists")
        return "artist";
    if (category == "playlists")
        return "playlist";
    return {};
}

QVariantMap displayItem(const QJsonObject &item, const QString &hint = {})
{
    const auto id = videoId(item);
    QString kind = item.value("resultType").toString(hint);
    if (!id.isEmpty())
        kind = "track";
    else if (item.value("albumId").isString())
        kind = "album";
    else if (item.value("playlistId").isString() && kind != "album")
        kind = "playlist";
    else if (kind.isEmpty() && item.value("artist").isString() && item.value("browseId").isString())
        kind = "artist";

    QString browseId;
    if (kind == "album")
        browseId = item.value("browseId").toString(item.value("albumId").toString());
    if (kind == "artist")
        browseId = item.value("browseId").toString(item.value("channelId").toString());
    if (kind == "playlist")
        browseId = item.value("playlistId").toString(item.value("browseId").toString());

    const QString title = item.value("title").toString(item.value("name").toString(
        kind == "artist" ? item.value("artist").toString() : QString()));
    QString subtitle = artists(item);
    if (kind == "artist" && subtitle == title)
        subtitle.clear();
    if (subtitle.isEmpty())
        subtitle = item.value("author").toString(item.value("year").toVariant().toString());
    const auto time = item.value("duration");
    const QVariant duration = time.isUndefined()
        ? item.value("duration_seconds").toVariant() : time.toVariant();
    return {{"title", title}, {"subtitle", subtitle}, {"videoId", id},
            {"setVideoId", item.value("setVideoId").toString()},
            {"kind", kind}, {"offline", id.startsWith("local:")}, {"browseId", browseId}, {"duration", duration},
            {"owned", kind == "playlist" && item.value("owned").toBool()},
            {"thumbnail", thumbnail(item)}, {"rating", item.value("likeStatus").toString()}};
}

QVariantList homeItems(const QJsonArray &shelves, const QString &untitledShelf)
{
    QVariantList items;
    for (const auto &entry : shelves) {
        const auto shelf = entry.toObject();
        const auto title = shelf.value("title").toString().trimmed();
        for (const auto &content : shelf.value("contents").toArray()) {
            const auto raw = content.toObject();
            const auto browseId = raw.value("browseId").toString();
            QString hint;
            if (browseId.startsWith("MPREb"))
                hint = "album";
            else if (browseId.startsWith("UC"))
                hint = "artist";
            else if (browseId.startsWith("VL"))
                hint = "playlist";
            auto item = displayItem(raw, hint);
            const auto kind = item.value("kind").toString();
            const bool canBrowse = (kind == "album" || kind == "artist" || kind == "playlist")
                && !item.value("browseId").toString().isEmpty();
            if (canBrowse || !item.value("videoId").toString().isEmpty()) {
                item.insert("homeSection", title.isEmpty() ? untitledShelf : title);
                items.append(std::move(item));
            }
        }
    }
    return items;
}

QStringList categories(const QString &section)
{
    if (section == "library")
        return {"songs", "albums", "artists", "playlists"};
    if (section == "search")
        return {"", "songs", "videos", "albums", "artists", "playlists"};
    return {""};
}

}

PlayerController::PlayerController(const QString &socketPath, const QString &backendPath, QObject *parent)
    : QObject(parent), m_client(socketPath),
      m_account([this](const QString &command, const QJsonObject &args, SocketClient::Callback callback) {
          m_client.request(command, args, std::move(callback));
      }),
      m_playlists([this](const QString &command, const QJsonObject &args, SocketClient::Callback callback) {
          m_client.request(command, args, std::move(callback));
      }),
      m_preferences([this](const QString &command, const QJsonObject &args, SocketClient::Callback callback) {
          if (command == "cache_status")
              m_client.request(command, args, std::move(callback), SnapshotTimeout);
          else
              m_client.request(command, args, std::move(callback));
      }, [this] { return restartManagedBackend(); }),
      m_downloads([this](const QString &command, const QJsonObject &args, SocketClient::Callback callback) {
          m_client.request(command, args, std::move(callback), 15000);
      }),
      m_lyrics([this](const QJsonObject &args, SocketClient::Callback callback) {
          m_client.request("lyrics", args, std::move(callback), 15000);
      }),
      m_artwork(), m_backendPath(backendPath)
{
    connect(&m_account, &AccountController::changed, this, &PlayerController::accountChanged);
    connect(&m_account, &AccountController::changed, this, [this] {
        m_playlists.setAvailable(m_connected && m_account.configured());
    });
    connect(&m_account, &AccountController::sessionChanged, &m_playlists, &PlaylistController::reset);
    connect(&m_account, &AccountController::sessionChanged, this, &PlayerController::reloadAccountViews);
    connect(&m_playlists, &PlaylistController::libraryRefreshed, this, &PlayerController::applyPlaylistLibrary);
    connect(&m_playlists, &PlaylistController::playlistRefreshed, this,
            [this](const QString &id, const QJsonObject &playlist) {
        if (m_collectionType != "playlist" || m_collectionId != id)
            return;
        ++m_browseRequest;
        m_loading = false;
        m_browserError.clear();
        applyCollection("playlist", id, playlist);
    });
    connect(&m_lyrics, &LyricsController::refreshRequested, this, [this] {
        if (m_connected && !m_snapshots && !m_shuttingDown)
            refreshSnapshots(false);
    });
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, &PlayerController::poll);
    m_backendStartup.setSingleShot(true);
    connect(&m_backendStartup, &QTimer::timeout, this, &PlayerController::killBackend);
    m_backendStop.setSingleShot(true);
    m_backendStop.setTimerType(Qt::PreciseTimer);
    connect(&m_backendStop, &QTimer::timeout, this, &PlayerController::killBackend);
    connect(&m_artwork, &Artwork::changed, this, &PlayerController::artworkChanged);

    // The one-file backend runs under a bootloader. Isolate both processes for forced shutdown.
    m_backend.setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession);
    connect(&m_backend, &QProcess::readyReadStandardOutput, this, [this] {
        Logging::writeProcessOutput(Logging::Component::Backend, m_backend.readAllStandardOutput());
    });
    connect(&m_backend, &QProcess::readyReadStandardError, this, [this] {
        const auto output = m_backend.readAllStandardError();
        m_backendDiagnostic = (m_backendDiagnostic + output).right(4096);
        Logging::writeProcessOutput(Logging::Component::Backend, output, Logging::Level::Warning);
    });
    connect(&m_backend, &QProcess::started, this, [this] {
        Logging::write(Logging::Level::Info, Logging::Component::Backend,
                       QStringLiteral("managed backend started (pid %1)").arg(m_backend.processId()));
        if (m_shuttingDown)
            m_backend.terminate();
    });
    connect(&m_backend, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        Logging::write(Logging::Level::Critical, Logging::Component::Backend,
                       QStringLiteral("managed backend failed to start: %1").arg(m_backend.errorString()));
        m_backendStartup.stop();
        if (m_shuttingDown)
            emit shutdownFinished();
        else
            reconnect(tr("Falha ao iniciar o paraelio-backend incluído."));
    });
    connect(&m_backend, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus status) {
        m_backendStartup.stop();
        m_backendStop.stop();
        const bool restart = std::exchange(m_restartingBackend, false);
        const auto diagnostic = std::exchange(m_backendDiagnostic, {}) + m_backend.readAllStandardError();
        Logging::write(m_shuttingDown ? Logging::Level::Info : Logging::Level::Warning,
                       Logging::Component::Backend,
                       QStringLiteral("managed backend finished: exit=%1 status=%2%3")
                           .arg(exitCode)
                           .arg(status == QProcess::NormalExit ? QStringLiteral("normal")
                                                              : QStringLiteral("crashed"),
                                diagnostic.trimmed().isEmpty()
                                    ? QString() : QStringLiteral(" diagnostic=%1").arg(QString::fromUtf8(diagnostic))));
        if (m_shuttingDown)
            emit shutdownFinished();
        else if (restart) {
            m_retry.stop();
            poll();
        } else if (status == QProcess::NormalExit && exitCode != 0 && backendExtractionFailed(diagnostic)) {
            reconnect(tr("O cache para extrair o paraelio-backend está indisponível ou sem espaço."), true);
        } else if (!m_retryRequired)
            reconnect(tr("O paraelio-backend incluído foi encerrado. Reconectando…"));
    });
}

void PlayerController::start()
{
    if (m_started)
        return;
    m_started = true;
    Logging::write(Logging::Level::Info, Logging::Component::Application, QStringLiteral("connecting to backend"));
    poll();
}

void PlayerController::retryConnection()
{
    if (!m_retryRequired || m_shuttingDown)
        return;
    Logging::write(Logging::Level::Info, Logging::Component::Backend, QStringLiteral("retrying backend connection"));
    m_backendStarts = 0;
    m_backoffMs = InitialBackoff;
    m_retryRequired = false;
    m_connectionError.clear();
    emit connectionChanged();
    poll();
}

void PlayerController::shutdown()
{
    if (m_shuttingDown)
        return;
    m_shuttingDown = true;
    ++m_epoch;
    m_retry.stop();
    m_backendStartup.stop();
    Logging::write(Logging::Level::Info, Logging::Component::Application, QStringLiteral("shutting down"));
    if (m_backend.state() == QProcess::NotRunning) {
        emit shutdownFinished();
        return;
    }

    stopManagedBackend();
}

void PlayerController::stopManagedBackend()
{
    m_backendStop.start(10000);
    if (m_backend.state() == QProcess::Running)
        m_backend.terminate();
}

bool PlayerController::restartManagedBackend()
{
    if (!m_connected || !m_managedConnection || m_shuttingDown || m_busy
        || m_backend.state() != QProcess::Running)
        return false;
    m_restartingBackend = true;
    m_backendStarts = 0;
    m_backoffMs = InitialBackoff;
    Logging::write(Logging::Level::Info, Logging::Component::Backend, QStringLiteral("restarting managed backend"));
    reconnect(tr("Reiniciando o paraelio-backend incluído…"));
    stopManagedBackend();
    return true;
}

void PlayerController::killBackend()
{
    const auto pid = static_cast<pid_t>(m_backend.processId());
    Logging::write(Logging::Level::Warning, Logging::Component::Backend,
                   QStringLiteral("killing managed backend process group %1").arg(pid));
    if (pid > 0 && ::kill(-pid, SIGKILL) != 0)
        m_backend.kill();
}

void PlayerController::incompatibleBackend()
{
    Logging::write(Logging::Level::Critical, Logging::Component::Backend,
                   QStringLiteral("backend replied with an incompatible protocol"));
    if (m_backend.state() == QProcess::NotRunning)
        m_externalBackend = true;
    m_backendStartup.stop();
    reconnect(tr("Resposta incompatível. Atualize o paraelio-backend ou selecione um socket compatível e tente novamente."),
              true);
}

void PlayerController::poll()
{
    if (m_shuttingDown || m_restartingBackend || m_retryRequired || m_polling || m_snapshots || m_retry.isActive())
        return;
    m_polling = true;
    const bool initial = m_instance.isEmpty();
    const QJsonObject args = initial ? QJsonObject{{"timeout", 0}}
        : QJsonObject{{"instance", m_instance}, {"after", m_revision}, {"timeout", 25}};
    m_client.request("events", args, [this, epoch = m_epoch](const SocketClient::Reply &reply) {
        if (epoch != m_epoch)
            return;
        m_polling = false;
        if (!reply) {
            using Reply = SocketClient::Reply;
            if (reply.failure == Reply::Protocol || reply.failure == Reply::Backend) {
                incompatibleBackend();
            } else if (reply.failure == Reply::Unavailable && !m_backendPath.isEmpty()
                       && !m_externalBackend && m_backend.state() == QProcess::NotRunning) {
                if (m_backendStarts >= MaxBackendStarts) {
                    Logging::write(Logging::Level::Critical, Logging::Component::Backend,
                                   QStringLiteral("managed backend did not become available after %1 starts")
                                       .arg(MaxBackendStarts));
                    reconnect(tr("O paraelio-backend incluído não ficou disponível após várias tentativas."), true);
                } else {
                    auto environment = QProcessEnvironment::systemEnvironment();
                    if (!setBackendExtractionEnvironment(environment)) {
                        Logging::write(Logging::Level::Critical, Logging::Component::Backend,
                                       QStringLiteral("backend extraction cache is unavailable"));
                        reconnect(tr("O cache para extrair o paraelio-backend está indisponível ou sem espaço."), true);
                        return;
                    }
                    m_backend.setProcessEnvironment(environment);
                    Logging::write(Logging::Level::Info, Logging::Component::Backend,
                                   QStringLiteral("starting managed backend: %1").arg(m_backendPath));
                    reconnect(tr("Iniciando o paraelio-backend incluído…"));
                    ++m_backendStarts;
                    m_backendStartup.start(BackendStartupTimeout);
                    m_backend.start(m_backendPath, {"serve"});
                }
            } else {
                reconnect(reply.error);
            }
            return;
        }
        const auto event = reply.data.toObject();
        const auto instance = event.value("instance").toString();
        const auto revision = event.value("revision").toInteger(-1);
        if (instance.isEmpty() || revision < 0) {
            incompatibleBackend();
            return;
        }
        // PyInstaller may serve from a child of the process started by Qt.
        const auto peerGroup = reply.peerPid > 0 ? ::getpgid(static_cast<pid_t>(reply.peerPid)) : -1;
        const auto ownedGroup = m_backend.processId();
        m_managedConnection = peerGroup > 0 && peerGroup == ownedGroup;
        if (m_backend.state() == QProcess::NotRunning || (peerGroup > 0 && !m_managedConnection))
            m_externalBackend = true;

        const bool newInstance = instance != m_instance;
        if (newInstance) {
            if (m_connected) {
                reconnect(tr("O backend foi reiniciado."));
                return;
            }
            clearQueueSnapshot();
        }
        if (m_connected)
            m_preferences.setConnection(true, m_managedConnection, m_instance);
        if (newInstance || revision != m_revision) {
            m_instance = instance;
            m_revision = revision;
            m_downloads.refresh();
            refreshSnapshots(newInstance || m_queueVisible);
        } else {
            poll();
        }
    }, initial ? SnapshotTimeout : EventTimeout);
}

void PlayerController::refreshSnapshots(bool queue)
{
    if (m_instance.isEmpty())
        return;
    if (m_snapshots) {
        m_refreshPending = true;
        m_forceQueue = m_forceQueue || queue;
        return;
    }

    m_snapshots = queue ? 2 : 1;
    m_client.request("status", {}, [this, epoch = m_epoch](const SocketClient::Reply &reply) {
        if (epoch != m_epoch)
            return;
        const auto status = reply.data.toObject();
        if (!reply && (reply.failure == SocketClient::Reply::Transport
                       || reply.failure == SocketClient::Reply::Unavailable)) {
            reconnect(reply.error);
            return;
        }
        if (!status.value("is_playing").isBool() || status.value("queue_length").toInteger(-1) < 0) {
            incompatibleBackend();
            return;
        }
        applyStatus(status);
        snapshotReady();
    }, SnapshotTimeout);
    if (queue && m_snapshots) {
        m_client.request("queue", {}, [this, epoch = m_epoch](const SocketClient::Reply &reply) {
            if (epoch != m_epoch)
                return;
            const auto queue = reply.data.toObject();
            const auto instance = queue.value("instance").toString();
            if (!reply && (reply.failure == SocketClient::Reply::Transport
                           || reply.failure == SocketClient::Reply::Unavailable)) {
                reconnect(reply.error);
                return;
            }
            if (!instance.isEmpty() && instance != m_instance) {
                reconnect(tr("O backend foi reiniciado."));
                return;
            }
            if (!applyQueue(queue)) {
                incompatibleBackend();
                return;
            }
            snapshotReady();
        }, SnapshotTimeout);
    }
}

void PlayerController::snapshotReady()
{
    if (--m_snapshots)
        return;
    if (!m_connected) {
        m_connected = true;
        m_connectedSince.start();
        m_backendStartup.stop();
        m_preferences.setConnection(true, m_managedConnection, m_instance);
        m_connectionError.clear();
        m_backoffMs = InitialBackoff;
        emit connectionChanged();
        m_account.setConnected(true);
        m_downloads.setConnected(true);
        if (m_section != "now")
            refreshBrowser();
    }
    if (m_refreshPending) {
        const bool queue = m_forceQueue;
        m_refreshPending = m_forceQueue = false;
        refreshSnapshots(queue);
    } else {
        poll();
    }
}

void PlayerController::reconnect(const QString &error, bool retryRequired)
{
    if (m_connectedSince.isValid() && m_connectedSince.hasExpired(StableConnectionTime))
        m_backendStarts = 0;
    m_connectedSince.invalidate();
    ++m_epoch;
    m_retry.stop();
    m_polling = m_connected = false;
    m_managedConnection = false;
    m_preferences.setConnection(false);
    if (retryRequired)
        m_preferences.restartFailed();
    m_instance.clear();
    m_revision = -1;
    m_snapshots = 0;
    m_refreshPending = m_forceQueue = false;
    m_connectionError = error;
    m_retryRequired = retryRequired;
    Logging::write(retryRequired ? Logging::Level::Warning : Logging::Level::Info,
                   Logging::Component::Backend,
                   retryRequired ? QStringLiteral("connection requires attention: %1").arg(error)
                                 : QStringLiteral("reconnecting: %1").arg(error));
    if (m_busy)
        emit notice(tr("Confira a reprodução e a fila após reconectar, antes de repetir a ação."));
    setBusy(false);
    m_batches.clear();
    clearQueueSnapshot();
    applyStatus({});
    if (m_loading) {
        m_loading = false;
        m_browserError.clear();
        emit browserChanged();
    }
    m_account.setConnected(false);
    m_downloads.setConnected(false);
    emit connectionChanged();
    if (!m_retryRequired) {
        m_retry.start(m_backoffMs);
        m_backoffMs = std::min(m_backoffMs * 2, 5000);
    }
}

void PlayerController::applyStatus(const QJsonObject &status)
{
    m_lyrics.updateStatus(status);
    if (m_status == status)
        return;
    const auto oldTrack = m_status.value("track");
    const auto newTrack = status.value("track");
    m_status = status;
    if (newTrack != oldTrack) {
        m_track = newTrack.isObject() ? displayItem(newTrack.toObject()) : QVariantMap();
        m_artwork.load(m_track.value("thumbnail").toUrl());
        emit trackChanged();
    }
    emit statusChanged();
}

void PlayerController::clearQueueSnapshot()
{
    if (m_queueSnapshot.isEmpty())
        return;
    m_queueSnapshot = {};
    m_entryIds = {};
    m_queue.clear();
    m_currentIndex = -1;
    emit queueChanged();
}

bool PlayerController::applyQueue(const QJsonObject &queue)
{
    const auto tracks = queue.value("tracks");
    const auto ids = queue.value("entry_ids");
    const auto instance = queue.value("instance").toString();
    if (instance != m_instance || !tracks.isArray() || !ids.isArray()
        || tracks.toArray().size() != ids.toArray().size()) {
        return false;
    }
    if (queue == m_queueSnapshot)
        return true;

    if (tracks != m_queueSnapshot.value("tracks") || ids != m_queueSnapshot.value("entry_ids")) {
        m_queue.clear();
        m_entryIds = ids.toArray();
        const auto entries = tracks.toArray();
        for (qsizetype index = 0; index < entries.size(); ++index) {
            auto row = displayItem(entries.at(index).toObject());
            row.insert("entryId", m_entryIds.at(index).toInteger(-1));
            row.insert("instance", instance);
            m_queue.append(row);
        }
    }
    m_currentIndex = queue.value("current_index").toInt(-1);
    m_queueSnapshot = queue;
    emit queueChanged();
    return true;
}

void PlayerController::reloadAccountViews()
{
    ++m_browseRequest;
    clearCollection();
    m_items.clear();
    m_loading = m_hasMore = false;
    m_browserError.clear();
    if (m_connected && (m_account.configured() || m_section == "history"))
        fetchBrowser();
    else
        emit browserChanged();
}

void PlayerController::applyPlaylistLibrary(const QJsonArray &playlists)
{
    if (m_section != "library" || m_category != "playlists")
        return;
    m_items.clear();
    for (const auto &entry : playlists)
        m_items.append(displayItem(entry.toObject(), "playlist"));
    m_hasMore = false;
    if (m_collection.isEmpty()) {
        ++m_browseRequest;
        m_loading = false;
        m_browserError.clear();
    }
    emit browserChanged();
}

void PlayerController::setBusy(bool busy)
{
    if (m_busy != busy) {
        m_busy = busy;
        emit busyChanged();
    }
}

bool PlayerController::allowMutation() const
{
    return m_connected && !m_busy;
}

void PlayerController::submit(const QString &command, const QJsonObject &args, const QString &success)
{
    if (!allowMutation())
        return;
    setBusy(true);
    m_client.request(command, args, [this, epoch = m_epoch, success](const SocketClient::Reply &reply) {
        if (epoch == m_epoch)
            finishMutation(reply, success);
    });
}

void PlayerController::finishMutation(const SocketClient::Reply &reply, const QString &success)
{
    if (reply.failure == SocketClient::Reply::Protocol) {
        incompatibleBackend();
        return;
    }
    if (reply.failure == SocketClient::Reply::Transport || reply.failure == SocketClient::Reply::Unavailable) {
        // Keep mutations disabled until a new status and queue have been fetched.
        reconnect(reply.error);
        return;
    }
    setBusy(false);
    if (!reply) {
        emit notice(reply.error);
        emit statusChanged();
    } else if (!success.isEmpty()) {
        emit notice(success);
    }
    refreshSnapshots(m_queueVisible);
}

void PlayerController::togglePlayback() { submit(playing() ? "pause" : "play"); }
void PlayerController::previous() { submit("prev"); }
void PlayerController::next() { submit("next"); }
void PlayerController::stop() { submit("stop"); }

void PlayerController::seek(double seconds)
{
    if (std::isfinite(seconds) && duration() > 0)
        submit("seek", {{"offset", QString::number(qRound64(std::clamp(seconds, 0.0, duration())))}});
}

void PlayerController::setVolume(int value) { submit("volume", {{"volume", std::clamp(value, 0, 100)}}); }
void PlayerController::toggleShuffle() { submit("shuffle", {{"enabled", !shuffle()}}); }

void PlayerController::cycleRepeat()
{
    const auto mode = repeat();
    submit("repeat", {{"mode", mode == "off" ? "all" : mode == "all" ? "one" : "off"}});
}

void PlayerController::rate(const QString &rating)
{
    if (rating == "like" || rating == "dislike" || rating == "unlike") {
        submit(rating, {}, rating == "like" ? tr("Faixa marcada com gostei.")
              : rating == "dislike" ? tr("Faixa marcada com não gostei.") : tr("Avaliação removida."));
    }
}

void PlayerController::playTrack(const QString &id)
{
    if (id.startsWith("local:"))
        submit("download_play", {{"id", id.mid(6)}});
    else if (!id.trimmed().isEmpty())
        submit("play", {{"video_id", id}});
}

void PlayerController::addTrack(const QString &id)
{
    if (!id.trimmed().isEmpty())
        submit("queue_add", {{"video_id", id}}, tr("Faixa adicionada à fila."));
}

void PlayerController::startRadio(const QString &id)
{
    if (!allowMutation() || id.trimmed().isEmpty())
        return;

    setBusy(true);
    m_client.request("radio", {{"video_id", id}}, [this, epoch = m_epoch](const SocketClient::Reply &reply) {
        if (epoch != m_epoch)
            return;
        if (!reply) {
            finishMutation(reply);
            return;
        }
        if (!reply.data.isArray()) {
            finishMutation({SocketClient::Reply::Backend, {}, tr("O backend retornou um rádio inválido.")});
            return;
        }
        const auto tracks = reply.data.toArray();
        if (tracks.isEmpty()) {
            finishMutation({}, tr("O rádio não retornou faixas."));
            return;
        }
        enqueueTracks(tracks, true);
    });
}

void PlayerController::setQueueVisible(bool visible)
{
    m_queueVisible = visible;
    if (visible)
        refreshSnapshots(true);
}

bool PlayerController::validQueueEntry(qint64 entryId, const QString &instance) const
{
    return !instance.isEmpty() && instance == m_instance && m_entryIds.contains(QJsonValue(entryId));
}

void PlayerController::playQueue(qint64 entryId, const QString &instance)
{
    if (validQueueEntry(entryId, instance))
        submit("play_index", {{"entry_id", entryId}, {"instance", instance}});
}

void PlayerController::removeQueue(qint64 entryId, const QString &instance)
{
    if (validQueueEntry(entryId, instance))
        submit("queue_remove", {{"entry_id", entryId}, {"instance", instance}});
}

void PlayerController::moveQueue(int from, int to, qint64 entryId, const QString &instance)
{
    if (instance == m_instance && !instance.isEmpty() && from >= 0 && to >= 0
        && from < m_entryIds.size() && to < m_entryIds.size()
        && m_entryIds.at(from).toInteger(-1) == entryId) {
        submit("queue_move", {{"from_index", from}, {"to_index", to}, {"from_entry_id", entryId},
                              {"to_entry_id", m_entryIds.at(to)}, {"instance", instance}});
    }
}

void PlayerController::clearQueue() { submit("queue_clear"); }

void PlayerController::openSection(const QString &section)
{
    if (section == m_section || (section != "now" && section != "home"
        && section != "search" && section != "library" && section != "history")) {
        return;
    }
    m_section = section;
    m_category = section == "library" ? "songs" : "";
    m_limit = PageSize;
    m_items.clear();
    clearCollection();
    fetchBrowser();
    if (section == "library" && m_connected)
        m_account.refresh();
}

void PlayerController::setCategory(const QString &category)
{
    if (category == m_category || !categories(m_section).contains(category))
        return;
    m_category = category;
    m_limit = PageSize;
    m_items.clear();
    clearCollection();
    fetchBrowser();
}

void PlayerController::search(const QString &text)
{
    if (m_section != "search")
        return;
    m_query = text.trimmed();
    m_limit = PageSize;
    m_items.clear();
    clearCollection();
    fetchBrowser();
}

void PlayerController::loadMore()
{
    if (hasMore() && m_connected && !m_loading) {
        m_limit += PageSize;
        fetchBrowser();
    }
}

void PlayerController::refreshBrowser()
{
    if (!m_collectionId.isEmpty())
        openCollection(m_collectionType, m_collectionId);
    else
        fetchBrowser();
    m_account.refresh();
}

void PlayerController::fetchBrowser()
{
    const auto request = ++m_browseRequest;
    m_browserError.clear();
    m_hasMore = false;
    QString command;
    QJsonObject args{{"limit", m_limit}};
    if (m_section == "home") {
        command = "home";
        args = {};
        m_items.clear();
    } else if (m_section == "search" && !m_query.isEmpty()) {
        command = "search";
        args.insert("query", m_query);
        if (!m_category.isEmpty())
            args.insert("filter", m_category);
    } else if (m_section == "library") {
        command = "library_" + m_category;
    } else if (m_section == "history") {
        command = "history";
    }
    m_loading = m_connected && !command.isEmpty();
    emit browserChanged();
    if (!m_loading)
        return;

    m_client.request(command, args, [this, request, epoch = m_epoch](const SocketClient::Reply &reply) {
        if (request != m_browseRequest || epoch != m_epoch)
            return;
        m_loading = false;
        if (!reply || !reply.data.isArray()) {
            m_browserError = reply ? tr("O backend retornou uma lista inválida.") : reply.error;
        } else if (m_section == "home") {
            m_items = homeItems(reply.data.toArray(), tr("Recomendações"));
        } else {
            const auto results = reply.data.toArray();
            const auto hint = kindForCategory(m_category);
            m_items.clear();
            for (const auto &entry : results) {
                if (entry.isObject())
                    m_items.append(displayItem(entry.toObject(), hint));
            }
            m_hasMore = results.size() >= m_limit;
        }
        emit browserChanged();
    });
}

void PlayerController::openCollection(const QString &type, const QString &id)
{
    if (!m_connected || id.trimmed().isEmpty() || (type != "album" && type != "artist" && type != "playlist"))
        return;

    const auto request = ++m_browseRequest;
    m_browserError.clear();
    m_loading = true;
    emit browserChanged();

    QJsonObject args{{"id", id}};
    if (type == "playlist")
        args.insert("limit", QJsonValue::Null);

    m_client.request(type, args, [this, type, id, request, epoch = m_epoch](const SocketClient::Reply &reply) {
        if (request != m_browseRequest || epoch != m_epoch)
            return;
        m_loading = false;
        if (!reply || !reply.data.isObject()) {
            m_browserError = reply ? tr("O backend retornou detalhes inválidos.") : reply.error;
            emit browserChanged();
            return;
        }

        applyCollection(type, id, reply.data.toObject());
    });
}

void PlayerController::applyCollection(const QString &type, const QString &id, const QJsonObject &result)
{
    m_collectionType = type;
    m_collectionId = id;
    m_collection = displayItem(result, type);
    if (type == "playlist")
        m_collection.insert("browseId", id);
    m_collectionItems.clear();
    m_collectionTracks = {};
    const auto tracks = type == "artist" ? result.value("songs").toObject().value("results").toArray()
                                          : result.value("tracks").toArray();
    for (const auto &entry : tracks) {
        const auto track = entry.toObject();
        if (track.isEmpty())
            continue;
        m_collectionItems.append(displayItem(track));
        if (!videoId(track).isEmpty())
            m_collectionTracks.append(track);
    }
    if (type == "artist") {
        // Album and single links can open their own collection.
        for (const auto &key : {"albums", "singles"}) {
            for (const auto &entry : result.value(key).toObject().value("results").toArray())
                m_collectionItems.append(displayItem(entry.toObject(), "album"));
        }
    }
    emit browserChanged();
}

void PlayerController::removePlaylistTrack(const QString &playlistId, const QVariantMap &track)
{
    const auto occurrence = track.value("setVideoId");
    const auto video = track.value("videoId");
    if (!m_connected || m_loading || m_collectionType != "playlist" || m_collectionId != playlistId
        || occurrence.toString().isEmpty() || video.toString().isEmpty()) {
        return;
    }
    for (const auto &entry : m_collectionItems) {
        const auto current = entry.toMap();
        if (current.value("setVideoId") == occurrence && current.value("videoId") == video) {
            m_playlists.removeTrack(m_collection, current);
            return;
        }
    }
}

void PlayerController::clearCollection()
{
    m_collection.clear();
    m_collectionItems.clear();
    m_collectionTracks = {};
    m_collectionType.clear();
    m_collectionId.clear();
}

void PlayerController::closeCollection()
{
    if (m_collection.isEmpty())
        return;
    ++m_browseRequest;
    clearCollection();
    m_loading = false;
    m_browserError.clear();
    emit browserChanged();
}

void PlayerController::enqueueCollection(bool play)
{
    if (!allowMutation() || m_collectionTracks.isEmpty())
        return;
    enqueueTracks(m_collectionTracks, play);
}

void PlayerController::enqueueTracks(const QJsonArray &tracks, bool play)
{
    m_batches.clear();
    QJsonArray batch;
    qsizetype bytes = 0;
    for (const auto &entry : tracks) {
        const auto track = entry.toObject();
        if (videoId(track).isEmpty()) {
            m_batches.clear();
            finishMutation({SocketClient::Reply::Backend, {}, tr("Uma faixa da fila está sem identificador.")});
            return;
        }
        const auto size = QJsonDocument(track).toJson(QJsonDocument::Compact).size() + 1;
        if (size > BatchSize) {
            m_batches.clear();
            finishMutation({SocketClient::Reply::Backend, {},
                            tr("Uma faixa contém metadados grandes demais para a fila.")});
            return;
        }
        if (bytes + size > BatchSize) {
            m_batches.append(batch);
            batch = {};
            bytes = 0;
        }
        batch.append(track);
        bytes += size;
    }
    m_batches.append(batch);
    setBusy(true);
    submitBatch(0, play);
}

void PlayerController::submitBatch(qsizetype index, bool play)
{
    const bool complete = index == m_batches.size();
    if (complete && !play) {
        m_batches.clear();
        finishMutation({}, tr("Faixas adicionadas à fila."));
        return;
    }
    const QString command = complete ? "play" : play && index == 0 ? "queue_set" : "queue_extend";
    const QJsonObject args = complete ? QJsonObject() : QJsonObject{{"tracks", m_batches.at(index)}};
    m_client.request(command, args, [this, epoch = m_epoch, index, play, complete](SocketClient::Reply reply) {
        if (epoch != m_epoch)
            return;
        if (!reply || complete) {
            if (!reply && index > 0)
                reply.error = tr("A fila já foi alterada. %1").arg(reply.error);
            m_batches.clear();
            finishMutation(reply);
        } else {
            submitBatch(index + 1, play);
        }
    });
}
