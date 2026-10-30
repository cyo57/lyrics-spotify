#include "neteaseprovider.h"
#include "lyrics/lyricparser.h"
#include "lyrics/textnormalizer.h"
#include "neteaseencoding.h"
#include "providerdecode.h"
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QUrlQuery>

namespace Lyrics {
NeteaseProvider::NeteaseProvider(QObject *parent, ProviderTransport *transport, ProviderPolicy policy)
    : ProviderAdapter(parent, transport, policy, 2) {}

std::optional<ProviderRequest> NeteaseProvider::encodedRequest(const QString &host, const QByteArray &path,
                                                               QJsonObject parameters) {
    const QString requestId = QStringLiteral("%1_%2")
                                  .arg(QDateTime::currentMSecsSinceEpoch())
                                  .arg(QRandomGenerator::global()->bounded(1000), 4, 10, QLatin1Char('0'));
    const QJsonObject header{{QStringLiteral("os"), QStringLiteral("android")},
                             {QStringLiteral("appver"), QStringLiteral("8.0.0")},
                             {QStringLiteral("versioncode"), QStringLiteral("140")},
                             {QStringLiteral("resolution"), QStringLiteral("1920x1080")},
                             {QStringLiteral("__csrf"), QString()},
                             {QStringLiteral("deviceId"), QString()},
                             {QStringLiteral("requestId"), requestId}};
    parameters.insert(QStringLiteral("header"),
                      QString::fromUtf8(QJsonDocument(header).toJson(QJsonDocument::Compact)));
    const auto encoded = NeteaseEncoding::eapi(path, QJsonDocument(parameters).toJson(QJsonDocument::Compact));
    if (encoded.isEmpty())
        return {};
    auto route = path;
    route.replace("/api/", "/eapi/");
    auto value =
        request(QUrl(QStringLiteral("https://%1%2").arg(host, QString::fromUtf8(route))), "https://music.163.com/");
    value.network.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    value.network.setRawHeader("Cookie", "os=android; appver=8.0.0; versioncode=140; __csrf=");
    value.body = "params=" + encoded;
    return value;
}

void NeteaseProvider::search(const TrackMetadata &track, const QString &keyword, const RequestContext &context) {
    const auto query = searchKeyword(track, keyword);
    const auto title = TextNormalizer::titleQuery(track);
    const auto fallback = keyword.trimmed().isEmpty() && query != title ? title : QString();
    searchQuery(query, fallback, context);
}
void NeteaseProvider::searchQuery(const QString &query, const QString &fallbackTitle, const RequestContext &context) {
    const QJsonObject parameters{{QStringLiteral("s"), query},
                                 {QStringLiteral("type"), QStringLiteral("1")},
                                 {QStringLiteral("limit"), QStringLiteral("20")},
                                 {QStringLiteral("offset"), QStringLiteral("0")},
                                 {QStringLiteral("total"), QStringLiteral("true")}};
    const auto value = encodedRequest(QStringLiteral("interface.music.163.com"), "/api/cloudsearch/pc", parameters);
    if (!value) {
        const SearchResult result{
            {}, ProviderError{ErrorCategory::UnsupportedFormat, QStringLiteral("NetEase request encoding failed"), {}}};
        QTimer::singleShot(0, this, [this, context, result] { emit searchFinished(context, result); });
        return;
    }
    perform(*value, [this, context, fallbackTitle](ProviderResponse response) {
        auto result = response.error ? SearchResult{{}, response.error} : decodeSearch(response.body);
        if (result.error)
            result.error->httpStatus = response.httpStatus;
        if (!result.error && result.candidates.isEmpty() && !fallbackTitle.isEmpty()) {
            searchQuery(fallbackTitle, {}, context);
            return;
        }
        emit searchFinished(context, result);
    });
}

SearchResult NeteaseProvider::decodeSearch(const QByteArray &payload) {
    SearchResult result;
    const auto object = ProviderDecode::object(payload, result.error);
    if (!object || !ProviderDecode::status(*object, 200, result.error))
        return result;
    const auto results = object->value(QStringLiteral("result"));
    if (!results.isObject()) {
        result.error = ProviderDecode::invalid(QStringLiteral("Missing NetEase search result"));
        return result;
    }
    const auto songs = results.toObject().value(QStringLiteral("songs"));
    if (songs.isUndefined() && results.toObject().value(QStringLiteral("songCount")).toInteger(-1) == 0)
        return result;
    if (!songs.isArray()) {
        result.error = ProviderDecode::invalid(QStringLiteral("Invalid NetEase song list"));
        return result;
    }
    for (const auto &song : songs.toArray()) {
        const auto item = song.toObject();
        LyricCandidate candidate;
        candidate.source = Source::NetEase;
        candidate.id = ProviderDecode::numericId(item.value(QStringLiteral("id")));
        candidate.metadata.title = item.value(QStringLiteral("name")).toString();
        if (candidate.id.isEmpty() || candidate.metadata.title.isEmpty()) {
            result.candidates.clear();
            result.error = ProviderDecode::invalid(QStringLiteral("Invalid NetEase song identity or title"));
            return result;
        }
        const auto artists =
            item.value(item.contains(QStringLiteral("ar")) ? QStringLiteral("ar") : QStringLiteral("artists"));
        if (!artists.isUndefined() && !artists.isArray()) {
            result.candidates.clear();
            result.error = ProviderDecode::invalid(QStringLiteral("Invalid NetEase artist list"));
            return result;
        }
        for (const auto &artist : artists.toArray()) {
            const auto name = artist.toObject().value(QStringLiteral("name")).toString();
            if (!name.isEmpty())
                candidate.metadata.artists.append(name);
        }
        const auto album =
            item.value(item.contains(QStringLiteral("al")) ? QStringLiteral("al") : QStringLiteral("album")).toObject();
        const auto albumName = album.value(QStringLiteral("name")).toString();
        if (!albumName.isEmpty())
            candidate.metadata.album = albumName;
        candidate.metadata.artUrl = QUrl(album.value(QStringLiteral("picUrl")).toString());
        const auto duration =
            item.value(item.contains(QStringLiteral("dt")) ? QStringLiteral("dt") : QStringLiteral("duration"));
        if (duration.isDouble() && duration.toInteger(-1) > 0 && duration.toInteger(-1) <= 86400000)
            candidate.metadata.durationMs = duration.toInteger();
        candidate.metadata.sourceUrl = QUrl(QStringLiteral("https://music.163.com/song?id=%1").arg(candidate.id));
        result.candidates.append(candidate);
    }
    return result;
}

void NeteaseProvider::fetch(const LyricCandidate &candidate, const RequestContext &context) {
    if (candidate.source != Source::NetEase || ProviderDecode::numericId(QJsonValue(candidate.id)).isEmpty()) {
        FetchResult result;
        result.error = ProviderDecode::invalid(QStringLiteral("Invalid NetEase numeric song reference"));
        QTimer::singleShot(0, this, [this, context, result] { emit fetchFinished(context, result); });
        return;
    }
    const QJsonObject parameters{
        {QStringLiteral("id"), candidate.id},         {QStringLiteral("cp"), QStringLiteral("false")},
        {QStringLiteral("lv"), QStringLiteral("0")},  {QStringLiteral("kv"), QStringLiteral("0")},
        {QStringLiteral("tv"), QStringLiteral("0")},  {QStringLiteral("rv"), QStringLiteral("0")},
        {QStringLiteral("yv"), QStringLiteral("0")},  {QStringLiteral("ytv"), QStringLiteral("0")},
        {QStringLiteral("yrv"), QStringLiteral("0")}, {QStringLiteral("csrf_token"), QString()}};
    const auto value = encodedRequest(QStringLiteral("interface3.music.163.com"), "/api/song/lyric/v1", parameters);
    if (!value) {
        const FetchResult result{
            {}, ProviderError{ErrorCategory::UnsupportedFormat, QStringLiteral("NetEase request encoding failed"), {}}};
        QTimer::singleShot(0, this, [this, context, result] { emit fetchFinished(context, result); });
        return;
    }
    perform(*value, [this, context, candidate](ProviderResponse response) {
        auto result = response.error ? FetchResult{{}, response.error} : decodeLyrics(response.body, candidate.id);
        if (result.error)
            result.error->httpStatus = response.httpStatus;
        emit fetchFinished(context, result);
    });
}

FetchResult NeteaseProvider::decodeLyrics(const QByteArray &payload, const QString &songId) {
    FetchResult result;
    result.document.source = Source::NetEase;
    result.document.sourceId = songId;
    const auto object = ProviderDecode::object(payload, result.error);
    if (!object || !ProviderDecode::status(*object, 200, result.error))
        return result;
    if (object->value(QStringLiteral("nolyric")).toBool()) {
        result.document.instrumental = true;
        return result;
    }
    if (object->value(QStringLiteral("uncollected")).toBool())
        return result;
    QHash<QString, QString> bodies;
    QStringList diagnostics;
    bool hasBody = false;
    for (const auto &key :
         {QStringLiteral("lrc"), QStringLiteral("tlyric"), QStringLiteral("yrc"), QStringLiteral("ytlrc")}) {
        const auto body = object->value(key);
        if (body.isUndefined() || body.isNull())
            continue;
        if (!body.isObject() || !body.toObject().value(QStringLiteral("lyric")).isString()) {
            if (key == QStringLiteral("tlyric") || key == QStringLiteral("ytlrc")) {
                diagnostics.append(QStringLiteral("NetEase %1 translation unavailable").arg(key));
                continue;
            }
            if (key == QStringLiteral("yrc") && bodies.contains(QStringLiteral("lrc"))) {
                diagnostics.append(QStringLiteral("NetEase optional YRC body unavailable"));
                continue;
            }
            result.error = ProviderDecode::invalid(QStringLiteral("Invalid NetEase %1 lyric body").arg(key));
            return result;
        }
        if (key == QStringLiteral("lrc") || key == QStringLiteral("yrc"))
            hasBody = true;
        bodies.insert(key, body.toObject().value(QStringLiteral("lyric")).toString());
    }
    if (!hasBody) {
        result.error = ProviderDecode::invalid(QStringLiteral("Missing NetEase lyric result"));
        return result;
    }
    result.document = LyricParser::parse(bodies.value(QStringLiteral("lrc")), bodies.value(QStringLiteral("tlyric")));
    bool malformed = result.document.timingMalformed;
    if (result.document.lines.isEmpty() && !bodies.value(QStringLiteral("yrc")).isEmpty()) {
        const auto translation = bodies.value(QStringLiteral("ytlrc")).isEmpty()
                                     ? bodies.value(QStringLiteral("tlyric"))
                                     : bodies.value(QStringLiteral("ytlrc"));
        auto yrc = LyricParser::parse(bodies.value(QStringLiteral("yrc")), translation, QStringLiteral("yrc"));
        malformed = malformed || yrc.timingMalformed;
        if (!yrc.lines.isEmpty())
            result.document = yrc;
    }
    if (malformed && result.document.lines.isEmpty()) {
        result.error = ProviderDecode::invalid(QStringLiteral("NetEase lyrics have malformed timing"));
        return result;
    }
    result.document.source = Source::NetEase;
    result.document.sourceId = songId;
    result.document.diagnostics.append(diagnostics);
    ProviderDecode::markInstrumental(result.document);
    return result;
}
} // namespace Lyrics
