#include "media/smtc/smtcmediasession.h"
#include "domain/types.h"
#include "media/timingpolicy.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QHash>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/base.h>

namespace Lyrics {
namespace {
namespace wf = winrt::Windows::Foundation;
namespace wmc = winrt::Windows::Media::Control;
namespace wss = winrt::Windows::Storage::Streams;
using wmc::GlobalSystemMediaTransportControlsSession;
using wmc::GlobalSystemMediaTransportControlsSessionManager;
using wmc::GlobalSystemMediaTransportControlsSessionMediaProperties;
using wmc::GlobalSystemMediaTransportControlsSessionPlaybackStatus;

constexpr qint64 kTicksToUnixEpochMs = 11644473600000LL;
constexpr int kPollIntervalMs = 250;
constexpr qint64 kArtworkLimitBytes = 8 * 1024 * 1024;
constexpr qint64 kSeekConfirmationSettleMs = 120;

QString toQString(const winrt::hstring &value) {
    return QString::fromWCharArray(value.c_str(), static_cast<int>(value.size()));
}
QString normalized(const QString &text) {
    return text.normalized(QString::NormalizationForm_KC).simplified().toCaseFolded();
}
QByteArray titleArtistIdentity(const TrackMetadata &metadata) {
    QStringList artists = metadata.artists;
    for (auto &artist : artists)
        artist = normalized(artist);
    artists.removeAll(QString());
    artists.removeDuplicates();
    artists.sort();
    return (normalized(metadata.title) + QChar(0x1f) + artists.join(QChar(0x1f))).toUtf8();
}
QString trackPathFor(const QByteArray &identity) {
    const auto digest = QCryptographicHash::hash(identity, QCryptographicHash::Sha1).left(12).toHex();
    return QStringLiteral("/org/lyriclinux/smtc/") + QString::fromLatin1(digest);
}
QString artworkKeyFor(const QByteArray &identity) {
    return QString::fromLatin1(QCryptographicHash::hash(identity, QCryptographicHash::Sha256).toHex());
}
QString extensionFor(const QByteArray &bytes) {
    if (bytes.startsWith("\x89PNG"))
        return QStringLiteral(".png");
    if (bytes.startsWith("\xFF\xD8\xFF"))
        return QStringLiteral(".jpg");
    if (bytes.size() > 12 && bytes.startsWith("RIFF") && bytes.mid(8, 4) == "WEBP")
        return QStringLiteral(".webp");
    if (bytes.startsWith("GIF8"))
        return QStringLiteral(".gif");
    return QStringLiteral(".img");
}
PlaybackState mapPlaybackState(GlobalSystemMediaTransportControlsSessionPlaybackStatus status, PlaybackState current) {
    switch (status) {
    case GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing:
        return PlaybackState::Playing;
    case GlobalSystemMediaTransportControlsSessionPlaybackStatus::Paused:
        return PlaybackState::Paused;
    case GlobalSystemMediaTransportControlsSessionPlaybackStatus::Stopped:
    case GlobalSystemMediaTransportControlsSessionPlaybackStatus::Closed:
        return PlaybackState::Stopped;
    // Changing/Opened can appear transiently while Spotify pauses or swaps
    // sessions; session removal owns teardown, not a blank lyric state.
    case GlobalSystemMediaTransportControlsSessionPlaybackStatus::Changing:
    case GlobalSystemMediaTransportControlsSessionPlaybackStatus::Opened:
        return current;
    default:
        return PlaybackState::Stopped;
    }
}

struct SessionEntry {
    GlobalSystemMediaTransportControlsSession session{nullptr};
    winrt::event_token mediaToken{};
    winrt::event_token timelineToken{};
    winrt::event_token playbackToken{};
    QString service;
    QString owner;
    quint64 generation = 0;
    quint64 trackEpoch = 0;
    quint64 clockGeneration = 0;
    quint64 latestSeekRequest = 0;
    quint64 latestTransportRequest = 0;
    QString trackId;
    QByteArray songIdentity;
    QString artworkKey;
    TrackMetadata metadata;
    PlaybackState state = PlaybackState::Stopped;
    double rate = 1.0;
    bool canControl = false;
    bool canSeek = false;
    bool canPlay = false;
    bool canPause = false;
    bool canGoPrevious = false;
    bool canGoNext = false;
    std::optional<qint64> durationMs;
    std::optional<qint64> lastTimelinePositionMs;
    std::optional<qint64> positionMs;
    std::optional<qint64> positionSampleTimeMs;
    std::optional<qint64> positionUncertaintyMs;
    bool positionDirty = false;
    bool positionFresh = false;
    bool emitted = false;
    PlayerSnapshot lastEmitted;
    std::optional<TransportRequest> pendingTransport;
};

PlayerSnapshot makeSnapshot(const SessionEntry &entry) {
    PlayerSnapshot snapshot;
    snapshot.serviceName = entry.service;
    snapshot.uniqueOwner = entry.owner;
    snapshot.connectionGeneration = entry.generation;
    snapshot.trackEpoch = entry.trackEpoch;
    snapshot.clockGeneration = entry.clockGeneration;
    snapshot.trackId = entry.trackId;
    snapshot.metadata = entry.metadata;
    snapshot.state = entry.state;
    snapshot.rate = entry.rate;
    snapshot.canControl = entry.canControl;
    snapshot.canSeek = entry.canSeek;
    snapshot.canPlay = entry.canPlay;
    snapshot.canPause = entry.canPause;
    snapshot.canGoPrevious = entry.canGoPrevious;
    snapshot.canGoNext = entry.canGoNext;
    snapshot.positionMs = entry.positionMs;
    snapshot.positionSampleTimeMs = entry.positionSampleTimeMs;
    snapshot.positionUncertaintyMs = entry.positionUncertaintyMs;
    return snapshot;
}
} // namespace

class SmtcWorker final : public QObject {
    Q_OBJECT
  public:
    using QObject::QObject;
    void begin();
    void shutdown();
    void recalibrate();
    void seek(const QString &service, const SeekRequest &request);
    void transport(const QString &service, const TransportRequest &request);
  signals:
    void snapshotReady(const Lyrics::PlayerSnapshot &snapshot, bool calibrated);
    void removed(const QString &service);
    void seekFinished(const Lyrics::SeekRequest &request, bool success, const QString &message);
    void transportFinished(const Lyrics::TransportRequest &request, bool success, const QString &message);

