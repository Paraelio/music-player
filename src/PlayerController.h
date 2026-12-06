#pragma once

#include "AccountController.h"
#include "Artwork.h"
#include "DownloadsController.h"
#include "LyricsController.h"
#include "PlaylistController.h"
#include "PreferencesController.h"
#include "SocketClient.h"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QList>
#include <QProcess>
#include <QTimer>
#include <QVariant>
#include <QtQmlIntegration/qqmlintegration.h>

class PlayerController final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("The application owns the player")

    Q_PROPERTY(bool connected READ connected NOTIFY connectionChanged FINAL)
    Q_PROPERTY(QString connectionError READ connectionError NOTIFY connectionChanged FINAL)
    Q_PROPERTY(bool retryRequired READ retryRequired NOTIFY connectionChanged FINAL)
    Q_PROPERTY(QString playbackError READ playbackError NOTIFY statusChanged FINAL)
    Q_PROPERTY(QVariantMap track READ track NOTIFY trackChanged FINAL)
    Q_PROPERTY(QUrl cover READ cover NOTIFY artworkChanged FINAL)
    Q_PROPERTY(QUrl backdrop READ backdrop NOTIFY artworkChanged FINAL)
    Q_PROPERTY(QColor accent READ accent NOTIFY artworkChanged FINAL)
    Q_PROPERTY(bool playing READ playing NOTIFY statusChanged FINAL)
    Q_PROPERTY(double position READ position NOTIFY statusChanged FINAL)
    Q_PROPERTY(double duration READ duration NOTIFY statusChanged FINAL)
    Q_PROPERTY(int volume READ volume NOTIFY statusChanged FINAL)
    Q_PROPERTY(bool shuffle READ shuffle NOTIFY statusChanged FINAL)
    Q_PROPERTY(QString repeat READ repeat NOTIFY statusChanged FINAL)
    Q_PROPERTY(int queueLength READ queueLength NOTIFY statusChanged FINAL)
    Q_PROPERTY(QVariantList queue READ queue NOTIFY queueChanged FINAL)
    Q_PROPERTY(int currentIndex READ currentIndex NOTIFY queueChanged FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged FINAL)
    Q_PROPERTY(bool accountMissing READ accountMissing NOTIFY accountChanged FINAL)
    Q_PROPERTY(AccountController *account READ account CONSTANT FINAL)
    Q_PROPERTY(PlaylistController *playlists READ playlists CONSTANT FINAL)
    Q_PROPERTY(DownloadsController *downloads READ downloads CONSTANT FINAL)
    Q_PROPERTY(LyricsController *lyrics READ lyrics CONSTANT FINAL)
    Q_PROPERTY(PreferencesController *preferences READ preferences CONSTANT FINAL)

    Q_PROPERTY(QString section READ section NOTIFY browserChanged FINAL)
    Q_PROPERTY(QString category READ category NOTIFY browserChanged FINAL)
    Q_PROPERTY(QString query READ query NOTIFY browserChanged FINAL)
    Q_PROPERTY(QVariantList items READ items NOTIFY browserChanged FINAL)
    Q_PROPERTY(QVariantMap collection READ collection NOTIFY browserChanged FINAL)
    Q_PROPERTY(bool collectionPlayable READ collectionPlayable NOTIFY browserChanged FINAL)
    Q_PROPERTY(bool loading READ loading NOTIFY browserChanged FINAL)
    Q_PROPERTY(bool hasMore READ hasMore NOTIFY browserChanged FINAL)
    Q_PROPERTY(QString browserError READ browserError NOTIFY browserChanged FINAL)

