#pragma once
#include "playerselector.h"
#include <QDBusConnection>
#include <QDBusMessage>
#include <QHash>
#include <QPointer>
#include <QTimer>

namespace Lyrics {
class MprisConnection : public QObject {
    Q_OBJECT
  public:
    MprisConnection(const QDBusConnection &bus, const QString &service, const QString &owner, quint64 generation,
                    QObject *parent = nullptr);
    void start();
    void requestPosition(bool force = false);
    void recalibrate();
    void seekTo(const Lyrics::SeekRequest &request);
    void sendTransport(const Lyrics::TransportRequest &request);
    void cancelSeek(const QString &message);
    void cancelTransport();
    const PlayerSnapshot &snapshot() const {
        return m_snapshot;
    }
  signals:
    void snapshotChanged(const Lyrics::PlayerSnapshot &snapshot, bool calibrated);
    void seekFinished(const Lyrics::SeekRequest &request, bool success, const QString &message);
    void transportFinished(const Lyrics::TransportRequest &request, bool success, const QString &message);
  private slots:
    void propertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &invalidated);
    void seeked(qlonglong microseconds);

  private:
    void requestAll();
    void finishTransport(bool success, const QString &message);
    std::optional<TransportRequest> m_transport;
    quint64 m_latestTransportRequest = 0;
    void apply(const QVariantMap &properties, bool completeSnapshot = false);
    bool seekIdentityCurrent(const SeekRequest &request) const;
    bool seekPositionMatches() const;
    void observeSeekPosition(qint64 readStartedAt, bool signal);
    void finishSeek(bool success, const QString &message);
    QDBusConnection m_bus;
    PlayerSnapshot m_snapshot;
    quint64 m_propertiesRevision = 0;
    quint64 m_positionRequest = 0;
    bool m_allPending = false;
    int m_allFailures = 0;
    bool m_positionPending = false;
    bool m_positionRerun = false;
    quint64 m_pendingTrack = 0;
    quint64 m_pendingClock = 0;
    int m_positionFailures = 0;
    qint64 m_nextPositionAllowedTime = 0;
    struct PendingSeek {
        SeekRequest request;
        qint64 targetMs = 0;
        qint64 startedAt = 0;
        qint64 acknowledgedAt = 0;
        quint64 clockGeneration = 0;
        bool acknowledged = false;
        bool observed = false;
    };
    std::optional<PendingSeek> m_seek;
    struct SupersededSeek {
        qint64 targetMs;
        quint64 trackEpoch;
        qint64 expiresAt;
    };
    QVector<SupersededSeek> m_supersededSeeks;
    quint64 m_latestSeekRequest = 0;
    QTimer m_seekConfirmation;
};

class MprisClient : public QObject {
    Q_OBJECT
  public:
    explicit MprisClient(PlayerSelector *selector, const QDBusConnection &bus = QDBusConnection::sessionBus(),
                         QObject *parent = nullptr);
    void start();
    void recalibrate();
    void seekTo(const Lyrics::SeekRequest &request);
    void sendTransport(const Lyrics::TransportRequest &request);
  signals:
    void seekFinished(const Lyrics::SeekRequest &request, bool success, const QString &message);
    void transportFinished(const Lyrics::TransportRequest &request, bool success, const QString &message);
  private slots:
    void ownerChanged(const QString &name, const QString &oldOwner, const QString &newOwner);

  private:
    void resolveOwner(const QString &service);
    void connectOwner(const QString &service, const QString &owner);
    QDBusConnection m_bus;
    PlayerSelector *m_selector;
    QHash<QString, MprisConnection *> m_connections;
    QHash<QString, quint64> m_ownerRevision;
    quint64 m_generation = 0;
    QString m_lastSelected;
    QTimer m_poll;
    QPointer<MprisConnection> m_seekingConnection;
    QPointer<MprisConnection> m_transportConnection;
};
} // namespace Lyrics