  private:
    struct PendingSeek {
        SeekRequest request;
        QString service;
        qint64 targetMs = 0;
        qint64 startedAt = 0;
        qint64 acknowledgedAt = 0;
        bool acknowledged = false;
    };
    void startManager();
    void sessionsChanged();
    void addSession(const QString &service, const GlobalSystemMediaTransportControlsSession &session);
    void removeSession(const QString &service);
    void refresh(const QString &service);
    void applyPlaybackInfo(SessionEntry &entry);
    void applyTimeline(SessionEntry &entry);
    void refreshMediaProperties(const QString &service);
    void applyMediaProperties(const QString &service,
                              const GlobalSystemMediaTransportControlsSessionMediaProperties &properties);
    void loadArtwork(const QString &service, const QString &key, const wss::IRandomAccessStreamReference &reference);
    void publish(SessionEntry &entry);
    void evaluateSeek(SessionEntry &entry);
    void finishSeek(bool success, const QString &message);
    void invalidateSeekFor(const QString &service, const QString &message);

    GlobalSystemMediaTransportControlsSessionManager m_manager{nullptr};
    winrt::event_token m_managerToken{};
    QHash<QString, SessionEntry> m_sessions;
    QTimer m_poll;
    std::optional<PendingSeek> m_pendingSeek;
    quint64 m_generationCounter = 0;
    bool m_started = false;
    bool m_apartmentInitialized = false;
};

void SmtcWorker::begin() {
    if (m_started)
        return;
    m_started = true;
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        m_apartmentInitialized = true;
    } catch (const winrt::hresult_error &error) {
        // COM is already initialized on this thread; reuse that apartment.
        qWarning("SMTC apartment reuse failed: %ls", error.message().c_str());
    }
    m_poll.setInterval(kPollIntervalMs);
    m_poll.setTimerType(Qt::CoarseTimer);
    connect(&m_poll, &QTimer::timeout, this, [this] {
        const qint64 now = monotonicNowMs();
        if (m_pendingSeek && now - m_pendingSeek->startedAt >= TimingPolicy::seekConfirmationTimeoutMs)
            finishSeek(false, QStringLiteral("未能确认播放器跳转，请重试"));
        for (auto it = m_sessions.cbegin(); it != m_sessions.cend(); ++it) {
            const bool seeking = m_pendingSeek && m_pendingSeek->service == it.key();
            if (it->state == PlaybackState::Playing || seeking)
                refresh(it.key());
        }
    });
    startManager();
}

