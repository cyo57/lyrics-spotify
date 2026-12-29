#include "media/mpris/mprisclient.h"
#include "media/timingpolicy.h"
#include <QDBusArgument>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <limits>

namespace Lyrics {
namespace {
const QString path = QStringLiteral("/org/mpris/MediaPlayer2");
const QString playerInterface = QStringLiteral("org.mpris.MediaPlayer2.Player");
const QString propertiesInterface = QStringLiteral("org.freedesktop.DBus.Properties");
QVariant unbox(const QVariant &value) {
    return value.metaType() == QMetaType::fromType<QDBusVariant>() ? value.value<QDBusVariant>().variant() : value;
}
QVariantMap asMap(const QVariant &value) {
    if (value.metaType() == QMetaType::fromType<QDBusArgument>())
        return qdbus_cast<QVariantMap>(value);
    return value.toMap();
}
void inferLocalAudioMetadata(TrackMetadata &track) {
    // VLC can report only a file URL for untagged audio. Never read the file
    // or include directory names or remote URLs in a lyrics search.
    if (!track.title.trimmed().isEmpty() || !track.sourceUrl.isLocalFile() || !track.sourceUrl.host().isEmpty())
        return;
    const auto file = track.sourceUrl.fileName();
    const auto mime = QMimeDatabase().mimeTypeForFile(file, QMimeDatabase::MatchExtension);
    if (!mime.name().startsWith(QStringLiteral("audio/")))
        return;
    auto title = QFileInfo(file).completeBaseName().trimmed();
    // Remove a trailing karaoke export label, but keep ordinary hyphenated titles.
    static const QRegularExpression accompaniment(
        QStringLiteral(R"(\s*-\s*(?:和声|和聲)?伴奏(?:\s*[-+]\s*\d+\s*key)?$)"),
        QRegularExpression::CaseInsensitiveOption);
    const auto suffix = accompaniment.match(title);
    if (suffix.capturedStart() > 0)
        title.truncate(suffix.capturedStart());
    static const QRegularExpression separator(QStringLiteral(R"(\s+-\s+|(?<=\p{Han})-(?=\p{Han}))"));
    const auto split = separator.match(title);
    if (split.hasMatch()) {
        const auto artist = title.left(split.capturedStart());
        if (track.artists.join(QString()).trimmed().isEmpty())
            track.artists = {artist};
        if (track.artists.contains(artist, Qt::CaseInsensitive))
            title.remove(0, split.capturedEnd());
    }
    track.title = title;
}
TrackMetadata decodeMetadata(const QVariantMap &metadata) {
    TrackMetadata track;
    track.title = unbox(metadata.value(QStringLiteral("xesam:title"))).toString();
    track.artists = unbox(metadata.value(QStringLiteral("xesam:artist"))).toStringList();
    if (metadata.contains(QStringLiteral("xesam:album")))
        track.album = unbox(metadata.value(QStringLiteral("xesam:album"))).toString();
    bool ok = false;
    const qint64 duration = unbox(metadata.value(QStringLiteral("mpris:length"))).toLongLong(&ok);
    if (ok && duration > 0)
        track.durationMs = duration / 1000;
    track.artUrl = QUrl(unbox(metadata.value(QStringLiteral("mpris:artUrl"))).toString());
    track.sourceUrl = QUrl(unbox(metadata.value(QStringLiteral("xesam:url"))).toString());
    inferLocalAudioMetadata(track);
    return track;
}
QDBusMessage propertyCall(const QString &owner, const QString &method) {
    return QDBusMessage::createMethodCall(owner, path, propertiesInterface, method);
}
bool seekIdentityMatches(const SeekRequest &request, const PlayerSnapshot &snapshot) {
    return request.uniqueOwner == snapshot.uniqueOwner &&
           request.connectionGeneration == snapshot.connectionGeneration && request.trackEpoch == snapshot.trackEpoch &&
           request.trackId == snapshot.trackId;
}
bool advertisedBool(const QVariant &value) {
    const auto decoded = unbox(value);
    return decoded.metaType() == QMetaType::fromType<bool>() && decoded.toBool();
}
} // namespace

MprisConnection::MprisConnection(const QDBusConnection &bus, const QString &service, const QString &owner,
                                 quint64 generation, QObject *parent)
    : QObject(parent), m_bus(bus) {
    m_snapshot.serviceName = service;
    m_snapshot.uniqueOwner = owner;
    m_snapshot.connectionGeneration = generation;
    qRegisterMetaType<SeekRequest>();
    qRegisterMetaType<TransportRequest>();
    m_seekConfirmation.setInterval(TimingPolicy::seekConfirmationPollMs);
    connect(&m_seekConfirmation, &QTimer::timeout, this, [this] {
        if (!m_seek)
            return;
        if (!seekIdentityCurrent(m_seek->request) || !m_snapshot.canControl || !m_snapshot.canSeek) {
            finishSeek(false, QStringLiteral("播放状态已改变，请重新点击歌词"));
        } else if (monotonicNowMs() - m_seek->startedAt >= TimingPolicy::seekConfirmationTimeoutMs) {
            finishSeek(false, QStringLiteral("未能确认播放器跳转，请重试"));
        } else if (m_seek->acknowledged) {
            requestPosition(true);
        }
    });
}

bool MprisConnection::seekIdentityCurrent(const SeekRequest &request) const {
    return seekIdentityMatches(request, m_snapshot) && m_snapshot.state != PlaybackState::Stopped;
}

bool MprisConnection::seekPositionMatches() const {
    if (!m_seek || !m_snapshot.positionMs || !m_snapshot.positionSampleTimeMs || !m_snapshot.positionUncertaintyMs ||
        !seekIdentityCurrent(m_seek->request) || m_seek->clockGeneration != m_snapshot.clockGeneration)
        return false;
    const qint64 elapsed = qMax<qint64>(0LL, *m_snapshot.positionSampleTimeMs - m_seek->startedAt);
    const double travel = m_snapshot.state == PlaybackState::Playing ? elapsed * m_snapshot.rate : 0;
    const qint64 sinceReply =
        m_seek->acknowledged ? qMax<qint64>(0LL, *m_snapshot.positionSampleTimeMs - m_seek->acknowledgedAt) : 0;
    const double minimumTravel = m_snapshot.state == PlaybackState::Playing ? sinceReply * m_snapshot.rate : 0;
    const double tolerance = TimingPolicy::seekPositionToleranceMs + *m_snapshot.positionUncertaintyMs;
    const double observed = static_cast<double>(*m_snapshot.positionMs);
    const double target = static_cast<double>(m_seek->targetMs);
    // SetPosition may be processed anywhere between invocation and acknowledgement.
    return observed >= target + minimumTravel - tolerance && observed <= target + travel + tolerance;
}

void MprisConnection::observeSeekPosition(qint64 readStartedAt, bool signal) {
    if (!m_seek || (!signal && (!m_seek->acknowledged || readStartedAt < m_seek->acknowledgedAt)))
        return;
    m_seek->observed = signal ? (m_snapshot.positionMs && seekIdentityCurrent(m_seek->request) &&
                                 m_seek->clockGeneration == m_snapshot.clockGeneration &&
                                 std::abs(static_cast<double>(*m_snapshot.positionMs) - m_seek->targetMs) <=
                                     TimingPolicy::seekPositionToleranceMs)
                              : seekPositionMatches();
    if (m_seek->acknowledged && m_seek->observed)
        finishSeek(true, QStringLiteral("已跳转到所选歌词"));
}

void MprisConnection::finishSeek(bool success, const QString &message) {
    if (!m_seek)
        return;
    const auto request = m_seek->request;
    m_seek.reset();
    m_seekConfirmation.stop();
    emit seekFinished(request, success, message);
}

void MprisConnection::cancelSeek(const QString &message) {
    finishSeek(false, message);
}

void MprisConnection::seekTo(const SeekRequest &request) {
    auto reject = [this, &request](const QString &message) { emit seekFinished(request, false, message); };
    if (!seekIdentityCurrent(request) || request.clockGeneration != m_snapshot.clockGeneration ||
        request.requestId == 0 || request.requestId <= m_latestSeekRequest) {
        reject(QStringLiteral("播放状态已改变，请重新点击歌词"));
        return;
    }
    if (!m_snapshot.canControl || !m_snapshot.canSeek) {
        reject(QStringLiteral("当前播放器不支持歌词跳转"));
        return;
    }
    if (!isSeekableTrackPath(request.trackId)) {
        reject(QStringLiteral("当前歌曲缺少有效标识，无法跳转"));
        return;
    }
    if (request.positionMs < 0 || request.positionMs > std::numeric_limits<qint64>::max() / 1000) {
        reject(QStringLiteral("歌词时间超出可跳转范围"));
        return;
    }
    qint64 target = request.positionMs;
    if (m_snapshot.metadata.durationMs && *m_snapshot.metadata.durationMs > 0)
        target = qMin(target, *m_snapshot.metadata.durationMs);
    const qint64 now = monotonicNowMs();
    m_supersededSeeks.removeIf([now](const auto &seek) { return seek.expiresAt <= now; });
    if (m_seek) {
        if (m_supersededSeeks.size() == 8)
            m_supersededSeeks.removeFirst();
        m_supersededSeeks.append(
            {m_seek->targetMs, m_seek->request.trackEpoch, now + TimingPolicy::seekConfirmationTimeoutMs});
    }
    finishSeek(false, QStringLiteral("已由新的歌词跳转请求替代"));
    m_latestSeekRequest = request.requestId;
    m_seek = PendingSeek{request, target, monotonicNowMs(), 0, m_snapshot.clockGeneration};
    // Retire property reads started before this command without inventing a new position.
    ++m_positionRequest;
    m_positionRerun |= m_positionPending;
    m_seekConfirmation.start();
    auto call =
        QDBusMessage::createMethodCall(request.uniqueOwner, path, playerInterface, QStringLiteral("SetPosition"));
    call << QVariant::fromValue(QDBusObjectPath(request.trackId)) << QVariant::fromValue<qlonglong>(target * 1000);
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(call, TimingPolicy::seekMethodTimeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, request](auto *completed) {
        const QDBusPendingReply<> reply = *completed;
        completed->deleteLater();
        if (!m_seek || m_seek->request != request)
            return;
        if (!seekIdentityCurrent(request)) {
            finishSeek(false, QStringLiteral("播放状态已改变，请重新点击歌词"));
            return;
        }
        if (reply.isError()) {
            finishSeek(false, QStringLiteral("播放器拒绝或未响应歌词跳转，请重试"));
            return;
        }
        m_seek->acknowledged = true;
        m_seek->acknowledgedAt = monotonicNowMs();
        if (m_seek->observed && seekPositionMatches()) {
            finishSeek(true, QStringLiteral("已跳转到所选歌词"));
            return;
        }
        ++m_positionRequest;
        m_positionRerun |= m_positionPending;
        requestPosition(true);
    });
}

