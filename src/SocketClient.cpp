#include "SocketClient.h"

#include <QDir>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QTimer>
#include <sys/socket.h>
#include <utility>

namespace {
constexpr qsizetype MaxRequest = 64 * 1024;
constexpr qsizetype MaxResponse = 32 * 1024 * 1024;

class Request final : public QObject
{
public:
    Request(const QString &path, QByteArray payload, SocketClient::Callback callback,
            int timeoutMs, bool identifyPeer, QObject *parent)
        : QObject(parent), m_callback(std::move(callback))
    {
        using Reply = SocketClient::Reply;
        m_timer.setSingleShot(true);
        connect(&m_timer, &QTimer::timeout, this, [this] {
            finish({Reply::Transport, {}, tr("O backend excedeu o tempo de resposta.")});
        });
        m_socket.setReadBufferSize(MaxResponse + 1);
        connect(&m_socket, &QLocalSocket::connected, this,
                [this, payload = std::move(payload), identifyPeer] {
            if (identifyPeer) {
                struct ucred peer{};
                socklen_t size = sizeof(peer);
                if (::getsockopt(m_socket.socketDescriptor(), SOL_SOCKET, SO_PEERCRED, &peer, &size) == 0)
                    m_peerPid = peer.pid;
            }
            if (m_socket.write(payload) != payload.size())
                finish({Reply::Transport, {}, m_socket.errorString()});
        });
        connect(&m_socket, &QLocalSocket::readyRead, this, &Request::readResponse);
        connect(&m_socket, &QLocalSocket::errorOccurred, this,
                [this](QLocalSocket::LocalSocketError error) {
            if (error == QLocalSocket::PeerClosedError) {
                readResponse();
                if (m_callback)
                    finish({Reply::Transport, {}, tr("A conexão foi encerrada antes da resposta completa.")});
            } else if (error == QLocalSocket::ServerNotFoundError
                       || error == QLocalSocket::ConnectionRefusedError) {
                finish({Reply::Unavailable, {}, tr("O socket do backend está indisponível.")});
            } else {
                finish({Reply::Transport, {}, m_socket.errorString()});
            }
        });
        connect(&m_socket, &QLocalSocket::disconnected, this, [this] {
            readResponse();
            if (m_callback)
                finish({Reply::Transport, {}, tr("A conexão foi encerrada antes da resposta completa.")});
        });

        m_timer.start(timeoutMs);
        m_socket.connectToServer(path);
    }

    ~Request() override
    {
        m_socket.disconnect(this);
        m_socket.abort();
    }

private:
    void readResponse()
    {
        if (!m_callback)
            return;
        using Reply = SocketClient::Reply;
        const auto previousSize = m_response.size();
        m_response += m_socket.readAll();
        const auto end = m_response.indexOf('\n', previousSize);
        if ((end < 0 && m_response.size() >= MaxResponse) || end >= MaxResponse) {
            finish({Reply::Protocol, {}, tr("A resposta do backend excede o limite de tamanho.")});
            return;
        }
        if (end < 0)
            return;

        const auto response = QJsonDocument::fromJson(m_response.left(end)).object();
        if (!response.value("ok").isBool()) {
            finish({Reply::Protocol, {}, tr("O backend retornou uma resposta inválida.")});
        } else if (!response.value("ok").toBool()) {
            const auto error = response.value("error").toString();
            if (error.isEmpty()) {
                finish({Reply::Protocol, {}, tr("O backend retornou um erro inválido.")});
            } else {
                const auto code = response.value("code").toString();
                finish({Reply::Backend, {}, error, code});
            }
        } else {
            finish({Reply::None, response.value("data"), {}});
        }
    }

    void finish(SocketClient::Reply reply)
    {
        if (!m_callback)
            return;
        auto callback = std::exchange(m_callback, {});
        m_timer.stop();
        m_socket.abort();
        deleteLater();
        reply.peerPid = m_peerPid;
        callback(std::move(reply));
    }

    QLocalSocket m_socket;
    QTimer m_timer;
    QByteArray m_response;
    qint64 m_peerPid = 0;
    SocketClient::Callback m_callback;
};
}

SocketClient::SocketClient(const QString &socketPath, QObject *parent)
    : QObject(parent), m_socketPath(socketPath)
{
}

void SocketClient::request(const QString &command, const QJsonObject &args,
                           Callback callback, int timeoutMs)
{
    auto payload = QJsonDocument(QJsonObject{{"command", command}, {"args", args}})
                       .toJson(QJsonDocument::Compact);
    payload += '\n';
    if (payload.size() > MaxRequest) {
        QTimer::singleShot(0, this, [callback = std::move(callback)] {
            callback({Reply::Protocol, {}, tr("O comando excede o limite de 64 KiB do backend.")});
        });
        return;
    }
    new Request(m_socketPath, std::move(payload), std::move(callback), timeoutMs, command == "events", this);
}

QString SocketClient::defaultPath()
{
    // The IPC address is shared by both backend names.
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (!runtime.isEmpty())
        return QDir(runtime).filePath("muse-backend.sock");

    const auto config = qEnvironmentVariable("XDG_CONFIG_HOME");
    return QDir(config.isEmpty() ? QDir::homePath() + "/.config" : config)
        .filePath("muse-backend/muse-backend.sock");
}