void SmtcWorker::startManager() {
    try {
        GlobalSystemMediaTransportControlsSessionManager::RequestAsync().Completed(
            [this](const wf::IAsyncOperation<GlobalSystemMediaTransportControlsSessionManager> &operation,
                   wf::AsyncStatus status) {
                if (status != wf::AsyncStatus::Completed) {
                    qWarning("SMTC session manager unavailable (status %d)", static_cast<int>(status));
                    return;
                }
                GlobalSystemMediaTransportControlsSessionManager manager{nullptr};
                try {
                    manager = operation.GetResults();
                } catch (const winrt::hresult_error &error) {
                    qWarning("SMTC session manager failed: %ls", error.message().c_str());
                    return;
                }
                QMetaObject::invokeMethod(
                    this,
                    [this, manager] {
                        m_manager = manager;
                        m_managerToken = m_manager.SessionsChanged([this](auto const &, auto const &) {
                            QMetaObject::invokeMethod(this, [this] { sessionsChanged(); }, Qt::QueuedConnection);
                        });
                        sessionsChanged();
                        m_poll.start();
                    },
                    Qt::QueuedConnection);
            });
    } catch (const winrt::hresult_error &error) {
        qWarning("SMTC request failed: %ls", error.message().c_str());
    }
}

void SmtcWorker::sessionsChanged() {
    if (!m_manager)
        return;
    QSet<QString> live;
    try {
        for (const auto &session : m_manager.GetSessions()) {
            const QString service = toQString(session.SourceAppUserModelId());
            if (service.isEmpty() || live.contains(service))
                continue;
            live.insert(service);
            if (!m_sessions.contains(service))
                addSession(service, session);
        }
    } catch (const winrt::hresult_error &error) {
        qWarning("SMTC session enumeration failed: %ls", error.message().c_str());
        return;
    }
    const auto known = m_sessions.keys();
    for (const auto &service : known)
        if (!live.contains(service))
            removeSession(service);
}

void SmtcWorker::addSession(const QString &service, const GlobalSystemMediaTransportControlsSession &session) {
    SessionEntry entry;
    entry.session = session;
    entry.service = service;
    entry.generation = ++m_generationCounter;
    entry.owner = service + QLatin1Char('#') + QString::number(entry.generation);
    entry.mediaToken = session.MediaPropertiesChanged([this, service](auto const &, auto const &) {
        QMetaObject::invokeMethod(this, [this, service] { refreshMediaProperties(service); }, Qt::QueuedConnection);
    });
    entry.timelineToken = session.TimelinePropertiesChanged([this, service](auto const &, auto const &) {
        QMetaObject::invokeMethod(this, [this, service] { refresh(service); }, Qt::QueuedConnection);
    });
    entry.playbackToken = session.PlaybackInfoChanged([this, service](auto const &, auto const &) {
        QMetaObject::invokeMethod(this, [this, service] { refresh(service); }, Qt::QueuedConnection);
    });
    m_sessions.insert(service, entry);
    refresh(service);
    refreshMediaProperties(service);
}

void SmtcWorker::removeSession(const QString &service) {
    auto it = m_sessions.find(service);
    if (it == m_sessions.end())
        return;
    SessionEntry entry = it.value();
    invalidateSeekFor(service, QStringLiteral("播放器已退出，请重新点击歌词"));
    if (entry.pendingTransport)
        emit transportFinished(*entry.pendingTransport, false, QStringLiteral("播放器已切换，请重新操作"));
    try {
        if (entry.session) {
            entry.session.MediaPropertiesChanged(entry.mediaToken);
            entry.session.TimelinePropertiesChanged(entry.timelineToken);
            entry.session.PlaybackInfoChanged(entry.playbackToken);
        }
    } catch (const winrt::hresult_error &) {
    }
    m_sessions.erase(it);
    emit removed(service);
}

