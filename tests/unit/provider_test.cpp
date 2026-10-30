#include "providers/neteaseencoding.h"
#include "providers/neteaseprovider.h"
#include "providers/qqmusicprovider.h"
#include "providers/qqqrcdecoder.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <memory>
#include <openssl/evp.h>

using namespace Lyrics;

namespace {
const QByteArray qqSearch =
    R"JSON({"code":0,"req_1":{"code":0,"data":{"body":{"song":{"list":[{"id":42,"mid":"testMid42","title":"合成 (Live)","singer":[{"name":"甲"},{"name":"乙"}],"album":{"name":"测试专辑","mid":"album42"},"interval":223}]}}}}})JSON";
const QByteArray neteaseSearch =
    R"({"code":200,"result":{"songCount":1,"songs":[{"id":35847388,"name":"Synthetic","ar":[{"name":"Artist"}],"al":{"name":"Album"},"dt":295502}]}})";

QByteArray qqLyrics(const QString &original, const QString &translation = {}) {
    return QJsonDocument(QJsonObject{{QStringLiteral("code"), 0},
                                     {QStringLiteral("lyric"), QString::fromLatin1(original.toUtf8().toBase64())},
                                     {QStringLiteral("trans"), QString::fromLatin1(translation.toUtf8().toBase64())}})
        .toJson(QJsonDocument::Compact);
}
RequestContext context() {
    return {QStringLiteral(":test.42"), 11, 12, 13, 14};
}

class FakeTransport : public ProviderTransport {
  public:
    QHash<quint64, Callback> callbacks;
    QVector<ProviderRequest> requests;
    QVector<quint64> canceled;
    quint64 next = 0;
    quint64 send(const ProviderRequest &request, Callback callback) override {
        requests.append(request);
        callbacks.insert(++next, std::move(callback));
        return next;
    }
    void cancel(quint64 token) override {
        canceled.append(token);
    }
    void complete(quint64 token, ProviderResponse response) {
        const auto callback = callbacks.take(token);
        QTimer::singleShot(0, this, [callback, response] { callback(response); });
    }
};

ProviderResponse successful(const QByteArray &body) {
    return {body, {}, 200, {}};
}

QByteArray syntheticQrc() {
    QFile file(QStringLiteral(PROVIDER_FIXTURE_DIR "/qq-qrc-synthetic.hex"));
    return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed() : QByteArray();
}
QJsonObject neteaseRequestParameters(const ProviderRequest &request) {
    // Independent test inspection of the actual EAPI frame sent to transport.
    const auto encrypted = QByteArray::fromHex(request.body.mid(7));
    using Context = std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)>;
    Context context(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
    constexpr unsigned char key[] = "e82ckenh8dichen8";
    if (!context || !EVP_DecryptInit_ex(context.get(), EVP_aes_128_ecb(), nullptr, key, nullptr))
        return {};
    QByteArray plaintext(encrypted.size() + EVP_MAX_BLOCK_LENGTH, Qt::Uninitialized);
    int length = 0, tail = 0;
    auto *output = reinterpret_cast<unsigned char *>(plaintext.data());
    if (!EVP_DecryptUpdate(context.get(), output, &length,
                           reinterpret_cast<const unsigned char *>(encrypted.constData()), int(encrypted.size())) ||
        !EVP_DecryptFinal_ex(context.get(), output + length, &tail))
        return {};
    plaintext.resize(length + tail);
    const QByteArray separator = "-36cd479b6b5-";
    const auto start = plaintext.indexOf(separator) + separator.size();
    const auto end = plaintext.lastIndexOf(separator);
    return start > separator.size() && end > start ? QJsonDocument::fromJson(plaintext.mid(start, end - start)).object()
                                                   : QJsonObject{};
}
QString qqRequestQuery(const ProviderRequest &request) {
    return QJsonDocument::fromJson(request.body)
        .object()
        .value(QStringLiteral("req_1"))
        .toObject()
        .value(QStringLiteral("param"))
        .toObject()
        .value(QStringLiteral("query"))
        .toString();
}
} // namespace