void MprisConnection::finishTransport(bool success, const QString &message) {
    if (!m_transport)
        return;
    const auto request = *m_transport;
    m_transport.reset();
    emit transportFinished(request, success, message);
}
void MprisConnection::cancelTransport() {
    finishTransport(false, QStringLiteral("播放器已切换，请重新操作"));
}
void MprisConnection::sendTransport(const TransportRequest &request) {
    if (request.uniqueOwner != m_snapshot.uniqueOwner ||
        request.connectionGeneration != m_snapshot.connectionGeneration ||
        request.requestId <= m_latestTransportRequest || m_transport ||
        !supportsTransport(m_snapshot, request.action)) {
        emit transportFinished(request, false, QStringLiteral("播放器当前不支持此操作，请检查连接与播放状态"));
        return;
    }
    QString method;
    switch (request.action) {
    case TransportAction::Previous:
        method = QStringLiteral("Previous");
        break;
    case TransportAction::Play:
        method = QStringLiteral("Play");
        break;
    case TransportAction::Pause:
        method = QStringLiteral("Pause");
        break;
    case TransportAction::Next:
        method = QStringLiteral("Next");
        break;
    }
    m_latestTransportRequest = request.requestId;
    m_transport = request;
    // Retire pre-command observations without changing the authoritative clock or playback state.
    ++m_propertiesRevision;
    ++m_positionRequest;
    m_positionRerun |= m_positionPending;
    const auto call = QDBusMessage::createMethodCall(request.uniqueOwner, path, playerInterface, method);
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(call, TimingPolicy::transportMethodTimeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, request](auto *completed) {
        const QDBusPendingReply<> reply = *completed;
        completed->deleteLater();
        if (!m_transport || *m_transport != request)
            return;
        if (reply.isError()) {
            finishTransport(false, QStringLiteral("播放器拒绝或未响应操作，请检查播放器后重试"));
            return;
        }
        // Acknowledgement is not observed playback. Retire reads overlapping the method too.
        ++m_propertiesRevision;
        ++m_positionRequest;
        m_positionRerun |= m_positionPending;
        requestAll();
        finishTransport(true, {});
    });
}