void SmtcWorker::refresh(const QString &service) {
    auto it = m_sessions.find(service);
    if (it == m_sessions.end() || !it->session)
        return;
    SessionEntry &entry = it.value();
    try {
        applyPlaybackInfo(entry);
        applyTimeline(entry);
    } catch (const winrt::hresult_error &) {
        // The source application restarted and invalidated this session object;
        // drop it and let the next enumeration re-add the live session.
        removeSession(service);
        QMetaObject::invokeMethod(this, [this] { sessionsChanged(); }, Qt::QueuedConnection);
        return;
    }
    evaluateSeek(entry);
    publish(entry);
}

void SmtcWorker::applyPlaybackInfo(SessionEntry &entry) {
    const auto info = entry.session.GetPlaybackInfo();
    const PlaybackState state = info ? mapPlaybackState(info.PlaybackStatus(), entry.state) : entry.state;
    wmc::GlobalSystemMediaTransportControlsSessionPlaybackControls controls{nullptr};
    if (info)
        controls = info.Controls();
    const bool canPlay = controls && controls.IsPlayEnabled();
    const bool canPause = controls && controls.IsPauseEnabled();
    const bool canPrevious = controls && controls.IsPreviousEnabled();
    const bool canNext = controls && controls.IsNextEnabled();
    const bool canSeek = controls && controls.IsPlaybackPositionEnabled();
    const bool canControl = canPlay || canPause || canPrevious || canNext || canSeek;
    double rate = 1.0;
    if (info) {
        const auto advertised = info.PlaybackRate();
        if (advertised) {
            const double value = advertised.Value();
            if (std::isfinite(value) && value > 0)
                rate = value;
        }
    }
    if (state != entry.state) {
        ++entry.clockGeneration;
        entry.positionDirty = true;
        if (state == PlaybackState::Stopped) {
            entry.positionMs.reset();
            entry.lastTimelinePositionMs.reset();
        }
    }
    entry.state = state;
    entry.rate = rate;
    entry.canPlay = canPlay;
    entry.canPause = canPause;
    entry.canGoPrevious = canPrevious;
    entry.canGoNext = canNext;
    entry.canSeek = canSeek;
    entry.canControl = canControl;
}

void SmtcWorker::applyTimeline(SessionEntry &entry) {
    const auto timeline = entry.session.GetTimelineProperties();
    const qint64 rawMs = timeline.Position().count() / 10000;
    const qint64 endMs = (timeline.EndTime() - timeline.StartTime()).count() / 10000;
    const std::optional<qint64> duration = endMs > 0 ? std::optional<qint64>(endMs) : std::nullopt;
    if (entry.durationMs != duration) {
        entry.durationMs = duration;
        entry.metadata.durationMs = duration;
        entry.positionDirty = true;
    }
    const bool changed = entry.positionDirty || !entry.lastTimelinePositionMs || *entry.lastTimelinePositionMs != rawMs;
    if (!changed)
        return;
    entry.positionDirty = false;
    entry.lastTimelinePositionMs = rawMs;
    qint64 sampleMs = rawMs;
    qint64 uncertainty = TimingPolicy::seekPositionToleranceMs;
    if (entry.state == PlaybackState::Playing) {
        // SMTC reports Position as of LastUpdatedTime; extrapolate to the read time
        // so a slow player timeline does not shift lyrics behind the audio.
        const qint64 updatedUnixMs =
            timeline.LastUpdatedTime().time_since_epoch().count() / 10000 - kTicksToUnixEpochMs;
        const qint64 age = QDateTime::currentMSecsSinceEpoch() - updatedUnixMs;
        if (age >= 0 && age <= 10000)
            sampleMs += static_cast<qint64>(static_cast<double>(age) * entry.rate);
        else
            uncertainty = kPollIntervalMs / 2;
    }
    entry.positionMs = sampleMs >= 0 ? std::optional<qint64>(sampleMs) : std::nullopt;
    entry.positionSampleTimeMs = monotonicNowMs();
    entry.positionUncertaintyMs = uncertainty;
    entry.positionFresh = true;
}