class ProviderTest : public QObject {
    Q_OBJECT
  private slots:
    void identitiesAndDurationUnits() {
        const auto qq = QqMusicProvider::decodeSearch(qqSearch);
        QVERIFY(!qq.error);
        QCOMPARE(qq.candidates.size(), 1);
        QCOMPARE(qq.candidates[0].source, Source::QQ);
        QCOMPARE(qq.candidates[0].id, QStringLiteral("testMid42"));
        QCOMPARE(qq.candidates[0].secondaryId, QStringLiteral("42"));
        QCOMPARE(qq.candidates[0].metadata.durationMs.value(), 223000);
        QCOMPARE(qq.candidates[0].metadata.title, QStringLiteral("合成 (Live)"));
        QCOMPARE(qq.candidates[0].metadata.artists.size(), 2);
        const auto netease = NeteaseProvider::decodeSearch(neteaseSearch);
        QVERIFY(!netease.error);
        QCOMPARE(netease.candidates[0].id, QStringLiteral("35847388"));
        QCOMPARE(netease.candidates[0].metadata.durationMs.value(), 295502);
        QVERIFY(netease.candidates[0].secondaryId.isEmpty());
    }

    void malformedResponsesAreFailures() {
        for (const auto &payload :
             {QByteArray("no json"), QByteArray("[]"), QByteArray("{}"), QByteArray("{\"code\":0}")})
            QVERIFY(QqMusicProvider::decodeSearch(payload).error.has_value());
        const auto invalidBase64 =
            QqMusicProvider::decodeLyrics(R"({"code":0,"lyric":"%%invalid"})", QStringLiteral("testMid42"));
        QVERIFY(invalidBase64.error);
        QCOMPARE(invalidBase64.error->category, ErrorCategory::InvalidPayload);
        const auto rejected = NeteaseProvider::decodeLyrics(R"({"code":403,"message":"denied"})", QStringLiteral("42"));
        QVERIFY(rejected.error);
        QCOMPARE(rejected.error->category, ErrorCategory::ProviderRejected);
        QVERIFY(NeteaseProvider::decodeLyrics(R"({"code":200,"lrc":{"lyric":42}})", QStringLiteral("42")).error);
        QVERIFY(NeteaseProvider::decodeLyrics(R"({"code":200})", QStringLiteral("42")).error);
        QVERIFY(QqMusicProvider::decodeLyrics("MusicJsonCallback_lrc({\"code\":0}", QStringLiteral("mid")).error);
        QVERIFY(NeteaseProvider::decodeSearch(QByteArray("{\"code\":200,\"result\":{\"name\":\"") + char(0xff) + "\"}}")
                    .error);
    }

    void emptyAndInstrumentalRemainSuccess() {
        const auto emptyQq = QqMusicProvider::decodeLyrics(qqLyrics(QString()), QStringLiteral("mid"));
        QVERIFY(!emptyQq.error);
        QVERIFY(emptyQq.document.lines.isEmpty());
        const auto emptyNe = NeteaseProvider::decodeLyrics(R"({"code":200,"uncollected":true})", QStringLiteral("42"));
        QVERIFY(!emptyNe.error);
        QVERIFY(!emptyNe.document.instrumental);
        const auto instrumental = NeteaseProvider::decodeLyrics(R"({"code":200,"nolyric":true})", QStringLiteral("42"));
        QVERIFY(!instrumental.error);
        QVERIFY(instrumental.document.instrumental);
        const auto qqInstrumental = QqMusicProvider::decodeLyrics(
            qqLyrics(QStringLiteral("[00:00.00]此歌曲为没有填词的纯音乐，请您欣赏")), QStringLiteral("mid"));
        QVERIFY(!qqInstrumental.error);
        QVERIFY(qqInstrumental.document.instrumental);
        QVERIFY(qqInstrumental.document.lines.isEmpty());
        const auto zeroSearch = NeteaseProvider::decodeSearch(R"({"code":200,"result":{"songCount":0}})");
        QVERIFY(!zeroSearch.error);
        QVERIFY(zeroSearch.candidates.isEmpty());
        QVERIFY(!QqMusicProvider::decodeSearch(R"({"code":0,"req_1":{"code":0,"data":{"body":{"song":{"list":[]}}}}})")
                     .error);
    }