void MprisConnection::start() {
    // Subscribe before the initial snapshot. Use unique owner, never the reusable service name.
    m_bus.connect(m_snapshot.uniqueOwner, path, propertiesInterface, QStringLiteral("PropertiesChanged"), this,
                  SLOT(propertiesChanged(QString, QVariantMap, QStringList)));
    m_bus.connect(m_snapshot.uniqueOwner, path, playerInterface, QStringLiteral("Seeked"), this,
                  SLOT(seeked(qlonglong)));
    requestAll();
}

void MprisConnection::requestAll() {
    if (m_allPending)
        return;
    m_allPending = true;
    const quint64 revision = m_propertiesRevision;
    auto message = propertyCall(m_snapshot.uniqueOwner, QStringLiteral("GetAll"));
    message << playerInterface;
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message, 3000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, revision](auto *completed) {
        const QDBusPendingReply<QVariantMap> reply = *completed;
        completed->deleteLater();
        m_allPending = false;
        if (revision != m_propertiesRevision) {
            requestAll();
            return;
        }
        if (!reply.isError()) {
            m_allFailures = 0;
            apply(reply.value(), true);
            requestPosition();
        } else {
            const int failure = ++m_allFailures;
            const int backoff =
                qMin(TimingPolicy::maximumBackoffMs, TimingPolicy::calibrationIntervalMs * (1 << qMin(failure - 1, 4)));
            QTimer::singleShot(backoff, this, [this, failure] {
                if (m_allFailures == failure)
                    requestAll();
            });
        }
    });
}