void SmtcWorker::refreshMediaProperties(const QString &service) {
    auto it = m_sessions.find(service);
    if (it == m_sessions.end() || !it->session)
        return;
    it->session.TryGetMediaPropertiesAsync().Completed(
        [this, service](const wf::IAsyncOperation<GlobalSystemMediaTransportControlsSessionMediaProperties> &operation,
                        wf::AsyncStatus status) {
            if (status != wf::AsyncStatus::Completed)
                return;
            GlobalSystemMediaTransportControlsSessionMediaProperties properties{nullptr};
            try {
                properties = operation.GetResults();
            } catch (const winrt::hresult_error &) {
                return;
            }
            QMetaObject::invokeMethod(
                this, [this, service, properties] { applyMediaProperties(service, properties); }, Qt::QueuedConnection);
        });
}

void SmtcWorker::applyMediaProperties(const QString &service,
                                      const GlobalSystemMediaTransportControlsSessionMediaProperties &properties) {
    auto it = m_sessions.find(service);
    if (it == m_sessions.end())
        return;
    SessionEntry &entry = it.value();
    TrackMetadata metadata;
    metadata.title = toQString(properties.Title()).trimmed();
    // Spotify and other SMTC apps may briefly publish empty properties while
    // pausing; keep the last complete song identity instead of treating it as
    // a new track with no lyrics.
    if (metadata.title.isEmpty() && !entry.metadata.title.trimmed().isEmpty())
        return;
    const QString artist = toQString(properties.Artist()).trimmed();
    if (!artist.isEmpty())
        metadata.artists = {artist};
    const QString album = toQString(properties.AlbumTitle()).trimmed();
    if (!album.isEmpty())
        metadata.album = album;
    metadata.durationMs = entry.durationMs;
    const QByteArray identity = titleArtistIdentity(metadata);
    const bool sameSong = !entry.songIdentity.isEmpty() && identity == entry.songIdentity;
    if (!sameSong) {
        ++entry.trackEpoch;
        ++entry.clockGeneration;
        entry.songIdentity = identity;
        entry.trackId = trackPathFor(identity);
        entry.positionMs.reset();
        entry.positionSampleTimeMs.reset();
        entry.positionUncertaintyMs.reset();
        entry.lastTimelinePositionMs.reset();
        entry.positionDirty = true;
        entry.metadata.artUrl = {};
        invalidateSeekFor(service, QStringLiteral("播放状态已改变，请重新点击歌词"));
    }
    metadata.artUrl = entry.metadata.artUrl;
    entry.metadata = metadata;
    const QString key = artworkKeyFor(identity);
    if (!key.isEmpty() && entry.artworkKey != key) {
        entry.artworkKey = key;
        if (const auto thumbnail = properties.Thumbnail())
            loadArtwork(service, key, thumbnail);
    }
    publish(entry);
}

