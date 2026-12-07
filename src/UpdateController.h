#pragma once

#include <QFile>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QProcess>
#include <QTemporaryDir>
#include <QtQmlIntegration/qqmlintegration.h>
#include <memory>

enum class UpdateEligibility {
    Eligible,
    UnmanagedExecutable,
    InvalidInstallation,
    MissingUpdater
};

class UpdateController final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("The application owns the updater")

    Q_PROPERTY(QString state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString current READ current CONSTANT FINAL)
    Q_PROPERTY(QString candidate READ candidate NOTIFY changed FINAL)
    Q_PROPERTY(QUrl releaseUrl READ releaseUrl NOTIFY changed FINAL)
    Q_PROPERTY(QString message READ message NOTIFY changed FINAL)
    Q_PROPERTY(double progress READ progress NOTIFY changed FINAL)
    Q_PROPERTY(bool uninstallSupported READ uninstallSupported NOTIFY changed FINAL)
    Q_PROPERTY(bool canUninstall READ canUninstall NOTIFY changed FINAL)

public:
    explicit UpdateController(UpdateEligibility eligibility, QNetworkAccessManager *network = nullptr);

    QString state() const { return m_state; }
    QString current() const;
    QString candidate() const { return m_candidate; }
    QUrl releaseUrl() const { return m_releaseUrl; }
    QString message() const { return m_message; }
    double progress() const { return m_progress; }
    bool uninstallSupported() const;
    bool canUninstall() const;

    Q_INVOKABLE void check();
    Q_INVOKABLE void download();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void install();
    Q_INVOKABLE void uninstall();

signals:
    void changed();
    void restartRequested();
    void uninstallRequested();

private:
    enum class Step { Metadata, Checksum, Archive };
    void request(const QUrl &url, Step step, int redirects = 0);
    void receive();
    void finished(const QUrl &url, int redirects);
    void parseRelease();
    void prepare();
    void reset();
    void fail(const QString &message);
    void setState(const QString &state);

    QNetworkAccessManager *m_network;
    QPointer<QNetworkReply> m_reply;
    QFile m_output;
    std::unique_ptr<QTemporaryDir> m_workspace;
    QProcess m_helper;
    QByteArray m_metadata;
    QUrl m_releaseUrl;
    QUrl m_checksumUrl;
    QUrl m_archiveUrl;
    QString m_candidate;
    QString m_state = "idle";
    QString m_message;
    UpdateEligibility m_eligibility;
    QString m_ineligibleReason;
    bool m_uninstalling = false;
    Step m_step = Step::Metadata;
    qint64 m_archiveSize = 0;
    qint64 m_received = 0;
    double m_progress = 0;
};