void MprisConnection::apply(const QVariantMap &properties, bool completeSnapshot) {
    bool transition = false;
    if (properties.contains(QStringLiteral("Metadata"))) {
        const auto metadata = asMap(unbox(properties.value(QStringLiteral("Metadata"))));
        const auto idValue = unbox(metadata.value(QStringLiteral("mpris:trackid")));
        const QString trackId = idValue.metaType() == QMetaType::fromType<QDBusObjectPath>()
                                    ? idValue.value<QDBusObjectPath>().path()
                                    : idValue.toString();
        const auto track = decodeMetadata(metadata);
        const bool stableTrackId =
            !trackId.isEmpty() && trackId == m_snapshot.trackId && !trackId.endsWith(QStringLiteral("/NoTrack"));
        const bool enrichment = stableTrackId && isMetadataEnrichment(m_snapshot.metadata, track);
        if (trackId != m_snapshot.trackId ||
            (recordingKey(track) != recordingKey(m_snapshot.metadata) && !enrichment)) {
            ++m_snapshot.trackEpoch;
            m_snapshot.positionMs.reset();
            transition = true;
        }
        m_snapshot.trackId = trackId;
        m_snapshot.metadata = track;
    }
    if (properties.contains(QStringLiteral("PlaybackStatus"))) {
        const auto status = unbox(properties.value(QStringLiteral("PlaybackStatus"))).toString();
        const auto state = status == QStringLiteral("Playing")  ? PlaybackState::Playing
                           : status == QStringLiteral("Paused") ? PlaybackState::Paused
                                                                : PlaybackState::Stopped;
        transition |= state != m_snapshot.state;
        m_snapshot.state = state;
    }
    if (properties.contains(QStringLiteral("Rate"))) {
        bool ok = false;
        const double rate = unbox(properties.value(QStringLiteral("Rate"))).toDouble(&ok);
        if (ok && std::isfinite(rate) && rate > 0) {
            transition |= rate != m_snapshot.rate;
            m_snapshot.rate = rate;
        }
    }
    if (completeSnapshot || properties.contains(QStringLiteral("CanControl")))
        m_snapshot.canControl = advertisedBool(properties.value(QStringLiteral("CanControl")));
    if (completeSnapshot || properties.contains(QStringLiteral("CanSeek")))
        m_snapshot.canSeek = advertisedBool(properties.value(QStringLiteral("CanSeek")));
    if (completeSnapshot || properties.contains(QStringLiteral("CanPlay")))
        m_snapshot.canPlay = advertisedBool(properties.value(QStringLiteral("CanPlay")));
    if (completeSnapshot || properties.contains(QStringLiteral("CanPause")))
        m_snapshot.canPause = advertisedBool(properties.value(QStringLiteral("CanPause")));
    if (completeSnapshot || properties.contains(QStringLiteral("CanGoPrevious")))
        m_snapshot.canGoPrevious = advertisedBool(properties.value(QStringLiteral("CanGoPrevious")));
    if (completeSnapshot || properties.contains(QStringLiteral("CanGoNext")))
        m_snapshot.canGoNext = advertisedBool(properties.value(QStringLiteral("CanGoNext")));
    if (transition) {
        ++m_snapshot.clockGeneration;
        ++m_positionRequest;
    }
    if (m_snapshot.state == PlaybackState::Stopped)
        m_snapshot.positionMs.reset();
    if (m_seek && (!seekIdentityCurrent(m_seek->request) || m_seek->clockGeneration != m_snapshot.clockGeneration ||
                   !m_snapshot.canControl || !m_snapshot.canSeek))
        finishSeek(false, QStringLiteral("播放状态已改变，请重新点击歌词"));
    emit snapshotChanged(m_snapshot, false);
    if (transition)
        requestPosition(true);
}