void SmtcWorker::loadArtwork(const QString &service, const QString &key,
                             const wss::IRandomAccessStreamReference &reference) {
    try {
        reference.OpenReadAsync().Completed(
            [this, service, key](const wf::IAsyncOperation<wss::IRandomAccessStreamWithContentType> &operation,
                                 wf::AsyncStatus status) {
                if (status != wf::AsyncStatus::Completed)
                    return;
                wss::IRandomAccessStreamWithContentType stream{nullptr};
                try {
                    stream = operation.GetResults();
                } catch (const winrt::hresult_error &) {
                    return;
                }
                const qint64 size = static_cast<qint64>(stream.Size());
                if (size <= 0 || size > kArtworkLimitBytes)
                    return;
                auto reader = wss::DataReader(stream);
                reader.LoadAsync(static_cast<uint32_t>(size))
                    .Completed([this, service, key, reader](const auto &load, wf::AsyncStatus loadStatus) mutable {
                        if (loadStatus != wf::AsyncStatus::Completed)
                            return;
                        QByteArray bytes;
                        try {
                            std::vector<uint8_t> buffer(static_cast<size_t>(load.GetResults()));
                            reader.ReadBytes(winrt::array_view<uint8_t>(buffer));
                            bytes = QByteArray(reinterpret_cast<const char *>(buffer.data()),
                                               static_cast<qsizetype>(buffer.size()));
                        } catch (const winrt::hresult_error &) {
                            return;
                        }
                        reader.Close();
                        if (bytes.isEmpty())
                            return;
                        const QString directory = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) +
                                                  QStringLiteral("/smtc-artwork");
                        if (!QDir().mkpath(directory))
                            return;
                        const QString path = directory + QLatin1Char('/') + key + extensionFor(bytes);
                        QSaveFile file(path);
                        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
                            return;
                        QMetaObject::invokeMethod(
                            this,
                            [this, service, key, path] {
                                auto it = m_sessions.find(service);
                                if (it == m_sessions.end() || it->artworkKey != key)
                                    return;
                                it->metadata.artUrl = QUrl::fromLocalFile(path);
                                publish(*it);
                            },
                            Qt::QueuedConnection);
                    });
            });
    } catch (const winrt::hresult_error &) {
    }
}

void SmtcWorker::publish(SessionEntry &entry) {
    PlayerSnapshot next = makeSnapshot(entry);
    bool calibrated = entry.positionFresh;
    entry.positionFresh = false;
    if (entry.emitted) {
        const auto sampleTime = next.positionSampleTimeMs;
        const auto uncertainty = next.positionUncertaintyMs;
        next.positionSampleTimeMs = entry.lastEmitted.positionSampleTimeMs;
        next.positionUncertaintyMs = entry.lastEmitted.positionUncertaintyMs;
        if (next == entry.lastEmitted)
            return;
        next.positionSampleTimeMs = sampleTime;
        next.positionUncertaintyMs = uncertainty;
    }
    entry.lastEmitted = next;
    entry.emitted = true;
    emit snapshotReady(next, calibrated);
}

void SmtcWorker::evaluateSeek(SessionEntry &entry) {
    if (!m_pendingSeek || m_pendingSeek->service != entry.service || !m_pendingSeek->acknowledged)
        return;
    if (monotonicNowMs() - m_pendingSeek->acknowledgedAt < kSeekConfirmationSettleMs)
        return;
    const auto &request = m_pendingSeek->request;
    if (request.uniqueOwner != entry.owner || request.connectionGeneration != entry.generation ||
        request.trackEpoch != entry.trackEpoch || request.clockGeneration != entry.clockGeneration) {
        finishSeek(false, QStringLiteral("播放状态已改变，请重新点击歌词"));
        return;
    }
    if (entry.lastTimelinePositionMs &&
        std::abs(*entry.lastTimelinePositionMs - m_pendingSeek->targetMs) <= TimingPolicy::seekPositionToleranceMs)
        finishSeek(true, QStringLiteral("已跳转到所选歌词"));
}

void SmtcWorker::finishSeek(bool success, const QString &message) {
    if (!m_pendingSeek)
        return;
    const SeekRequest request = m_pendingSeek->request;
    m_pendingSeek.reset();
    emit seekFinished(request, success, message);
}

void SmtcWorker::invalidateSeekFor(const QString &service, const QString &message) {
    if (m_pendingSeek && m_pendingSeek->service == service)
        finishSeek(false, message);
}

void SmtcWorker::recalibrate() {
    if (m_pendingSeek)
        finishSeek(false, QStringLiteral("播放时间正在重新同步，请重新点击歌词"));
    for (auto it = m_sessions.begin(); it != m_sessions.end(); ++it) {
        ++it->clockGeneration;
        it->positionDirty = true;
        it->lastTimelinePositionMs.reset();
        refresh(it.key());
    }
}