    void timelineTranslationAndProvenance() {
        const auto encoded = qqLyrics(QStringLiteral("[00:01.00]合成 &amp; 原文\n[00:02.00]Second"),
                                      QStringLiteral("[00:02.04]译文\n[00:08.00]无对应原文"));
        const auto qq =
            QqMusicProvider::decodeLyrics("MusicJsonCallback_lrc(" + encoded + ");", QStringLiteral("mid42"));
        QVERIFY(!qq.error);
        QCOMPARE(qq.document.source, Source::QQ);
        QCOMPARE(qq.document.sourceId, QStringLiteral("mid42"));
        QCOMPARE(qq.document.lines.size(), 2);
        QCOMPARE(qq.document.lines[0].startMs, 1000);
        QCOMPARE(qq.document.lines[0].original[0], QStringLiteral("合成 & 原文"));
        QVERIFY(qq.document.lines[0].translation.isEmpty());
        QCOMPARE(qq.document.lines[1].translation[0], QStringLiteral("译文"));
        const auto yrc = NeteaseProvider::decodeLyrics(
            R"({"code":200,"lrc":{"lyric":""},"yrc":{"lyric":"[1000,500](1000,500,0)Synthetic\n[2000,800](2000,800,0)Second"},"ytlrc":{"lyric":"[00:02.00]Translation"}})",
            QStringLiteral("42"));
        QVERIFY(!yrc.error);
        QCOMPARE(yrc.document.source, Source::NetEase);
        QCOMPARE(yrc.document.sourceId, QStringLiteral("42"));
        QCOMPARE(yrc.document.rawFormat, QStringLiteral("yrc"));
        QCOMPARE(yrc.document.lines.size(), 2);
        QCOMPARE(yrc.document.lines[0].endMs.value(), 1500);
        QCOMPARE(yrc.document.lines[1].translation[0], QStringLiteral("Translation"));
    }

    void eapiKnownVector() {
        // Independently generated with Python cryptography AES/PKCS7 + hashlib MD5.
        QCOMPARE(
            NeteaseEncoding::eapi("/api/test", QStringLiteral("{\"id\":\"42\",\"s\":\"合成\"}").toUtf8()),
            QByteArray(
                "4DC723619A991588865191FD2F319BADCC2BE5DABD293A7DD1152DA6FDEC62B5FE84563609D78D811740054F5AF75B8BF1AB92"
                "D0898B6972D7AA459B07DEA780C771059DC735C1945D6D34E4A76CE6181592AF59A3FF957EA699BBB4D6CC4874"));
        QVERIFY(NeteaseEncoding::eapi("https://music.163.com/api/test", "{}").isEmpty());
    }

    void damagedTranslationPreservesOriginal() {
        auto payload = QJsonDocument::fromJson(qqLyrics(QStringLiteral("[00:01.00]Synthetic original"))).object();
        payload.insert(QStringLiteral("trans"), QStringLiteral("%invalidbase64"));
        const auto qq = QqMusicProvider::decodeLyrics(QJsonDocument(payload).toJson(), QStringLiteral("mid"));
        QVERIFY(!qq.error);
        QCOMPARE(qq.document.lines.size(), 1);
        QVERIFY(!qq.document.diagnostics.isEmpty());
        const auto ne = NeteaseProvider::decodeLyrics(
            R"({"code":200,"lrc":{"lyric":"[00:01.00]Synthetic original"},"tlyric":{"lyric":42}})",
            QStringLiteral("42"));
        QVERIFY(!ne.error);
        QCOMPARE(ne.document.lines.size(), 1);
        QVERIFY(!ne.document.diagnostics.isEmpty());
    }