void MprisConnection::propertiesChanged(const QString &interface, const QVariantMap &changed,
                                        const QStringList &invalidated) {
    if (interface != playerInterface)
        return;
    ++m_propertiesRevision;
    if (invalidated.contains(QStringLiteral("CanControl")))
        m_snapshot.canControl = false;
    if (invalidated.contains(QStringLiteral("CanSeek")))
        m_snapshot.canSeek = false;
    if (invalidated.contains(QStringLiteral("CanPlay")))
        m_snapshot.canPlay = false;
    if (invalidated.contains(QStringLiteral("CanPause")))
        m_snapshot.canPause = false;
    if (invalidated.contains(QStringLiteral("CanGoPrevious")))
        m_snapshot.canGoPrevious = false;
    if (invalidated.contains(QStringLiteral("CanGoNext")))
        m_snapshot.canGoNext = false;
    // A transient Metadata invalidation keeps the last known identity until the
    // refreshed GetAll reply arrives; some players invalidate it while pausing.
    if (invalidated.contains(QStringLiteral("Position")) || invalidated.contains(QStringLiteral("Rate")) ||
        invalidated.contains(QStringLiteral("PlaybackStatus"))) {
        ++m_snapshot.clockGeneration;
        ++m_positionRequest;
        m_snapshot.positionMs.reset();
        emit snapshotChanged(m_snapshot, true);
    }
    apply(changed);
    if (!invalidated.isEmpty()) {
        requestAll();
        requestPosition();
    }
}

