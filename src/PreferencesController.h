#pragma once

#include "SocketClient.h"

#include <QtQmlIntegration/qqmlintegration.h>
#include <optional>

class PreferencesController final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("The player owns the preferences controller")

    Q_PROPERTY(bool connected READ connected NOTIFY changed FINAL)
    Q_PROPERTY(bool managed READ managed NOTIFY changed FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed FINAL)
    Q_PROPERTY(bool restartRequired READ restartRequired NOTIFY changed FINAL)
    Q_PROPERTY(QString message READ message NOTIFY changed FINAL)
    Q_PROPERTY(bool autoplay READ autoplay NOTIFY valuesChanged FINAL)
    Q_PROPERTY(bool syncHistory READ syncHistory NOTIFY valuesChanged FINAL)
    Q_PROPERTY(bool mpris READ mpris NOTIFY valuesChanged FINAL)
    Q_PROPERTY(bool cacheEnabled READ cacheEnabled NOTIFY valuesChanged FINAL)
    Q_PROPERTY(QString cacheUsage READ cacheUsage NOTIFY changed FINAL)
    Q_PROPERTY(QString cacheMessage READ cacheMessage NOTIFY changed FINAL)
    Q_PROPERTY(bool canClearCache READ canClearCache NOTIFY changed FINAL)
    Q_PROPERTY(QString backendVersion READ backendVersion NOTIFY changed FINAL)

public:
    using Request = std::function<void(const QString &, const QJsonObject &, SocketClient::Callback)>;
    PreferencesController(Request request, std::function<bool()> restart);
    void setConnection(bool connected, bool managed = false, const QString &instance = {});
    void restartFailed();
    bool connected() const { return m_connected; }
    bool managed() const { return m_managed; }
    bool busy() const { return m_state != Idle; }
    bool loaded() const { return m_loaded; }
    bool restartRequired() const { return m_pendingRestart; }
    QString message() const { return m_message; }
    bool autoplay() const { return m_values.autoplay; }
    bool syncHistory() const { return m_values.syncHistory; }
    bool mpris() const { return m_values.mpris; }
    bool cacheEnabled() const { return m_values.cacheEnabled; }
    QString cacheUsage() const { return m_cacheUsage; }
    QString cacheMessage() const { return m_cacheMessage; }
    bool canClearCache() const { return m_connected && !busy() && m_hasCachedFiles; }
    QString backendVersion() const { return m_backendVersion; }

    Q_INVOKABLE void load();
    Q_INVOKABLE void save(bool autoplay, bool syncHistory, bool mpris, bool cacheEnabled);
    Q_INVOKABLE void restartBackend();
    Q_INVOKABLE void refreshCacheUsage();
    Q_INVOKABLE void clearCache();

signals:
    void changed();
    void valuesChanged();

private:
    struct Values {
        bool autoplay = false;
        bool syncHistory = false;
        bool mpris = false;
        bool cacheEnabled = false;
        bool operator==(const Values &other) const;
    };
    enum State { Idle, Loading, Saving, Restarting, ReadingCache, ClearingCache };
    static std::optional<Values> parse(const QJsonValue &reply);
    QString savedMessage() const;
    void readCacheUsage();
    void readBackendVersion();

    Request m_request;
    std::function<bool()> m_restart;
    State m_state = Idle;
    bool m_connected = false;
    bool m_managed = false;
    bool m_loaded = false;
    bool m_requestedSettings = false;
    bool m_pendingRestart = false;
    bool m_checkSave = false;
    bool m_checkRestart = false;
    bool m_hasCachedFiles = false;
    quint64 m_generation = 0;
    quint64 m_versionGeneration = 0;
    QString m_instance;
    QString m_restartFrom;
    QString m_message;
    QString m_cacheUsage;
    QString m_cacheMessage;
    QString m_backendVersion;
    Values m_values;
    Values m_expected;
};