    void asynchronousContextAndHttps() {
        FakeTransport transport;
        QqMusicProvider qq(nullptr, &transport);
        NeteaseProvider netease(nullptr, &transport);
        QSignalSpy qqSpy(&qq, &LyricsProvider::searchFinished);
        QSignalSpy neSpy(&netease, &LyricsProvider::searchFinished);
        const auto expected = context();
        qq.search({}, QStringLiteral("合成 & quoted \"song\""), expected);
        netease.search({}, QStringLiteral("合成"), expected);
        QCOMPARE(qqSpy.count(), 0);
        QCOMPARE(neSpy.count(), 0);
        QCOMPARE(transport.requests.size(), 2);
        QCOMPARE(transport.requests[0].network.url().scheme(), QStringLiteral("https"));
        QCOMPARE(transport.requests[1].network.url().scheme(), QStringLiteral("https"));
        QCOMPARE(transport.requests[1].network.url().path(), QStringLiteral("/eapi/cloudsearch/pc"));
        QVERIFY(transport.requests[1].body.startsWith("params="));
        QVERIFY(!transport.requests[1].body.contains(QStringLiteral("合成").toUtf8()));
        const auto body = QJsonDocument::fromJson(transport.requests[0].body).object();
        QCOMPARE(body.value(QStringLiteral("req_1"))
                     .toObject()
                     .value(QStringLiteral("param"))
                     .toObject()
                     .value(QStringLiteral("query"))
                     .toString(),
                 QStringLiteral("合成 & quoted \"song\""));
        transport.complete(2, successful(neteaseSearch));
        transport.complete(1, successful(qqSearch));
        QTRY_COMPARE(qqSpy.count(), 1);
        QTRY_COMPARE(neSpy.count(), 1);
        QVERIFY(qvariant_cast<RequestContext>(qqSpy.at(0).at(0)) == expected);
        QVERIFY(qvariant_cast<RequestContext>(neSpy.at(0).at(0)) == expected);
    }

    void cancellationRejectsLateCompletion() {
        FakeTransport transport;
        QqMusicProvider qq(nullptr, &transport);
        NeteaseProvider netease(nullptr, &transport);
        QSignalSpy qqSpy(&qq, &LyricsProvider::searchFinished);
        QSignalSpy neSpy(&netease, &LyricsProvider::searchFinished);
        const auto expected = context();
        qq.search({}, QStringLiteral("A"), expected);
        netease.search({}, QStringLiteral("B"), expected);
        qq.cancelAll();
        QCOMPARE(qqSpy.count(), 1);
        QCOMPARE(transport.canceled, QVector<quint64>({1}));
        auto canceled = qvariant_cast<SearchResult>(qqSpy.at(0).at(1));
        QVERIFY(canceled.error);
        QCOMPARE(canceled.error->category, ErrorCategory::Canceled);
        QVERIFY(qvariant_cast<RequestContext>(qqSpy.at(0).at(0)) == expected);
        transport.complete(1, successful(qqSearch));
        transport.complete(2, successful(neteaseSearch));
        QTRY_COMPARE(neSpy.count(), 1);
        QCOMPARE(qqSpy.count(), 1);
    }

    void boundedRetryAndFailureClassification() {
        FakeTransport transport;
        ProviderPolicy policy;
        policy.retryDelayMs = 0;
        NeteaseProvider provider(nullptr, &transport, policy);
        QSignalSpy spy(&provider, &LyricsProvider::searchFinished);
        provider.search({}, QStringLiteral("A"), context());
        const ProviderResponse failure{
            {}, ProviderError{ErrorCategory::Timeout, QStringLiteral("test timeout"), {}}, {}, {}};
        transport.complete(1, failure);
        QTRY_COMPARE(transport.requests.size(), 2);
        QCOMPARE(spy.count(), 0);
        transport.complete(2, failure);
        QTRY_COMPARE(spy.count(), 1);
        const auto result = qvariant_cast<SearchResult>(spy.at(0).at(1));
        QVERIFY(result.error);
        QCOMPARE(result.error->category, ErrorCategory::Timeout);
        QVERIFY(qvariant_cast<RequestContext>(spy.at(0).at(0)) == context());
        QCOMPARE(transport.requests.size(), 2);
        provider.search({}, QStringLiteral("B"), context());
        transport.complete(3, successful("invalid JSON"));
        QTRY_COMPARE(spy.count(), 2);
        QCOMPARE(qvariant_cast<SearchResult>(spy.at(1).at(1)).error->category, ErrorCategory::InvalidPayload);
        QCOMPARE(transport.requests.size(), 3);
    }