void MprisConnection::requestPosition(bool force) {
    if (m_snapshot.state == PlaybackState::Stopped || (!force && monotonicNowMs() < m_nextPositionAllowedTime))
        return;
    if (m_positionPending) {
        m_positionRerun |=
            force || m_pendingTrack != m_snapshot.trackEpoch || m_pendingClock != m_snapshot.clockGeneration;
        return;
    }
    m_positionPending = true;
    const quint64 request = ++m_positionRequest;
    const quint64 track = m_snapshot.trackEpoch;
    const quint64 clock = m_snapshot.clockGeneration;
    m_pendingTrack = track;
    m_pendingClock = clock;
    const qint64 startedAt = monotonicNowMs();
    auto message = propertyCall(m_snapshot.uniqueOwner, QStringLiteral("Get"));
    message << playerInterface << QStringLiteral("Position");
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message, TimingPolicy::positionTimeoutMs), this);
    connect(
        watcher, &QDBusPendingCallWatcher::finished, this, [this, request, track, clock, startedAt](auto *completed) {
            const QDBusPendingReply<QDBusVariant> reply = *completed;
            completed->deleteLater();
            m_positionPending = false;
            const bool rerun = std::exchange(m_positionRerun, false);
            if (request != m_positionRequest || track != m_snapshot.trackEpoch || clock != m_snapshot.clockGeneration) {
                if (rerun)
                    requestPosition(true);
                return;
            }
            const qint64 completedAt = monotonicNowMs();
            const qint64 latency = completedAt - startedAt;
            if (!reply.isError() && latency <= TimingPolicy::maximumDbusLatencyMs) {
                bool ok = false;
                const qint64 position = reply.value().variant().toLongLong(&ok);
                m_snapshot.positionMs = ok && position >= 0 ? std::optional<qint64>(position / 1000) : std::nullopt;
                m_snapshot.positionSampleTimeMs =
                    ok && position >= 0 ? std::optional<qint64>(startedAt + latency / 2) : std::nullopt;
                m_snapshot.positionUncertaintyMs =
                    ok && position >= 0 ? std::optional<qint64>((latency + 1) / 2) : std::nullopt;
                m_positionFailures = 0;
                m_nextPositionAllowedTime = 0;
                emit snapshotChanged(m_snapshot, true);
                observeSeekPosition(startedAt, false);
            } else {
                ++m_positionFailures;
                const int backoff = qMin(TimingPolicy::maximumBackoffMs,
                                         TimingPolicy::calibrationIntervalMs * (1 << qMin(m_positionFailures - 1, 4)));
                m_nextPositionAllowedTime = completedAt + backoff;
                const bool unavailable =
                    latency > TimingPolicy::maximumDbusLatencyMs ||
                    reply.error().name() == QStringLiteral("org.freedesktop.DBus.Error.UnknownProperty") ||
                    m_positionFailures >= TimingPolicy::failuresBeforeUnavailable;
                if (unavailable || !m_snapshot.positionMs) {
                    m_snapshot.positionMs.reset();
                    m_snapshot.positionSampleTimeMs.reset();
                    m_snapshot.positionUncertaintyMs.reset();
                    emit snapshotChanged(m_snapshot, true);
                }
            }
        });
}

void MprisConnection::recalibrate() {
    finishSeek(false, QStringLiteral("播放时间正在重新同步，请重新点击歌词"));
    ++m_snapshot.clockGeneration;
    ++m_positionRequest;
    m_snapshot.positionMs.reset();
    m_snapshot.positionSampleTimeMs.reset();
    m_snapshot.positionUncertaintyMs.reset();
    emit snapshotChanged(m_snapshot, true);
    requestPosition(true);
}

