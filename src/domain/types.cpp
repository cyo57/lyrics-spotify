#include "types.h"
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

namespace Lyrics {
bool supportsTransport(const PlayerSnapshot &snapshot, TransportAction action) {
    if (snapshot.uniqueOwner.isEmpty() || !snapshot.canControl)
        return false;
    switch (action) {
    case TransportAction::Previous:
        return snapshot.canGoPrevious;
    case TransportAction::Play:
        return snapshot.canPlay;
    case TransportAction::Pause:
        return snapshot.canPause;
    case TransportAction::Next:
        return snapshot.canGoNext;
    }
    return false;
}

QString sourceName(Source source) {
    switch (source) {
    case Source::QQ:
        return QStringLiteral("QQ 音乐");
    case Source::NetEase:
        return QStringLiteral("网易云音乐");
    case Source::Local:
        return QStringLiteral("本地");
    }
    return {};
}

bool isSeekableTrackPath(const QString &trackId) {
    static const QRegularExpression pattern(QStringLiteral("\\A/(?:[A-Za-z0-9_]+(?:/[A-Za-z0-9_]+)*)?\\z"));
    return pattern.match(trackId).hasMatch() && trackId != QStringLiteral("/org/mpris/MediaPlayer2/TrackList/NoTrack");
}

bool hasLiveTrack(const PlayerSnapshot &snapshot) {
    return !snapshot.uniqueOwner.isEmpty() && !snapshot.metadata.title.trimmed().isEmpty() &&
           snapshot.state != PlaybackState::Stopped;
}

QString playerDisplayName(const QString &serviceName) {
    if (serviceName.startsWith(QStringLiteral("org.mpris.MediaPlayer2.")))
        return serviceName.section(u'.', 3);
    // SMTC reports an AUMID such as "Tencent.QQMusic_...!QQMusic"; prefer the
    // application id after '!' and drop the package family hash.
    QString name = serviceName;
    const qsizetype bang = name.indexOf(u'!');
    if (bang >= 0)
        name = name.mid(bang + 1);
    const qsizetype underscore = name.indexOf(u'_');
    if (underscore > 0)
        name.truncate(underscore);
    if (name.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive))
        name.chop(4);
    return name;
}

QByteArray recordingTuple(const TrackMetadata &metadata) {
    auto normalize = [](const QString &text) {
        return text.normalized(QString::NormalizationForm_KC).simplified().toCaseFolded();
    };
    QStringList artists;
    for (const auto &artist : metadata.artists) {
        const QString normalized = normalize(artist);
        if (!normalized.isEmpty())
            artists.append(normalized);
    }
    artists.removeDuplicates();
    artists.sort();
    QJsonArray artistArray;
    for (const auto &artist : artists)
        artistArray.append(artist);
    const QJsonArray key{1, normalize(metadata.title), artistArray,
                         metadata.album ? QJsonValue(normalize(*metadata.album)) : QJsonValue(),
                         metadata.durationMs ? QJsonValue(QString::number(*metadata.durationMs)) : QJsonValue()};
    return QJsonDocument(key).toJson(QJsonDocument::Compact);
}
QString recordingKey(const TrackMetadata &metadata) {
    return QString::fromLatin1(QCryptographicHash::hash(recordingTuple(metadata), QCryptographicHash::Sha256).toHex());
}
bool isMetadataEnrichment(const TrackMetadata &previous, const TrackMetadata &enriched) {
    auto copy = enriched;
    copy.album = previous.album;
    copy.durationMs = previous.durationMs;
    const bool knownArtist = std::any_of(previous.artists.cbegin(), previous.artists.cend(),
                                         [](const auto &artist) { return !artist.trimmed().isEmpty(); });
    const bool titleAndArtists =
        !previous.title.trimmed().isEmpty() && knownArtist && recordingTuple(previous) == recordingTuple(copy);
    const bool album = !previous.album || (enriched.album && *previous.album == *enriched.album);
    const bool duration = !previous.durationMs || previous.durationMs == enriched.durationMs;
    const bool source =
        previous.sourceUrl.isEmpty() || enriched.sourceUrl.isEmpty() || previous.sourceUrl == enriched.sourceUrl;
    return titleAndArtists && album && duration && source;
}
} // namespace Lyrics