    void numericFallbackKeepsSongMid() {
        FakeTransport transport;
        QqMusicProvider provider(nullptr, &transport);
        QSignalSpy spy(&provider, &LyricsProvider::fetchFinished);
        const auto candidate = QqMusicProvider::decodeSearch(qqSearch).candidates[0];
        provider.fetch(candidate, context());
        QVERIFY(transport.requests[0].body.contains("songmid=testMid42"));
        transport.complete(1, successful(qqLyrics(QString())));
        QTRY_COMPARE(transport.requests.size(), 2);
        QCOMPARE(spy.count(), 0);
        QVERIFY(transport.requests[1].body.contains("musicid=42"));
        QVERIFY(!transport.requests[1].body.contains("songmid"));
        transport.complete(2, successful("<!--<root><miniversion=\"1\" "
                                         "/><result>0</result><content><![CDATA[[1000,500]合(1000,200)成(1200,300)]]></"
                                         "content><contentts><![CDATA[[00:01.00]Translated]]></contentts></root>-->"));
        QTRY_COMPARE(spy.count(), 1);
        const auto result = qvariant_cast<FetchResult>(spy.at(0).at(1));
        QVERIFY(!result.error);
        QCOMPARE(result.document.sourceId, QStringLiteral("testMid42"));
        QCOMPARE(result.document.rawFormat, QStringLiteral("qrc"));
        QCOMPARE(result.document.lines[0].startMs, 1000);
        QCOMPARE(result.document.lines[0].original[0], QStringLiteral("合成"));
        QVERIFY(qvariant_cast<RequestContext>(spy.at(0).at(0)) == context());
        const auto encrypted = QqMusicProvider::decodeNumericLyrics(
            "<root><result>0</result><content>ABCDEF1234567890</content></root>", QStringLiteral("mid"));
        QVERIFY(encrypted.error);
        QCOMPARE(encrypted.error->category, ErrorCategory::InvalidPayload);
    }