void SmtcWorker::seek(const QString &service, const SeekRequest &request) {
    auto it = m_sessions.find(service);
    if (it == m_sessions.end()) {
        emit seekFinished(request, false, QStringLiteral("播放器或歌曲已改变，请重新点击歌词"));
        return;
    }
    SessionEntry &entry = it.value();
    auto reject = [&request, this](const QString &message) { emit seekFinished(request, false, message); };
    if (request.uniqueOwner != entry.owner || request.connectionGeneration != entry.generation ||
        request.trackEpoch != entry.trackEpoch || request.clockGeneration != entry.clockGeneration ||
        request.requestId == 0 || request.requestId <= entry.latestSeekRequest) {
        reject(QStringLiteral("播放状态已改变，请重新点击歌词"));
        return;
    }
    if (!entry.canControl || !entry.canSeek) {
        reject(QStringLiteral("当前播放器不支持歌词跳转"));
        return;
    }
    if (!isSeekableTrackPath(request.trackId) || request.trackId != entry.trackId) {
        reject(QStringLiteral("当前歌曲缺少有效标识，无法跳转"));
        return;
    }
    qint64 target = request.positionMs;
    if (entry.durationMs && *entry.durationMs > 0)
        target = qMin(target, *entry.durationMs);
    if (m_pendingSeek) {
        if (m_pendingSeek->request == request)
            return;
        finishSeek(false, QStringLiteral("已由新的歌词跳转请求替代"));
    }
    entry.latestSeekRequest = request.requestId;
    PendingSeek pending{request, service, target, monotonicNowMs(), 0, false};
    m_pendingSeek = pending;
    try {
        entry.session.TryChangePlaybackPositionAsync(target * 10000)
            .Completed([this, service, request](const wf::IAsyncOperation<bool> &operation, wf::AsyncStatus status) {
                bool success = false;
                if (status == wf::AsyncStatus::Completed) {
                    try {
                        success = operation.GetResults();
                    } catch (const winrt::hresult_error &) {
                    }
                }
                QMetaObject::invokeMethod(
                    this,
                    [this, service, request, success] {
                        if (!m_pendingSeek || m_pendingSeek->request != request)
                            return;
                        if (!success) {
                            finishSeek(false, QStringLiteral("播放器拒绝或未响应歌词跳转，请重试"));
                            return;
                        }
                        m_pendingSeek->acknowledged = true;
                        m_pendingSeek->acknowledgedAt = monotonicNowMs();
                        refresh(service);
                    },
                    Qt::QueuedConnection);
            });
    } catch (const winrt::hresult_error &) {
        finishSeek(false, QStringLiteral("播放器拒绝或未响应歌词跳转，请重试"));
    }
}

void SmtcWorker::transport(const QString &service, const TransportRequest &request) {
    auto it = m_sessions.find(service);
    if (it == m_sessions.end()) {
        emit transportFinished(request, false, QStringLiteral("播放器已改变或不支持此操作，请重新操作"));
        return;
    }
    SessionEntry &entry = it.value();
    const auto snapshot = makeSnapshot(entry);
    if (request.uniqueOwner != entry.owner || request.connectionGeneration != entry.generation ||
        request.requestId <= entry.latestTransportRequest || !supportsTransport(snapshot, request.action)) {
        emit transportFinished(request, false, QStringLiteral("播放器当前不支持此操作，请检查连接与播放状态"));
        return;
    }
    wf::IAsyncOperation<bool> operation{nullptr};
    switch (request.action) {
    case TransportAction::Previous:
        operation = entry.session.TrySkipPreviousAsync();
        break;
    case TransportAction::Play:
        operation = entry.session.TryPlayAsync();
        break;
    case TransportAction::Pause:
        operation = entry.session.TryPauseAsync();
        break;
    case TransportAction::Next:
        operation = entry.session.TrySkipNextAsync();
        break;
    }
    if (!operation) {
        emit transportFinished(request, false, QStringLiteral("播放器当前不支持此操作，请检查连接与播放状态"));
        return;
    }
    entry.latestTransportRequest = request.requestId;
    entry.pendingTransport = request;
    try {
        operation.Completed(
            [this, service, request](const wf::IAsyncOperation<bool> &completed, wf::AsyncStatus status) {
                bool success = false;
                if (status == wf::AsyncStatus::Completed) {
                    try {
                        success = completed.GetResults();
                    } catch (const winrt::hresult_error &) {
                    }
                }
                QMetaObject::invokeMethod(
                    this,
                    [this, service, request, success] {
                        auto it = m_sessions.find(service);
                        if (it == m_sessions.end() || !it->pendingTransport || *it->pendingTransport != request)
                            return;
                        it->pendingTransport.reset();
                        if (success)
                            refresh(service);
                        emit transportFinished(request, success,
                                               success ? QString()
                                                       : QStringLiteral("播放器拒绝或未响应操作，请检查播放器后重试"));
                    },
                    Qt::QueuedConnection);
            });
    } catch (const winrt::hresult_error &) {
        entry.pendingTransport.reset();
        emit transportFinished(request, false, QStringLiteral("播放器拒绝或未响应操作，请检查播放器后重试"));
    }
}