void MprisClient::recalibrate() {
    const auto selected = m_selector->selected();
    if (selected && m_connections.contains(selected->serviceName))
        m_connections.value(selected->serviceName)->recalibrate();
}

void MprisConnection::seeked(qlonglong microseconds) {
    ++m_snapshot.clockGeneration;
    ++m_positionRequest;
    m_snapshot.positionMs = microseconds >= 0 ? std::optional<qint64>(microseconds / 1000) : std::nullopt;
    m_snapshot.positionSampleTimeMs = microseconds >= 0 ? std::optional<qint64>(monotonicNowMs()) : std::nullopt;
    m_snapshot.positionUncertaintyMs = microseconds >= 0 ? std::optional<qint64>(0) : std::nullopt;
    if (m_seek) {
        m_seek->clockGeneration = m_snapshot.clockGeneration;
        const bool targetMatches =
            microseconds >= 0 && std::abs(static_cast<double>(microseconds / 1000) - m_seek->targetMs) <=
                                     TimingPolicy::seekPositionToleranceMs;
        const qint64 now = monotonicNowMs();
        const bool superseded =
            std::any_of(m_supersededSeeks.cbegin(), m_supersededSeeks.cend(), [&](const auto &seek) {
                return seek.trackEpoch == m_snapshot.trackEpoch && seek.expiresAt > now && microseconds >= 0 &&
                       std::abs(static_cast<double>(microseconds / 1000) - seek.targetMs) <=
                           TimingPolicy::seekPositionToleranceMs;
            });
        if (!targetMatches && !superseded)
            finishSeek(false, QStringLiteral("播放进度已被其他操作改变，请重新点击歌词"));
    }
    m_positionRerun = false; // The event itself is a fresh anchor, so no queued old read is needed.
    emit snapshotChanged(m_snapshot, true);
    observeSeekPosition(monotonicNowMs(), true);
}

MprisClient::MprisClient(PlayerSelector *selector, const QDBusConnection &bus, QObject *parent)
    : MediaSessionBackend(parent), m_bus(bus), m_selector(selector) {
    qRegisterMetaType<SeekRequest>();
    qRegisterMetaType<TransportRequest>();
    m_poll.setInterval(TimingPolicy::calibrationIntervalMs);
    connect(&m_poll, &QTimer::timeout, this, [this] {
        const auto selected = m_selector->selected();
        if (selected && selected->state == PlaybackState::Playing && m_connections.contains(selected->serviceName))
            m_connections.value(selected->serviceName)->requestPosition();
    });
    connect(m_selector, &PlayerSelector::selectedChanged, this, [this](const auto &snapshot, bool calibrated) {
        if (m_transportConnection &&
            (m_transportConnection->snapshot().serviceName != snapshot.serviceName ||
             m_transportConnection->snapshot().uniqueOwner != snapshot.uniqueOwner ||
             m_transportConnection->snapshot().connectionGeneration != snapshot.connectionGeneration))
            m_transportConnection->cancelTransport();
        if (m_seekingConnection &&
            (m_seekingConnection->snapshot().uniqueOwner != snapshot.uniqueOwner ||
             m_seekingConnection->snapshot().connectionGeneration != snapshot.connectionGeneration))
            m_seekingConnection->cancelSeek(QStringLiteral("播放器已切换，请重新点击歌词"));
        if (snapshot.state == PlaybackState::Playing && !snapshot.uniqueOwner.isEmpty() && !m_poll.isActive())
            m_poll.start();
        else if (snapshot.state != PlaybackState::Playing || snapshot.uniqueOwner.isEmpty())
            m_poll.stop();
        // Request only on player change; requesting on every property event causes recursive polling.
        static_cast<void>(calibrated);
        if (!snapshot.serviceName.isEmpty() && m_lastSelected != snapshot.serviceName) {
            m_lastSelected = snapshot.serviceName;
            if (m_connections.contains(snapshot.serviceName))
                m_connections.value(snapshot.serviceName)->requestPosition();
        }
    });
}