    void emptyAutomaticSearchFallsBackOnce() {
        FakeTransport transport;
        QqMusicProvider provider(nullptr, &transport);
        QSignalSpy spy(&provider, &LyricsProvider::searchFinished);
        TrackMetadata track;
        track.title = QStringLiteral("Synthetic title");
        track.artists = {QStringLiteral("Unmatched artist alias")};
        provider.search(track, {}, context());
        transport.complete(1, successful(R"({"code":0,"req_1":{"code":0,"data":{"body":{"song":{"list":[]}}}}})"));
        QTRY_COMPARE(transport.requests.size(), 2);
        const auto body = QJsonDocument::fromJson(transport.requests[1].body).object();
        QCOMPARE(body.value(QStringLiteral("req_1"))
                     .toObject()
                     .value(QStringLiteral("param"))
                     .toObject()
                     .value(QStringLiteral("query"))
                     .toString(),
                 track.title);
        transport.complete(2, successful(R"({"code":0,"req_1":{"code":0,"data":{"body":{"song":{"list":[]}}}}})"));
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(transport.requests.size(), 2);
        QVERIFY(qvariant_cast<RequestContext>(spy.at(0).at(0)) == context());
        provider.search(track, QStringLiteral("Explicit manual query"), context());
        transport.complete(3, successful(R"({"code":0,"req_1":{"code":0,"data":{"body":{"song":{"list":[]}}}}})"));
        QTRY_COMPARE(spy.count(), 2);
        QCOMPARE(transport.requests.size(), 3);
        provider.search(track, {}, context());
        transport.complete(4, successful(R"({"code":0,"req_1":{"code":2001}})"));
        QTRY_COMPARE(spy.count(), 3);
        QCOMPARE(transport.requests.size(), 4);
        const auto rejected = qvariant_cast<SearchResult>(spy.at(2).at(1));
        QVERIFY(rejected.error);
        QCOMPARE(rejected.error->category, ErrorCategory::ProviderRejected);
        QVERIFY(qvariant_cast<RequestContext>(spy.at(2).at(0)) == context());
    }
    void traditionalAutomaticAndLiteralQueriesUseSharedNormalization() {
        FakeTransport transport;
        QqMusicProvider qq(nullptr, &transport);
        NeteaseProvider ne(nullptr, &transport);
        TrackMetadata track;
        track.title = QStringLiteral("愛與夢");
        track.artists = {QStringLiteral("測試樂團")};
        qq.search(track, {}, context());
        ne.search(track, {}, context());
        QCOMPARE(qqRequestQuery(transport.requests[0]), QStringLiteral("爱与梦 测试乐团"));
        QCOMPARE(neteaseRequestParameters(transport.requests[1]).value(QStringLiteral("s")).toString(),
                 QStringLiteral("爱与梦 测试乐团"));
        const QString literal = QStringLiteral("  專輯名：愛與夢 (現場版)  ");
        qq.search(track, literal, context());
        ne.search(track, literal, context());
        QCOMPARE(qqRequestQuery(transport.requests[2]), QStringLiteral("专辑名：爱与梦 (现场版)"));
        QCOMPARE(neteaseRequestParameters(transport.requests[3]).value(QStringLiteral("s")).toString(),
                 QStringLiteral("专辑名：爱与梦 (现场版)"));
        // Kana in the artist establishes Japanese context for the title as well.
        track.artists = {QStringLiteral("テスト樂團")};
        qq.search(track, {}, context());
        ne.search(track, {}, context());
        QCOMPARE(qqRequestQuery(transport.requests[4]), QStringLiteral("愛與夢 テスト樂團"));
        QCOMPARE(neteaseRequestParameters(transport.requests[5]).value(QStringLiteral("s")).toString(),
                 QStringLiteral("愛與夢 テスト樂團"));
        QCOMPARE(track.title, QStringLiteral("愛與夢"));
    }
    void neteaseEmptyAutomaticSearchHasOneBoundedTitleFallback() {
        FakeTransport transport;
        NeteaseProvider provider(nullptr, &transport);
        QSignalSpy spy(&provider, &LyricsProvider::searchFinished);
        TrackMetadata track;
        track.title = QStringLiteral("愛與夢");
        track.artists = {QStringLiteral("測試樂團")};
        provider.search(track, {}, context());
        transport.complete(1, successful(R"({"code":200,"result":{"songCount":0}})"));
        QTRY_COMPARE(transport.requests.size(), 2);
        QCOMPARE(neteaseRequestParameters(transport.requests[1]).value(QStringLiteral("s")).toString(),
                 QStringLiteral("爱与梦"));
        QCOMPARE(spy.count(), 0);
        transport.complete(2, successful(neteaseSearch));
        QTRY_COMPARE(spy.count(), 1);
        QVERIFY(qvariant_cast<RequestContext>(spy.at(0).at(0)) == context());
        QCOMPARE(qvariant_cast<SearchResult>(spy.at(0).at(1)).candidates.size(), 1);
        provider.search(track, QStringLiteral("愛與夢"), context());
        transport.complete(3, successful(R"({"code":200,"result":{"songCount":0}})"));
        QTRY_COMPARE(spy.count(), 2);
        QCOMPARE(transport.requests.size(), 3);
        provider.search(track, {}, context());
        transport.complete(4, successful(R"({"code":403})"));
        QTRY_COMPARE(spy.count(), 3);
        QCOMPARE(transport.requests.size(), 4);
        QCOMPARE(qvariant_cast<SearchResult>(spy.at(2).at(1)).error->category, ErrorCategory::ProviderRejected);
        QCOMPARE(provider.operationTimeoutMs(), ProviderPolicy{}.operationTimeoutMs(2));
    }

