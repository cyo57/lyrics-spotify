#include "qqmusicprovider.h"
#include "lyrics/lyricparser.h"
#include "lyrics/textnormalizer.h"
#include "providerdecode.h"
#include "qqqrcdecoder.h"
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QUrlQuery>
#include <QXmlStreamReader>
#include <QtConcurrentRun>

namespace Lyrics {
namespace {
bool validMid(const QString &mid) {
    static const QRegularExpression expression(QStringLiteral("^[a-zA-Z0-9]{1,128}$"));
    return expression.match(mid).hasMatch();
}
void provenance(FetchResult &result, const QString &mid) {
    result.document.source = Source::QQ;
    result.document.sourceId = mid;
}

std::optional<QString> numericBody(const QString &text, std::optional<ProviderError> &error) {
    static const QRegularExpression hexadecimal(QStringLiteral("^[0-9a-fA-F]+$"));
    QString decoded = text.trimmed();
    if (!decoded.isEmpty() && hexadecimal.match(decoded).hasMatch()) {
        QString message;
        const auto decrypted = QqQrcDecoder::decode(decoded.toLatin1(), message);
        if (!decrypted) {
            error = ProviderDecode::invalid(message);
            return {};
        }
        decoded = *decrypted;
    }
    if (!decoded.trimmed().startsWith(QLatin1Char('<')))
        return decoded;
    // QQ places literal newlines inside LyricContent attributes. XML readers
    // normalize those to spaces; encode them before reading to preserve timing lines.
    static const QRegularExpression attribute(QStringLiteral("LyricContent=\"([^\"]*)\""));
    auto attributes = attribute.globalMatch(decoded);
    QString preserved;
    qsizetype position = 0;
    while (attributes.hasNext()) {
        const auto match = attributes.next();
        preserved += decoded.mid(position, match.capturedStart(1) - position);
        auto value = match.captured(1);
        value.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        value.replace(QLatin1Char('\r'), QLatin1Char('\n'));
        value.replace(QLatin1Char('\n'), QStringLiteral("&#10;"));
        value.replace(QLatin1Char('\t'), QStringLiteral("&#9;"));
        preserved += value;
        position = match.capturedEnd(1);
    }
    preserved += decoded.mid(position);
    decoded = preserved;
    QXmlStreamReader xml(decoded);
    std::optional<QString> body;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement() && xml.name() == QStringLiteral("Lyric_1") &&
            xml.attributes().hasAttribute(QStringLiteral("LyricContent")))
            body = xml.attributes().value(QStringLiteral("LyricContent")).toString();
    }
    if (xml.hasError() || !body) {
        error = ProviderDecode::invalid(QStringLiteral("Invalid QQ decrypted QRC XML"));
        return {};
    }
    return body;
}
} // namespace

QqMusicProvider::QqMusicProvider(QObject *parent, ProviderTransport *transport, ProviderPolicy policy)
    : ProviderAdapter(parent, transport, policy, 2) {}

ProviderRequest QqMusicProvider::qqRequest(const QUrl &url) {
    auto value = request(url, "https://c.y.qq.com/");
    // Match the pinned reference's desktop HTTP headers; NetEase uses Android EAPI headers.
    value.network.setRawHeader("User-Agent", "Mozilla/5.0 (Windows NT 10.0; WOW64) AppleWebKit/537.36 "
                                             "(KHTML, like Gecko) Chrome/63.0.3239.132 Safari/537.36");
    return value;
}

void QqMusicProvider::cancelAll() {
    ++m_decodeEpoch;
    ProviderAdapter::cancelAll();
}

void QqMusicProvider::search(const TrackMetadata &track, const QString &keyword, const RequestContext &context) {
    const auto query = searchKeyword(track, keyword);
    const auto title = TextNormalizer::titleQuery(track);
    const auto fallback = keyword.trimmed().isEmpty() && query != title ? title : QString();
    searchQuery(query, fallback, context);
}