public:
    explicit PlayerController(const QString &socketPath, const QString &backendPath, QObject *parent = nullptr);
    QQuickImageProvider *createArtworkProvider() const { return m_artwork.createProvider(); }
    void shutdown();

    bool connected() const { return m_connected; }
    QString connectionError() const { return m_connectionError; }
    bool retryRequired() const { return m_retryRequired; }
    QString playbackError() const { return m_status.value("last_error").toObject().value("message").toString(); }
    QVariantMap track() const { return m_track; }
    QUrl cover() const { return m_artwork.source(); }
    QUrl backdrop() const { return m_artwork.backdrop(); }
    QColor accent() const { return m_artwork.accent(); }
    bool playing() const { return m_status.value("is_playing").toBool(); }
    double position() const { return m_status.value("position").toDouble(); }
    double duration() const { return m_status.value("duration").toDouble(); }
    int volume() const { return m_status.value("volume").toInt(100); }
    bool shuffle() const { return m_status.value("shuffle").toBool(); }
    QString repeat() const { return m_status.value("repeat").toString("off"); }
    int queueLength() const { return m_status.value("queue_length").toInt(); }
    QVariantList queue() const { return m_queue; }
    int currentIndex() const { return m_currentIndex; }
    bool busy() const { return m_busy; }
    bool accountMissing() const { return m_account.status() == AccountController::SignedOut; }
    AccountController *account() { return &m_account; }
    PlaylistController *playlists() { return &m_playlists; }
    DownloadsController *downloads() { return &m_downloads; }
    LyricsController *lyrics() { return &m_lyrics; }
    PreferencesController *preferences() { return &m_preferences; }

    QString section() const { return m_section; }
    QString category() const { return m_category; }
    QString query() const { return m_query; }
    QVariantList items() const { return m_collection.isEmpty() ? m_items : m_collectionItems; }
    QVariantMap collection() const { return m_collection; }
    bool collectionPlayable() const { return !m_collectionTracks.isEmpty(); }
    bool loading() const { return m_loading; }
    bool hasMore() const { return m_collection.isEmpty() && m_hasMore; }
    QString browserError() const { return m_browserError; }

    Q_INVOKABLE void start();
    Q_INVOKABLE void retryConnection();
    Q_INVOKABLE void togglePlayback();
    Q_INVOKABLE void previous();
    Q_INVOKABLE void next();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void seek(double seconds);
    Q_INVOKABLE void setVolume(int value);
    Q_INVOKABLE void toggleShuffle();
    Q_INVOKABLE void cycleRepeat();
    Q_INVOKABLE void rate(const QString &rating);
    Q_INVOKABLE void playTrack(const QString &videoId);
    Q_INVOKABLE void addTrack(const QString &videoId);
    Q_INVOKABLE void startRadio(const QString &videoId);

    Q_INVOKABLE void setQueueVisible(bool visible);
    Q_INVOKABLE void playQueue(qint64 entryId, const QString &instance);
    Q_INVOKABLE void removeQueue(qint64 entryId, const QString &instance);
    Q_INVOKABLE void moveQueue(int from, int to, qint64 entryId, const QString &instance);
    Q_INVOKABLE void clearQueue();

    Q_INVOKABLE void openSection(const QString &section);
    Q_INVOKABLE void setCategory(const QString &category);
    Q_INVOKABLE void search(const QString &text);
    Q_INVOKABLE void loadMore();
    Q_INVOKABLE void refreshBrowser();
    Q_INVOKABLE void openCollection(const QString &type, const QString &id);
    Q_INVOKABLE void closeCollection();
    Q_INVOKABLE void enqueueCollection(bool play);
    Q_INVOKABLE void removePlaylistTrack(const QString &playlistId, const QVariantMap &track);

signals:
    void shutdownFinished();
    void connectionChanged();
    void statusChanged();
    void trackChanged();
    void artworkChanged();
    void queueChanged();
    void busyChanged();
    void accountChanged();
    void browserChanged();
    void notice(const QString &message);

private:
    static constexpr int InitialBackoff = 400;

    void killBackend();
    void stopManagedBackend();
    bool restartManagedBackend();
    void incompatibleBackend();
    void poll();
    void refreshSnapshots(bool queue);
    void snapshotReady();
    void reconnect(const QString &error, bool retryRequired = false);
    void applyStatus(const QJsonObject &status);
    bool applyQueue(const QJsonObject &queue);
    void reloadAccountViews();
    void applyPlaylistLibrary(const QJsonArray &playlists);
    void submit(const QString &command, const QJsonObject &args = {}, const QString &success = {});
    void enqueueTracks(const QJsonArray &tracks, bool play);
    void submitBatch(qsizetype index, bool play);
    void finishMutation(const SocketClient::Reply &reply, const QString &success = {});
    void setBusy(bool busy);
    bool allowMutation() const;
    void fetchBrowser();
    void applyCollection(const QString &type, const QString &id, const QJsonObject &result);
    void clearCollection();
    void clearQueueSnapshot();
    bool validQueueEntry(qint64 entryId, const QString &instance) const;

    SocketClient m_client;
    AccountController m_account;
    PlaylistController m_playlists;
    PreferencesController m_preferences;
    DownloadsController m_downloads;
    LyricsController m_lyrics;
    Artwork m_artwork;
    QProcess m_backend;
    QByteArray m_backendDiagnostic;
    QString m_backendPath;
    QTimer m_retry;
    QTimer m_backendStartup;
    QTimer m_backendStop;
    QElapsedTimer m_connectedSince;
    QString m_instance;
    qint64 m_revision = -1;
    quint64 m_epoch = 0;
    int m_backoffMs = InitialBackoff;
    int m_backendStarts = 0;
    bool m_started = false;
    bool m_shuttingDown = false;
    bool m_connected = false;
    bool m_managedConnection = false;
    bool m_restartingBackend = false;
    bool m_externalBackend = false;
    bool m_retryRequired = false;
    bool m_polling = false;
    int m_snapshots = 0;
    bool m_refreshPending = false;
    bool m_forceQueue = false;
    bool m_queueVisible = false;
    bool m_busy = false;
    QString m_connectionError;
    QJsonObject m_status;
    QVariantMap m_track;
    QJsonObject m_queueSnapshot;
    QVariantList m_queue;
    QJsonArray m_entryIds;
    int m_currentIndex = -1;
    QList<QJsonArray> m_batches;

    QString m_section = "now";
    QString m_category;
    QString m_query;
    int m_limit = 30;
    quint64 m_browseRequest = 0;
    bool m_loading = false;
    bool m_hasMore = false;
    QString m_browserError;
    QVariantList m_items;
    QVariantMap m_collection;
    QVariantList m_collectionItems;
    QJsonArray m_collectionTracks;
    QString m_collectionType;
    QString m_collectionId;
};
