#pragma once

#include <QMetaType>
#include <QStringList>
#include <QUrl>
#include <QVector>
#include <optional>

namespace Lyrics {
enum class Source { QQ, NetEase, Local };
enum class PlaybackState { Stopped, Paused, Playing };
enum class TransportAction { Previous, Play, Pause, Next };
enum class ErrorCategory {
    Transport,
    Timeout,
    RateLimited,
    ProviderRejected,
    InvalidPayload,
    UnsupportedFormat,
    Canceled
};

struct TrackMetadata {
    QString title;
    QStringList artists;
    std::optional<QString> album;
    std::optional<qint64> durationMs;
    QUrl artUrl;
    QUrl sourceUrl;
    bool operator==(const TrackMetadata &) const = default;
};

struct PlayerSnapshot {
    QString serviceName;
    QString uniqueOwner;
    quint64 connectionGeneration = 0;
    quint64 trackEpoch = 0;
    quint64 clockGeneration = 0;
    QString trackId;
    TrackMetadata metadata;
    PlaybackState state = PlaybackState::Stopped;
    double rate = 1.0;
    bool canControl = false;
    bool canSeek = false;
    bool canPlay = false;
    bool canPause = false;
    bool canGoPrevious = false;
    bool canGoNext = false;
    std::optional<qint64> positionMs;
    std::optional<qint64> positionSampleTimeMs;
    std::optional<qint64> positionUncertaintyMs;
    bool operator==(const PlayerSnapshot &) const = default;
};

struct TransportRequest {
    QString uniqueOwner;
    quint64 connectionGeneration = 0;
    quint64 selectionRevision = 0;
    quint64 requestId = 0;
    TransportAction action = TransportAction::Play;
    bool operator==(const TransportRequest &) const = default;
};
bool supportsTransport(const PlayerSnapshot &snapshot, TransportAction action);

struct SeekRequest {
    QString uniqueOwner;
    quint64 connectionGeneration = 0;
    quint64 trackEpoch = 0;
    quint64 clockGeneration = 0;
    quint64 requestId = 0;
    QString trackId;
    qint64 positionMs = 0;
    bool operator==(const SeekRequest &) const = default;
};

struct RequestContext {
    QString uniqueOwner;
    quint64 connectionGeneration = 0;
    quint64 trackEpoch = 0;
    quint64 selectionRevision = 0;
    quint64 requestId = 0;
    bool operator==(const RequestContext &) const = default;
};

struct LyricCandidate {
    Source source = Source::Local;
    QString id;
    QString secondaryId;
    TrackMetadata metadata;
    double score = 0;
    QStringList reasons;
    bool highConfidence = false;
};

struct LyricLineGroup {
    qint64 startMs = 0;
    std::optional<qint64> endMs;
    QStringList original;
    QStringList translation;
};

struct LyricDocument {
    int version = 1;
    Source source = Source::Local;
    QString sourceId;
    QString rawFormat;
    QString rawOriginal;
    QString rawTranslation;
    QVector<LyricLineGroup> lines;
    QString plainText;
    bool instrumental = false;
    bool timingMalformed = false;
    QStringList diagnostics;
};

struct ProviderError {
    ErrorCategory category = ErrorCategory::Transport;
    QString message;
    std::optional<int> httpStatus;
};
struct SearchResult {
    QVector<LyricCandidate> candidates;
    std::optional<ProviderError> error;
};
struct FetchResult {
    LyricDocument document;
    std::optional<ProviderError> error;
};
QString sourceName(Source source);
bool isSeekableTrackPath(const QString &trackId);
// A player snapshot that can drive lyric lookup/display. Paused still counts;
// Stopped, removed sessions and blank metadata are transient detached states.
bool hasLiveTrack(const PlayerSnapshot &snapshot);
// Human-readable player name for both MPRIS service names and Windows SMTC
// source app user model IDs. Never used as an identity key.
QString playerDisplayName(const QString &serviceName);
QByteArray recordingTuple(const TrackMetadata &metadata);
QString recordingKey(const TrackMetadata &metadata);
bool isMetadataEnrichment(const TrackMetadata &previous, const TrackMetadata &enriched);
} // namespace Lyrics

Q_DECLARE_METATYPE(Lyrics::PlayerSnapshot)
Q_DECLARE_METATYPE(Lyrics::SeekRequest)
Q_DECLARE_METATYPE(Lyrics::TransportRequest)
Q_DECLARE_METATYPE(Lyrics::RequestContext)
Q_DECLARE_METATYPE(Lyrics::SearchResult)
Q_DECLARE_METATYPE(Lyrics::FetchResult)