void QqMusicProvider::searchQuery(const QString &query, const QString &fallbackTitle, const RequestContext &context) {
    const QJsonObject parameters{{QStringLiteral("num_per_page"), 20},
                                 {QStringLiteral("page_num"), 1},
                                 {QStringLiteral("query"), query},
                                 {QStringLiteral("search_type"), 0}};
    const QJsonObject operation{{QStringLiteral("method"), QStringLiteral("DoSearchForQQMusicDesktop")},
                                {QStringLiteral("module"), QStringLiteral("music.search.SearchCgiService")},
                                {QStringLiteral("param"), parameters}};
    auto value = qqRequest(QUrl(QStringLiteral("https://u.y.qq.com/cgi-bin/musicu.fcg")));
    value.network.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json; charset=utf-8"));
    value.body = QJsonDocument(QJsonObject{{QStringLiteral("req_1"), operation}}).toJson(QJsonDocument::Compact);
    perform(value, [this, context, fallbackTitle](ProviderResponse response) {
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

SearchResult QqMusicProvider::decodeSearch(const QByteArray &payload) {
    SearchResult result;
    auto object = ProviderDecode::object(payload, result.error);
    if (!object || !ProviderDecode::status(*object, 0, result.error))
        return result;
    const auto request = object->value(QStringLiteral("req_1"));
    if (!request.isObject()) {
        result.error = ProviderDecode::invalid(QStringLiteral("Missing QQ search request result"));
        return result;
    }
    const auto requestObject = request.toObject();
    if (!ProviderDecode::status(requestObject, 0, result.error))
        return result;
    const auto songs = requestObject.value(QStringLiteral("data"))
                           .toObject()
                           .value(QStringLiteral("body"))
                           .toObject()
                           .value(QStringLiteral("song"))
                           .toObject()
                           .value(QStringLiteral("list"));
    if (!songs.isArray()) {
        result.error = ProviderDecode::invalid(QStringLiteral("Missing QQ song list"));
        return result;
    }
    for (const auto &song : songs.toArray()) {
        const auto item = song.toObject();
        LyricCandidate candidate;
        candidate.source = Source::QQ;
        candidate.id = item.value(QStringLiteral("mid")).toString();
        candidate.secondaryId = ProviderDecode::numericId(item.value(QStringLiteral("id")));
        candidate.metadata.title = ProviderDecode::entities(item.value(QStringLiteral("title")).toString());
        if (!validMid(candidate.id) || candidate.metadata.title.isEmpty()) {
            result.candidates.clear();
            result.error = ProviderDecode::invalid(QStringLiteral("Invalid QQ song identity or title"));
            return result;
        }
        const auto artists = item.value(QStringLiteral("singer"));
        if (!artists.isUndefined() && !artists.isArray()) {
            result.candidates.clear();
            result.error = ProviderDecode::invalid(QStringLiteral("Invalid QQ artist list"));
            return result;
        }
        for (const auto &artist : artists.toArray()) {
            const auto name = ProviderDecode::entities(artist.toObject().value(QStringLiteral("name")).toString());
            if (!name.isEmpty())
                candidate.metadata.artists.append(name);
        }
        const auto album = item.value(QStringLiteral("album")).toObject();
        const auto albumName = album.value(QStringLiteral("name")).toString();
        if (!albumName.isEmpty())
            candidate.metadata.album = ProviderDecode::entities(albumName);
        const auto albumMid = album.value(QStringLiteral("mid")).toString();
        if (validMid(albumMid))
            candidate.metadata.artUrl =
                QUrl(QStringLiteral("https://y.gtimg.cn/music/photo_new/T002R300x300M000%1.jpg").arg(albumMid));
        const auto duration = item.value(QStringLiteral("interval"));
        if (duration.isDouble() && duration.toInteger(-1) > 0 && duration.toInteger(-1) <= 86400)
            candidate.metadata.durationMs = duration.toInteger() * 1000;
        candidate.metadata.sourceUrl = QUrl(QStringLiteral("https://y.qq.com/n/ryqq/songDetail/%1").arg(candidate.id));
        result.candidates.append(candidate);
    }
    return result;
}

void QqMusicProvider::fetch(const LyricCandidate &candidate, const RequestContext &context) {
    if (candidate.source != Source::QQ || !validMid(candidate.id)) {
        FetchResult result;
        result.error = ProviderDecode::invalid(QStringLiteral("Invalid QQ song-mid reference"));
        QTimer::singleShot(0, this, [this, context, result] { emit fetchFinished(context, result); });
        return;
    }
    auto value = qqRequest(QUrl(QStringLiteral("https://c.y.qq.com/lyric/fcgi-bin/fcg_query_lyric_new.fcg")));
    value.network.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    QUrlQuery form;
    form.addQueryItem(QStringLiteral("songmid"), candidate.id);
    form.addQueryItem(QStringLiteral("g_tk"), QStringLiteral("5381"));
    form.addQueryItem(QStringLiteral("format"), QStringLiteral("json"));
    form.addQueryItem(QStringLiteral("inCharset"), QStringLiteral("utf8"));
    form.addQueryItem(QStringLiteral("outCharset"), QStringLiteral("utf8"));
    form.addQueryItem(QStringLiteral("platform"), QStringLiteral("yqq"));
    form.addQueryItem(QStringLiteral("needNewCode"), QStringLiteral("0"));
    value.body = form.query(QUrl::FullyEncoded).toUtf8();
    perform(value, [this, context, candidate](ProviderResponse response) {
        auto result = response.error ? FetchResult{{}, response.error} : decodeLyrics(response.body, candidate.id);
        if (result.error)
            result.error->httpStatus = response.httpStatus;
        if (!result.error && !result.document.instrumental &&
            (result.document.lines.isEmpty() || result.document.rawTranslation.trimmed().isEmpty()) &&
            !ProviderDecode::numericId(QJsonValue(candidate.secondaryId)).isEmpty()) {
            fetchNumeric(candidate, context, result);
            return;
        }
        emit fetchFinished(context, result);
    });
}

FetchResult QqMusicProvider::decodeLyrics(const QByteArray &payload, const QString &songMid) {
    FetchResult result;
    provenance(result, songMid);
    const auto object = ProviderDecode::object(payload, result.error, "MusicJsonCallback_lrc");
    if (!object || !ProviderDecode::status(*object, 0, result.error))
        return result;
    const auto original = ProviderDecode::base64(object->value(QStringLiteral("lyric")), result.error);
    if (!original)
        return result;
    QString translation;
    std::optional<ProviderError> translationError;
    if (object->contains(QStringLiteral("trans")) && !object->value(QStringLiteral("trans")).isNull()) {
        const auto decoded = ProviderDecode::base64(object->value(QStringLiteral("trans")), translationError);
        if (decoded)
            translation = *decoded;
    }
    result.document = LyricParser::parse(*original, translation);
    if (result.document.timingMalformed && result.document.lines.isEmpty()) {
        result.error = ProviderDecode::invalid(QStringLiteral("QQ LRC has malformed timing"));
        return result;
    }
    if (translationError)
        result.document.diagnostics.append(
            QStringLiteral("QQ translation unavailable: %1").arg(translationError->message));
    ProviderDecode::markInstrumental(result.document);
    provenance(result, songMid);
    return result;
}

void QqMusicProvider::fetchNumeric(const LyricCandidate &candidate, const RequestContext &context,
                                   const FetchResult &primary) {
    auto value = qqRequest(QUrl(QStringLiteral("https://c.y.qq.com/qqmusic/fcgi-bin/lyric_download.fcg")));
    value.network.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    QUrlQuery form;
    form.addQueryItem(QStringLiteral("musicid"), candidate.secondaryId);
    form.addQueryItem(QStringLiteral("version"), QStringLiteral("15"));
    form.addQueryItem(QStringLiteral("miniversion"), QStringLiteral("82"));
    form.addQueryItem(QStringLiteral("lrctype"), QStringLiteral("4"));
    value.body = form.query(QUrl::FullyEncoded).toUtf8();
    perform(value, [this, context, candidate, primary](ProviderResponse response) {
        const auto epoch = m_decodeEpoch;
        auto *watcher = new QFutureWatcher<FetchResult>(this);
        connect(watcher, &QFutureWatcher<FetchResult>::finished, this, [this, context, primary, watcher, epoch] {
            auto result = watcher->result();
            watcher->deleteLater();
            if (epoch != m_decodeEpoch)
                result.error = ProviderError{ErrorCategory::Canceled, QStringLiteral("QQ lyric decoding canceled"), {}};
            if (result.error && result.error->category == ErrorCategory::Canceled) {
                emit fetchFinished(context, result);
                return;
            }
            if (!primary.document.lines.isEmpty()) {
                auto preserved = primary;
                if (!result.error && !result.document.rawTranslation.trimmed().isEmpty()) {
                    preserved.document = LyricParser::parse(primary.document.rawOriginal,
                                                            result.document.rawTranslation, primary.document.rawFormat);
                    preserved.document.source = primary.document.source;
                    preserved.document.sourceId = primary.document.sourceId;
                    preserved.document.diagnostics.append(primary.document.diagnostics);
                    preserved.document.diagnostics.append(result.document.diagnostics);
                } else if (result.error) {
                    preserved.document.diagnostics.append(
                        QStringLiteral("QQ numeric fallback unavailable: %1").arg(result.error->message));
                }
                emit fetchFinished(context, preserved);
            } else if (result.error && !primary.document.plainText.isEmpty()) {
                auto preserved = primary;
                preserved.document.diagnostics.append(
                    QStringLiteral("QQ numeric fallback unavailable: %1").arg(result.error->message));
                emit fetchFinished(context, preserved);
            } else {
                emit fetchFinished(context, result);
            }
        });
        watcher->setFuture(QtConcurrent::run([response = std::move(response), id = candidate.id] {
            auto result = response.error ? FetchResult{{}, response.error} : decodeNumericLyrics(response.body, id);
            if (result.error)
                result.error->httpStatus = response.httpStatus;
            return result;
        }));
    });
}

FetchResult QqMusicProvider::decodeNumericLyrics(const QByteArray &payload, const QString &songMid) {
    FetchResult result;
    provenance(result, songMid);
    QStringDecoder utf8(QStringDecoder::Utf8);
    QString xml = utf8(payload);
    if (utf8.hasError()) {
        result.error = ProviderDecode::invalid(QStringLiteral("QQ numeric lyric envelope is not UTF-8"));
        return result;
    }
    xml = xml.trimmed();
    if (xml.startsWith(QStringLiteral("<!--")) && xml.endsWith(QStringLiteral("-->")))
        xml = xml.mid(4, xml.size() - 7).trimmed();
    // The legacy response includes <miniversion="1" />; remove only this known invalid tag shape.
    static const QRegularExpression malformed(QStringLiteral("<miniversion=\"[^\"]*\"\\s*/>"));
    xml.remove(malformed);
    QXmlStreamReader reader(xml);
    QHash<QString, QString> content;
    bool validStatus = false;
    while (!reader.atEnd()) {
        reader.readNext();
        if (!reader.isStartElement())
            continue;
        const auto name = reader.name().toString();
        if (name == QStringLiteral("result")) {
            const auto status = reader.readElementText();
            validStatus = status == QStringLiteral("0");
            if (!validStatus) {
                result.error = ProviderError{
                    ErrorCategory::ProviderRejected, QStringLiteral("QQ numeric lyric request rejected"), {}};
                return result;
            }
        } else if (name == QStringLiteral("content") || name == QStringLiteral("contentts")) {
            content.insert(name, reader.readElementText());
        }
    }
    if (reader.hasError() || !validStatus || !content.contains(QStringLiteral("content"))) {
        result.error = ProviderDecode::invalid(QStringLiteral("Invalid QQ numeric lyric envelope"));
        return result;
    }
    const auto original = numericBody(content.value(QStringLiteral("content")), result.error);
    if (!original)
        return result;
    std::optional<ProviderError> translationError;
    const auto translation = numericBody(content.value(QStringLiteral("contentts")), translationError);
    const QString format = QRegularExpression(QStringLiteral("\\[\\d+,[^\\]]*\\]")).match(*original).hasMatch()
                               ? QStringLiteral("qrc")
                               : QStringLiteral("lrc");
    result.document = LyricParser::parse(*original, translation.value_or(QString()), format);
    if (result.document.timingMalformed && result.document.lines.isEmpty()) {
        result.error = ProviderDecode::invalid(QStringLiteral("QQ numeric lyric has malformed timing"));
        return result;
    }
    if (translationError)
        result.document.diagnostics.append(
            QStringLiteral("QQ numeric translation unavailable: %1").arg(translationError->message));
    ProviderDecode::markInstrumental(result.document);
    provenance(result, songMid);
    return result;
}
} // namespace Lyrics