void MprisClient::seekTo(const SeekRequest &request) {
    const auto selected = m_selector->selected();
    if (!selected || !seekIdentityMatches(request, *selected) || request.clockGeneration != selected->clockGeneration ||
        !m_connections.contains(selected->serviceName)) {
        emit seekFinished(request, false, QStringLiteral("播放器或歌曲已改变，请重新点击歌词"));
        return;
    }
    auto *connection = m_connections.value(selected->serviceName);
    if (m_seekingConnection && m_seekingConnection != connection)
        m_seekingConnection->cancelSeek(QStringLiteral("播放器已切换，请重新点击歌词"));
    m_seekingConnection = connection;
    connection->seekTo(request);
}

void MprisClient::sendTransport(const TransportRequest &request) {
    const auto selected = m_selector->selected();
    if (!selected || request.selectionRevision != m_selector->selectionRevision() ||
        request.uniqueOwner != selected->uniqueOwner ||
        request.connectionGeneration != selected->connectionGeneration ||
        !supportsTransport(*selected, request.action) || !m_connections.contains(selected->serviceName)) {
        emit transportFinished(request, false, QStringLiteral("播放器已改变或不支持此操作，请重新操作"));
        return;
    }
    m_transportConnection = m_connections.value(selected->serviceName);
    m_transportConnection->sendTransport(request);
}

void MprisClient::start() {
    m_bus.connect(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                  QStringLiteral("org.freedesktop.DBus"), QStringLiteral("NameOwnerChanged"), this,
                  SLOT(ownerChanged(QString, QString, QString)));
    auto call =
        QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                                       QStringLiteral("org.freedesktop.DBus"), QStringLiteral("ListNames"));
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](auto *completed) {
        const QDBusPendingReply<QStringList> reply = *completed;
        completed->deleteLater();
        if (!reply.isError())
            for (const auto &name : reply.value())
                if (name.startsWith(QStringLiteral("org.mpris.MediaPlayer2.")))
                    resolveOwner(name);
    });
}

void MprisClient::resolveOwner(const QString &service) {
    const quint64 revision = m_ownerRevision.value(service);
    auto call =
        QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                                       QStringLiteral("org.freedesktop.DBus"), QStringLiteral("GetNameOwner"));
    call << service;
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, service, revision](auto *completed) {
        const QDBusPendingReply<QString> reply = *completed;
        completed->deleteLater();
        if (revision == m_ownerRevision.value(service) && !reply.isError())
            connectOwner(service, reply.value());
    });
}

void MprisClient::ownerChanged(const QString &name, const QString &, const QString &newOwner) {
    if (!name.startsWith(QStringLiteral("org.mpris.MediaPlayer2.")))
        return;
    ++m_ownerRevision[name];
    if (auto *connection = m_connections.take(name)) {
        connection->cancelSeek(QStringLiteral("播放器已退出，请重新点击歌词"));
        connection->cancelTransport();
        delete connection;
    }
    m_selector->remove(name);
    if (!newOwner.isEmpty())
        connectOwner(name, newOwner);
}

void MprisClient::connectOwner(const QString &service, const QString &owner) {
    if (owner.isEmpty() || m_connections.contains(service))
        return;
    auto *connection = new MprisConnection(m_bus, service, owner, ++m_generation, this);
    m_connections[service] = connection;
    connect(connection, &MprisConnection::snapshotChanged, m_selector, &PlayerSelector::upsert);
    connect(connection, &MprisConnection::seekFinished, this, &MprisClient::seekFinished);
    connect(connection, &MprisConnection::transportFinished, this,
            [this](const TransportRequest &request, bool success, const QString &message) {
                const auto selected = m_selector->selected();
                if (selected && request.selectionRevision == m_selector->selectionRevision() &&
                    request.uniqueOwner == selected->uniqueOwner &&
                    request.connectionGeneration == selected->connectionGeneration)
                    emit transportFinished(request, success, message);
            });
    connection->start();
}
} // namespace Lyrics