    void encryptedQrcGoldenAndBounds() {
        const auto encoded = syntheticQrc();
        QVERIFY(!encoded.isEmpty());
        QString error;
        const auto decoded = QqQrcDecoder::decode(encoded, error);
        QVERIFY2(decoded.has_value(), qPrintable(error));
        QVERIFY(decoded->contains(QStringLiteral("合(1000,200)成(1200,400)")));
        const auto payload = "<root><result>0</result><content>" + encoded +
                             "</content><contentts><![CDATA[[00:02.500]Translation]]></contentts></root>";
        const auto result = QqMusicProvider::decodeNumericLyrics(payload, QStringLiteral("mid"));
        QVERIFY(!result.error);
        QCOMPARE(result.document.rawFormat, QStringLiteral("qrc"));
        QCOMPARE(result.document.lines.size(), 2);
        QCOMPARE(result.document.lines[0].original[0], QStringLiteral("合成"));
        QCOMPARE(result.document.lines[0].startMs, 1000);
        QCOMPARE(result.document.lines[0].endMs.value(), 1600);
        QCOMPARE(result.document.lines[1].translation[0], QStringLiteral("Translation"));
        QVERIFY(!QqQrcDecoder::decode(encoded, error, 8));
        QVERIFY(error.contains(QStringLiteral("size limit")));
        for (const auto &bad : {QByteArray("ABC"), QByteArray("ZZZZZZZZZZZZZZZZ"), QByteArray("0000000000000000")})
            QVERIFY(!QqQrcDecoder::decode(bad, error));
        QVERIFY(!QqQrcDecoder::decode("E6325537BB61A7FACC1C77EB95A7E748", error));
        QVERIFY(error.contains(QStringLiteral("UTF-8")));
        QVERIFY(!QqQrcDecoder::decode(encoded + "0000000000000000", error));
    }

    void qrcXmlLiteralNewlinesRemainLines() {
        const auto result = QqMusicProvider::decodeNumericLyrics(
            "<root><result>0</result><content><![CDATA[<?xml version=\"1.0\"?><QrcInfos><Lyric_1 "
            "LyricContent=\"[1000,500]A(1000,500)\n[2000,500]B(2000,500)\" /></QrcInfos>]]></content></root>",
            QStringLiteral("mid"));
        QVERIFY(!result.error);
        QCOMPARE(result.document.lines.size(), 2);
        QCOMPARE(result.document.lines[1].startMs, 2000);
    }

    void numericTranslationEnrichmentKeepsLrc() {
        FakeTransport transport;
        QqMusicProvider provider(nullptr, &transport);
        QSignalSpy spy(&provider, &LyricsProvider::fetchFinished);
        const auto candidate = QqMusicProvider::decodeSearch(qqSearch).candidates[0];
        provider.fetch(candidate, context());
        transport.complete(1, successful(qqLyrics(QStringLiteral("[00:01.00]Primary LRC"))));
        QTRY_COMPARE(transport.requests.size(), 2);
        transport.complete(2, successful("<root><result>0</result><content>" + syntheticQrc() +
                                         "</content><contentts><![CDATA[[00:01.00]Translation]]></contentts></root>"));
        QTRY_COMPARE(spy.count(), 1);
        const auto result = qvariant_cast<FetchResult>(spy.at(0).at(1));
        QVERIFY(!result.error);
        QCOMPARE(result.document.rawFormat, QStringLiteral("lrc"));
        QCOMPARE(result.document.sourceId, candidate.id);
        QCOMPARE(result.document.lines.size(), 1);
        QCOMPARE(result.document.lines[0].original[0], QStringLiteral("Primary LRC"));
        QCOMPARE(result.document.lines[0].translation[0], QStringLiteral("Translation"));
    }

    void queuedNumericDecodeCanBeCanceled() {
        FakeTransport transport;
        QqMusicProvider provider(nullptr, &transport);
        QSignalSpy spy(&provider, &LyricsProvider::fetchFinished);
        const auto candidate = QqMusicProvider::decodeSearch(qqSearch).candidates[0];
        provider.fetch(candidate, context());
        transport.complete(1, successful(qqLyrics(QString())));
        QTRY_COMPARE(transport.requests.size(), 2);
        transport.complete(2, successful("<root><result>0</result><content>" + syntheticQrc() + "</content></root>"));
        QTimer::singleShot(0, &provider, [&provider] { provider.cancelAll(); });
        QTRY_COMPARE(spy.count(), 1);
        const auto result = qvariant_cast<FetchResult>(spy.at(0).at(1));
        QVERIFY(result.error);
        QCOMPARE(result.error->category, ErrorCategory::Canceled);
        QVERIFY(qvariant_cast<RequestContext>(spy.at(0).at(0)) == context());
    }