void SmtcWorker::shutdown() {
    m_poll.stop();
    if (m_manager) {
        try {
            m_manager.SessionsChanged(m_managerToken);
        } catch (const winrt::hresult_error &) {
        }
    }
    const auto services = m_sessions.keys();
    for (const auto &service : services)
        removeSession(service);
    m_manager = nullptr;
    m_pendingSeek.reset();
    if (m_apartmentInitialized) {
        winrt::uninit_apartment();
        m_apartmentInitialized = false;
    }
}

SmtcMediaSession::SmtcMediaSession(PlayerSelector *selector, QObject *parent)
    : MediaSessionBackend(parent), m_selector(selector) {
    qRegisterMetaType<Lyrics::PlayerSnapshot>();
    qRegisterMetaType<Lyrics::SeekRequest>();
    qRegisterMetaType<Lyrics::TransportRequest>();
    m_worker = new SmtcWorker;
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_worker, &SmtcWorker::snapshotReady, this,
            [this](const PlayerSnapshot &snapshot, bool calibrated) { m_selector->upsert(snapshot, calibrated); });
    connect(m_worker, &SmtcWorker::removed, m_selector, &PlayerSelector::remove);
    connect(m_worker, &SmtcWorker::seekFinished, this, &SmtcMediaSession::seekFinished);
    connect(m_worker, &SmtcWorker::transportFinished, this, &SmtcMediaSession::transportFinished);
    m_thread.start();
}

SmtcMediaSession::~SmtcMediaSession() {
    if (m_thread.isRunning()) {
        QMetaObject::invokeMethod(m_worker, [this] { m_worker->shutdown(); }, Qt::BlockingQueuedConnection);
        m_thread.quit();
        m_thread.wait();
    }
}

void SmtcMediaSession::start() {
    QMetaObject::invokeMethod(m_worker, [this] { m_worker->begin(); }, Qt::QueuedConnection);
}

void SmtcMediaSession::recalibrate() {
    QMetaObject::invokeMethod(m_worker, [this] { m_worker->recalibrate(); }, Qt::QueuedConnection);
}

void SmtcMediaSession::seekTo(const SeekRequest &request) {
    const auto selected = m_selector->selected();
    if (!selected || request.uniqueOwner != selected->uniqueOwner ||
        request.connectionGeneration != selected->connectionGeneration || request.trackEpoch != selected->trackEpoch ||
        request.clockGeneration != selected->clockGeneration) {
        emit seekFinished(request, false, QStringLiteral("播放器或歌曲已改变，请重新点击歌词"));
        return;
    }
    const QString service = selected->serviceName;
    QMetaObject::invokeMethod(
        m_worker, [this, service, request] { m_worker->seek(service, request); }, Qt::QueuedConnection);
}

void SmtcMediaSession::sendTransport(const TransportRequest &request) {
    const auto selected = m_selector->selected();
    if (!selected || request.selectionRevision != m_selector->selectionRevision() ||
        request.uniqueOwner != selected->uniqueOwner ||
        request.connectionGeneration != selected->connectionGeneration ||
        !supportsTransport(*selected, request.action)) {
        emit transportFinished(request, false, QStringLiteral("播放器已改变或不支持此操作，请重新操作"));
        return;
    }
    const QString service = selected->serviceName;
    QMetaObject::invokeMethod(
        m_worker, [this, service, request] { m_worker->transport(service, request); }, Qt::QueuedConnection);
}
} // namespace Lyrics

#include "smtcmediasession.moc"