    void malformedTimingIsNotUntimedLyrics() {
        const auto qq =
            QqMusicProvider::decodeLyrics(qqLyrics(QStringLiteral("[00:99.00]Bad timestamp")), QStringLiteral("mid"));
        QVERIFY(qq.error);
        QCOMPARE(qq.error->category, ErrorCategory::InvalidPayload);
        const auto ne = NeteaseProvider::decodeLyrics(
            R"({"code":200,"yrc":{"lyric":"[999999999999999999999999,1](0,1,0)Bad timestamp"}})", QStringLiteral("42"));
        QVERIFY(ne.error);
        const auto plain = QqMusicProvider::decodeLyrics(qqLyrics(QStringLiteral("Untimed synthetic lyric text")),
                                                         QStringLiteral("mid"));
        QVERIFY(!plain.error);
        QVERIFY(!plain.document.plainText.isEmpty());
        QVERIFY(NeteaseProvider::decodeLyrics(R"({"code":200,"tlyric":{"lyric":"[00:01.00]Translation alone"}})",
                                              QStringLiteral("42"))
                    .error);
        const auto optionalBadYrc = NeteaseProvider::decodeLyrics(
            R"({"code":200,"lrc":{"lyric":"[00:01.00]Primary original"},"yrc":{"lyric":42}})", QStringLiteral("42"));
        QVERIFY(!optionalBadYrc.error);
        QCOMPARE(optionalBadYrc.document.lines.size(), 1);
    }

    void networkTimeoutAndCancellation() {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        ProviderPolicy policy;
        policy.timeoutMs = 40;
        NetworkProviderTransport transport(nullptr, policy);
        ProviderRequest request;
        request.network = QNetworkRequest(QUrl(QStringLiteral("http://127.0.0.1:%1/timeout").arg(server.serverPort())));
        request.method = "GET";
        std::optional<ProviderResponse> result;
        transport.send(request, [&result](ProviderResponse response) { result = response; });
        QTRY_VERIFY(result.has_value());
        QVERIFY(result->error);
        QCOMPARE(result->error->category, ErrorCategory::Timeout);
        result.reset();
        const auto token = transport.send(request, [&result](ProviderResponse response) { result = response; });
        transport.cancel(token);
        QTRY_VERIFY(result.has_value());
        QCOMPARE(result->error->category, ErrorCategory::Canceled);
    }

    void networkHttpAndSizeLimits() {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QByteArray response =
            "HTTP/1.1 429 Too Many Requests\r\nRetry-After: 1\r\nContent-Length: 2\r\nConnection: close\r\n\r\n{}";
        connect(&server, &QTcpServer::newConnection, this, [&server, &response] {
            auto *socket = server.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [socket, &response] {
                socket->readAll();
                socket->write(response);
                socket->disconnectFromHost();
            });
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        });
        ProviderPolicy policy;
        policy.maximumResponseBytes = 32;
        NetworkProviderTransport transport(nullptr, policy);
        ProviderRequest request;
        request.network = QNetworkRequest(QUrl(QStringLiteral("http://127.0.0.1:%1/test").arg(server.serverPort())));
        request.method = "GET";
        std::optional<ProviderResponse> result;
        transport.send(request, [&result](ProviderResponse value) { result = value; });
        QTRY_VERIFY(result.has_value());
        QCOMPARE(result->error->category, ErrorCategory::RateLimited);
        QCOMPARE(result->httpStatus.value(), 429);
        QCOMPARE(result->retryAfterMs.value(), 1000);
        result.reset();
        response = "HTTP/1.1 200 OK\r\nContent-Length: 128\r\nConnection: close\r\n\r\n" + QByteArray(128, 'x');
        transport.send(request, [&result](ProviderResponse value) { result = value; });
        QTRY_VERIFY(result.has_value());
        QCOMPARE(result->error->category, ErrorCategory::InvalidPayload);
    }
};

QTEST_GUILESS_MAIN(ProviderTest)
#include "provider_test.moc"
