#include "domain/lyricsprovider.h"
#include "lyrics/lyricparser.h"
#include "lyrics/lyricscontroller.h"
#include "lyrics/matcher.h"
#include "lyrics/textnormalizer.h"
#include "media/playbackclock.h"
#include "media/playerselector.h"
#include "providers/neteaseprovider.h"
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <algorithm>

using namespace Lyrics;
namespace {
PlayerSnapshot player(QString owner = QStringLiteral(":1.10"), quint64 epoch = 1,
                      QString title = QStringLiteral("Track A")) {
    PlayerSnapshot p;
    p.serviceName = QStringLiteral("org.mpris.MediaPlayer2.a");
    p.uniqueOwner = owner;
    p.connectionGeneration = 1;
    p.trackEpoch = epoch;
    p.metadata.title = title;
    p.metadata.artists = {QStringLiteral("Synthetic Artist")};
    p.metadata.durationMs = 200000;
    p.state = PlaybackState::Playing;
    p.positionMs = 1000;
    return p;
}
LyricCandidate candidate(const PlayerSnapshot &p, Source source = Source::QQ) {
    LyricCandidate c;
    c.source = source;
    c.id = QStringLiteral("native-id");
    c.metadata = p.metadata;
    return c;
}
FetchResult document(QString text) {
    FetchResult result;
    result.document = LyricParser::parse(QStringLiteral("[00:00.00]") + text);
    return result;
}
class FakeProvider : public LyricsProvider {
  public:
    explicit FakeProvider(Source source = Source::QQ) : m_source(source) {}
    Source source() const override {
        return m_source;
    }
    void search(const TrackMetadata &target, const QString &keyword, const RequestContext &context) override {
        searches.append(context);
        targets.append(target);
        keywords.append(keyword);
    }
    void fetch(const LyricCandidate &candidate, const RequestContext &context) override {
        fetches.append(context);
        fetchedCandidates.append(candidate);
    }
    void cancelAll() override {
        ++cancellations;
    } // Deliberately deliver after cancellation.
    QVector<RequestContext> searches;
    QVector<RequestContext> fetches;
    QVector<LyricCandidate> fetchedCandidates;
    QVector<TrackMetadata> targets;
    QVector<QString> keywords;
    int cancellations = 0;
    Source m_source;
};
class SlowRetryTransport : public ProviderTransport {
  public:
    quint64 send(const ProviderRequest &request, Callback callback) override {
        const auto token = ++tokens;
        ProviderResponse response;
        int delay = 10;
        if (request.network.url().path().contains(QStringLiteral("cloudsearch"))) {
            ++searchAttempts;
            if (searchAttempts == 1) {
                delay = 7900;
                response.error = ProviderError{ErrorCategory::Timeout, QStringLiteral("delayed first attempt"), {}};
            } else {
                delay = 1500;
                response.body =
                    R"({"code":200,"result":{"songs":[{"id":1,"name":"Track A","ar":[{"name":"Synthetic Artist"}],"dt":200000}]}})";
            }
        } else {
            response.body = R"({"code":200,"lrc":{"lyric":"[00:00.00]retried synthetic result"}})";
        }
        QTimer::singleShot(delay, this, [callback = std::move(callback), response] { callback(response); });
        return token;
    }
    void cancel(quint64) override {}
    int searchAttempts = 0;
    quint64 tokens = 0;
};
} // namespace

class CoreTests : public QObject {
    Q_OBJECT
  private slots:
    void monotonicPauseResumeRateSeek() {
        qint64 now = 0;
        PlaybackClock clock([&] { return now; });
        auto p = player();
        clock.update(p, true);
        now = 1500;
        QCOMPARE(clock.positionMs().value(), 2500);
        p.state = PlaybackState::Paused;
        clock.update(p, false);
        now = 9000;
        QCOMPARE(clock.positionMs().value(), 2500);
        p.state = PlaybackState::Playing;
        clock.update(p, false);
        now = 10000;
        QCOMPARE(clock.positionMs().value(), 3500);
        p.rate = 2;
        clock.update(p, false);
        now = 10500;
        QCOMPARE(clock.positionMs().value(), 4500);
        p.positionMs = 10000;
        clock.update(p, true);
        QCOMPARE(clock.positionMs().value(), 10000);
        now = 10750;
        QCOMPARE(clock.positionMs().value(), 10500);
    }
    void unknownPositionAndReconnect() {
        qint64 now = 0;
        PlaybackClock clock([&] { return now; });
        auto p = player();
        p.positionMs.reset();
        clock.update(p, true);
        QVERIFY(!clock.synchronized());
        now = 10000;
        QVERIFY(!clock.positionMs());
        p.positionMs = 5000;
        clock.update(p, true);
        QVERIFY(clock.synchronized());
        p.uniqueOwner = QStringLiteral(":1.11");
        ++p.connectionGeneration;
        clock.update(p, false);
        QVERIFY(!clock.positionMs());
        clock.update(p, true);
        QCOMPARE(clock.positionMs().value(), 5000);
        p.state = PlaybackState::Stopped;
        clock.update(p, false);
        QVERIFY(!clock.positionMs());
    }
    void gapAndMidpointCalibration() {
        qint64 now = 200;
        qint64 wall = 200;
        PlaybackClock clock([&] { return now; }, [&] { return wall; });
        auto p = player();
        p.positionSampleTimeMs = 100;
        p.positionUncertaintyMs = 100;
        clock.update(p, true);
        QCOMPARE(clock.positionMs().value(), 1100);
        now = wall = 250;
        QVERIFY(!clock.observeGap());
        now = wall = 6250;
        QVERIFY(clock.observeGap());
        QVERIFY(!clock.synchronized());
        clock.update(p, true); // A cached old anchor must not become reliable after the gap.
        QVERIFY(!clock.synchronized());
        p.positionSampleTimeMs = now;
        clock.update(p, true);
        QVERIFY(clock.synchronized());
        now += 50;
        wall += 3600000; // Suspend may advance wall time while CLOCK_MONOTONIC barely changes.
        QVERIFY(clock.observeGap());
        QVERIFY(!clock.synchronized());
    }
    void lrcGroupingOffsetAndTranslation() {
        const auto doc = LyricParser::parse(
            QStringLiteral("\ufeff[offset:100]\n[00:01.2][00:02.34]alpha\n[00:01.200]beta\n[00:03.456]\n[00:99.00]bad"),
            QStringLiteral("[00:01.10]first\n[00:01.90]extra\n[00:03.356]last"));
        QCOMPARE(doc.lines.size(), 3);
        QCOMPARE(doc.lines[0].startMs, 1100);
        QCOMPARE(doc.lines[0].original, QStringList({QStringLiteral("alpha"), QStringLiteral("beta")}));
        QCOMPARE(doc.lines[1].startMs, 2240);
        QCOMPARE(doc.lines[2].startMs, 3356);
        QCOMPARE(doc.lines[0].translation, QStringList({QStringLiteral("first")}));
        QVERIFY(doc.lines[1].translation.isEmpty());
        QCOMPARE(doc.lines[2].translation, QStringList({QStringLiteral("last")}));
        QCOMPARE(LyricParser::activeLine(doc, 1099), -1);
        QCOMPARE(LyricParser::activeLine(doc, 1100), 0);
        QCOMPARE(LyricParser::activeLine(doc, 1000, 100), 0);
        QCOMPARE(LyricParser::activeLine(doc, 2240), 1);
    }
    void yrcEndAndPlainText() {
        const auto doc =
            LyricParser::parse(QStringLiteral("[1000,500](1000,200,0)one(1200,300,0) two\n[3000,400](3000,400,0)three"),
                               {}, QStringLiteral("yrc"));
        QCOMPARE(doc.lines.size(), 2);
        QCOMPARE(doc.lines[0].original.join(u'\n'), QStringLiteral("one two"));
        QCOMPARE(LyricParser::activeLine(doc, 1499), 0);
        QCOMPARE(LyricParser::activeLine(doc, 1500), -1);
        QCOMPARE(LyricParser::activeLine(doc, 3000), 1);
        const auto plain = LyricParser::parse(QStringLiteral("untimed synthetic text"));
        QVERIFY(plain.lines.isEmpty());
        QCOMPARE(plain.plainText, QStringLiteral("untimed synthetic text"));
        const auto qrcTranslation =
            LyricParser::parse(QStringLiteral("[1000,500](1000,500)original"),
                               QStringLiteral("[1000,500](1000,500)translated"), QStringLiteral("qrc"));
        QCOMPARE(qrcTranslation.lines[0].translation.first(), QStringLiteral("translated"));
        const auto malformed = LyricParser::parse(QStringLiteral("[00:99.000]bad timestamp"));
        QVERIFY(malformed.timingMalformed);
        QVERIFY(malformed.lines.isEmpty());
        QVERIFY(malformed.plainText.isEmpty());
        const auto extreme = LyricParser::parse(QStringLiteral("[offset:-9223372036854775808]\n[00:01.00]safe"));
        QCOMPARE(extreme.lines[0].startMs, 1000);
    }
    void stableAutomaticAndManualSelection() {

        PlayerSelector selector;
        auto a = player();
        auto b = a;
        b.serviceName = QStringLiteral("org.mpris.MediaPlayer2.b");
        b.uniqueOwner = QStringLiteral(":1.12");
        selector.upsert(a);
        selector.upsert(b);
        QCOMPARE(selector.selected()->serviceName, a.serviceName);
        a.state = PlaybackState::Paused;
        selector.upsert(a);
        QCOMPARE(selector.selected()->serviceName, b.serviceName);
        selector.selectManual(a.serviceName);
        QCOMPARE(selector.selected()->serviceName, a.serviceName);
        selector.remove(a.serviceName);
        QVERIFY(!selector.selected());
        QCOMPARE(selector.manualService(), a.serviceName);
        a.uniqueOwner = QStringLiteral(":1.13");
        a.connectionGeneration = 2;
        selector.upsert(a);
        QCOMPARE(selector.selected()->uniqueOwner, QStringLiteral(":1.13"));
    }
    void exactTranslationCannotBeConsumedByEarlierNeighbor() {
        const auto doc = LyricParser::parse(QStringLiteral("[00:01.000]earlier\n[00:01.100]exact"),
                                            QStringLiteral("[00:01.100]belongs to exact"));
        QCOMPARE(doc.lines.size(), 2);
        QVERIFY(doc.lines[0].translation.isEmpty());
        QCOMPARE(doc.lines[1].translation, QStringList{QStringLiteral("belongs to exact")});
    }
    void staleABAAndOwnerResult() {
        FakeProvider provider;
        LyricsController controller({&provider});
        auto a = player();
        controller.setPlayer(a);
        const auto oldA = provider.searches.last();
        auto b = player(a.uniqueOwner, 2, QStringLiteral("Track B"));
        controller.setPlayer(b);
        a.trackEpoch = 3;
        controller.setPlayer(a);
        emit provider.searchFinished(oldA, {{candidate(a)}, {}});
        QVERIFY(provider.fetches.isEmpty());
        const auto newA = provider.searches.last();
        emit provider.searchFinished(newA, {{candidate(a)}, {}});
        QCOMPARE(provider.fetches.size(), 1);
        const auto oldFetch = provider.fetches.last();
        auto replacement = a;
        replacement.uniqueOwner = QStringLiteral(":1.99");
        replacement.connectionGeneration = 2;
        controller.setPlayer(replacement);
        emit provider.fetchFinished(oldFetch, document(QStringLiteral("stale")));
        QVERIFY(controller.document().lines.isEmpty());
        emit provider.searchFinished(provider.searches.last(), {{candidate(replacement)}, {}});
        emit provider.fetchFinished(provider.fetches.last(), document(QStringLiteral("new owner")));
        QCOMPARE(controller.document().lines[0].original.first(), QStringLiteral("new owner"));
    }
    void lateAutomaticCannotOverwriteManualOrImport() {
        FakeProvider provider;
        LyricsController controller({&provider});
        const auto a = player();
        controller.setPlayer(a);
        emit provider.searchFinished(provider.searches.last(), {{candidate(a)}, {}});
        const auto automatic = provider.fetches.last();
        controller.chooseCandidate(0);
        const auto manual = provider.fetches.last();
        QVERIFY(manual.selectionRevision > automatic.selectionRevision);
        emit provider.fetchFinished(manual, document(QStringLiteral("manual")));
        emit provider.fetchFinished(automatic, document(QStringLiteral("automatic")));
        QCOMPARE(controller.document().lines[0].original.first(), QStringLiteral("manual"));
        controller.retry();
        emit provider.searchFinished(provider.searches.last(), {{candidate(a)}, {}});
        const auto delayed = provider.fetches.last();
        controller.importDocument(document(QStringLiteral("imported")).document);
        emit provider.fetchFinished(delayed, document(QStringLiteral("late")));
        QCOMPARE(controller.document().lines[0].original.first(), QStringLiteral("imported"));
    }
    void independentProviderFailure() {
        FakeProvider qq(Source::QQ), ne(Source::NetEase);
        LyricsController controller({&qq, &ne});
        const auto a = player();
        controller.setPlayer(a);
        SearchResult failure;
        failure.error = ProviderError{ErrorCategory::Transport, QStringLiteral("synthetic failure"), {}};
        emit qq.searchFinished(qq.searches.last(), failure);
        QVERIFY(ne.fetches.isEmpty());
        emit ne.searchFinished(ne.searches.last(), {{candidate(a, Source::NetEase)}, {}});
        QCOMPARE(ne.fetches.size(), 1);
        emit ne.fetchFinished(ne.fetches.last(), document(QStringLiteral("independent result")));
        QVERIFY(!controller.document().lines.isEmpty());
    }
    void allowedSlowRetryIsNotDiscardedByController() {
        SlowRetryTransport transport;
        NeteaseProvider provider(nullptr, &transport);
        LyricsController controller({&provider});
        QElapsedTimer elapsed;
        elapsed.start();
        controller.setPlayer(player());
        QTRY_VERIFY_WITH_TIMEOUT(!controller.document().lines.isEmpty(), 15000);
        QVERIFY(elapsed.elapsed() > 9000);
        QCOMPARE(transport.searchAttempts, 2);
        QCOMPARE(controller.document().lines[0].original.first(), QStringLiteral("retried synthetic result"));
    }
    void laterEmptySourceCannotHideEarlierFetchFailure() {
        FakeProvider qq(Source::QQ), ne(Source::NetEase);
        LyricsController controller({&qq, &ne});
        const auto a = player();
        controller.setPlayer(a);
        emit qq.searchFinished(qq.searches.last(), {{candidate(a)}, {}});
        emit ne.searchFinished(ne.searches.last(), {{candidate(a, Source::NetEase)}, {}});
        QCOMPARE(qq.fetches.size(), 1);
        FetchResult failure;
        failure.error = ProviderError{ErrorCategory::Transport, QStringLiteral("source unavailable"), {}};
        emit qq.fetchFinished(qq.fetches.last(), failure);
        QCOMPARE(ne.fetches.size(), 1);
        emit ne.fetchFinished(ne.fetches.last(), {});
        QVERIFY(controller.status().contains(QStringLiteral("获取歌词失败")));
        QVERIFY(controller.status().contains(QStringLiteral("source unavailable")));
        QVERIFY(controller.document().lines.isEmpty());
    }
    void conservativeRecordingMatch() {
        const auto a = player();
        auto live = candidate(a);
        live.metadata.title += QStringLiteral(" (Live)");
        auto exact = candidate(a);
        auto ranked = Matcher::rank(a.metadata, {live, exact});
        // F10: Live is a preference rather than a mandatory-choice veto.
        QCOMPARE(ranked.first().metadata.title, exact.metadata.title);
        QVERIFY(Matcher::canAutoSelect(ranked));
        auto unknown = a.metadata;
        unknown.artists.clear();
        // Missing optional credits are not a known artist conflict. An exact title
        // remains eligible, as requested by the automatic-default feedback.
        QVERIFY(Matcher::canAutoSelect(Matcher::rank(unknown, {exact})));
        auto wrongLength = exact;
        wrongLength.metadata.durationMs = 300000;
        QVERIFY(Matcher::canAutoSelect(Matcher::rank(a.metadata, {wrongLength})));
        QVERIFY(
            Matcher::rank(a.metadata, {wrongLength}).first().reasons.contains(QStringLiteral("different-duration")));
        auto art = a.metadata;
        art.artUrl = QUrl(QStringLiteral("https://example.test/art.jpg"));
        QCOMPARE(recordingKey(a.metadata), recordingKey(art));
        QVERIFY(recordingKey(a.metadata) != recordingKey(live.metadata));
        auto paddedArtists = a.metadata;
        paddedArtists.artists.append(QStringLiteral(" "));
        QCOMPARE(recordingKey(a.metadata), recordingKey(paddedArtists));
        auto unknownCandidate = exact;
        unknownCandidate.id = QStringLiteral("different-id");
        unknownCandidate.metadata.durationMs.reset();
        auto otherUnknown = unknownCandidate;
        otherUnknown.id = QStringLiteral("another-id");
        otherUnknown.metadata.album = QStringLiteral("Different recording");
        auto incomplete = a.metadata;
        incomplete.durationMs.reset();
        // Close candidates with missing optional metadata now select stably instead
        // of requiring a manual chooser on every song.
        QVERIFY(Matcher::canAutoSelect(Matcher::rank(incomplete, {unknownCandidate, otherUnknown})));
        auto enriched = incomplete;
        enriched.durationMs = 200000;
        enriched.album = QStringLiteral("Album");
        QVERIFY(isMetadataEnrichment(incomplete, enriched));
        auto changed = enriched;
        changed.durationMs = 280000;
        QVERIFY(!isMetadataEnrichment(enriched, changed));
    }
    void playerNamesCoverMprisAndSmtcSources() {
        QCOMPARE(playerDisplayName(QStringLiteral("org.mpris.MediaPlayer2.spotify")), QStringLiteral("spotify"));
        QCOMPARE(playerDisplayName(QStringLiteral("Tencent.QQMusic_8wekyb3d8bbwe!QQMusic")), QStringLiteral("QQMusic"));
        QCOMPARE(playerDisplayName(QStringLiteral("cloudmusic.exe")), QStringLiteral("cloudmusic"));
        QCOMPARE(playerDisplayName(QString()), QString());
        QVERIFY(isSeekableTrackPath(QStringLiteral("/org/lyriclinux/smtc/0123456789ab")));
    }
    void traditionalComparisonPreservesDisplayAndIdentity() {
        auto p = player(":1.10", 1, QStringLiteral("愛與夢"));
        p.metadata.artists = {QStringLiteral("測試樂團")};
        p.metadata.album = QStringLiteral("夢的專輯");
        const auto key = recordingKey(p.metadata);
        auto simplified = candidate(p);
        simplified.metadata.title = QStringLiteral("爱与梦");
        simplified.metadata.artists = {QStringLiteral("测试乐团")};
        simplified.metadata.album = QStringLiteral("梦的专辑");
        const auto ranked = Matcher::rank(p.metadata, {simplified});
        QVERIFY(ranked.first().highConfidence);
        QCOMPARE(ranked.first().metadata.title, QStringLiteral("爱与梦"));
        QCOMPARE(p.metadata.title, QStringLiteral("愛與夢"));
        QCOMPARE(recordingKey(p.metadata), key);
        QVERIFY(recordingKey(p.metadata) != recordingKey(simplified.metadata));
        FakeProvider provider;
        LyricsController controller({&provider});
        controller.setPlayer(p);
        emit provider.searchFinished(provider.searches.last(), {{simplified}, {}});
        QCOMPARE(provider.fetches.size(), 1);
        emit provider.fetchFinished(provider.fetches.last(), document(QStringLiteral("automatic simplified match")));
        QCOMPARE(controller.document().lines[0].original.first(), QStringLiteral("automatic simplified match"));

        auto japanese = p.metadata;
        japanese.title = QStringLiteral("愛の夢");
        QCOMPARE(TextNormalizer::searchQuery(japanese), QStringLiteral("愛の夢 測試樂團"));
        QCOMPARE(TextNormalizer::searchQuery(p.metadata, QStringLiteral("  愛與夢 測試樂團  ")),
                 QStringLiteral("爱与梦 测试乐团"));
    }
    void closeCandidatesHaveStableAutomaticDefault() {
        const auto p = player();
        auto qq = candidate(p);
        auto ne = candidate(p, Source::NetEase);
        qq.metadata.durationMs.reset();
        ne.metadata.durationMs.reset();
        qq.metadata.album = QStringLiteral("One compilation");
        ne.metadata.album = QStringLiteral("Another compilation");
        const auto forward = Matcher::rank(p.metadata, {qq, ne});
        const auto reversed = Matcher::rank(p.metadata, {ne, qq});
        QVERIFY(Matcher::canAutoSelect(forward));
        QCOMPARE(forward.first().source, Source::QQ);
        QCOMPARE(reversed.first().source, forward.first().source);
        FakeProvider q(Source::QQ), n(Source::NetEase);
        LyricsController controller({&q, &n});
        controller.setPlayer(p);
        emit n.searchFinished(n.searches.last(), {{ne}, {}});
        emit q.searchFinished(q.searches.last(), {{qq}, {}});
        QCOMPARE(q.fetches.size(), 1);
        QCOMPARE(n.fetches.size(), 0);
        emit q.fetchFinished(q.fetches.last(), document(QStringLiteral("stable automatic default")));
        QCOMPARE(controller.document().lines[0].original.first(), QStringLiteral("stable automatic default"));
    }
    void artistSubsetAndExplicitRecordingConflicts() {
        auto p = player();
        auto full = candidate(p);
        full.metadata.artists.append(QStringLiteral("Featured Artist"));
        QVERIFY(Matcher::rank(p.metadata, {full}).first().highConfidence);
        auto credited = p.metadata;
        credited.artists.append(QStringLiteral("Featured Artist"));
        QVERIFY(Matcher::rank(credited, {candidate(p)}).first().highConfidence);
        // Complete equal credits can be returned in a different source order.
        auto reordered = full;
        std::reverse(reordered.metadata.artists.begin(), reordered.metadata.artists.end());
        QVERIFY(Matcher::rank(credited, {reordered}).first().highConfidence);
        // Missing featured credits still require the same leading credit.
        QVERIFY(!Matcher::rank(p.metadata, {reordered}).first().highConfidence);
        auto wrong = candidate(p);
        wrong.metadata.artists = {QStringLiteral("Another Lead"), QStringLiteral("Synthetic Artist")};
        QVERIFY(!Matcher::rank(p.metadata, {wrong}).first().highConfidence);
        wrong.metadata.artists = {QStringLiteral("Synthetic Artist"), QStringLiteral("Different Featured")};
        QVERIFY(!Matcher::rank(credited, {wrong}).first().highConfidence);
        for (const auto &label :
             {QStringLiteral("Live"), QStringLiteral("Remix"), QStringLiteral("Instrumental"), QStringLiteral("現場版"),
              QStringLiteral("演唱會"), QStringLiteral("純音樂"), QStringLiteral("Demo"), QStringLiteral("翻唱")}) {
            auto variant = candidate(p);
            variant.metadata.title += QStringLiteral(" (%1)").arg(label);
            const auto ranked = Matcher::rank(p.metadata, {variant});
            // An unspecified version is neutral, while a conflicting explicitly
            // labelled version still affects strong preference.
            QVERIFY(Matcher::canAutoSelect(ranked));
            QVERIFY(!ranked.first().reasons.contains(QStringLiteral("different-version")));
            auto specified = p.metadata;
            specified.title += QStringLiteral(" (Acoustic)");
            QVERIFY(!Matcher::rank(specified, {variant}).first().highConfidence);
        }
        auto livePlayer = p.metadata;
        livePlayer.title += QStringLiteral(" (現場版)");
        auto live = candidate(p);
        live.metadata.title += QStringLiteral(" (现场版)");
        QVERIFY(Matcher::rank(livePlayer, {live}).first().highConfidence);
        for (const auto &album : {QStringLiteral("Live at Synthetic Hall"), QStringLiteral("合成樂團演唱會"),
                                  QStringLiteral("Synthetic Remixes")}) {
            auto variant = candidate(p);
            variant.metadata.album = album;
            const auto ranked = Matcher::rank(p.metadata, {variant});
            QVERIFY(Matcher::canAutoSelect(ranked));
            QVERIFY(!ranked.first().reasons.contains(QStringLiteral("different-version")));
        }
        auto namedAlbum = candidate(p);
        namedAlbum.metadata.album = QStringLiteral("Live Through This");
        QVERIFY(Matcher::rank(p.metadata, {namedAlbum}).first().highConfidence);
        // A song word is distinct from an explicit recording annotation.
        auto titleWords = p.metadata;
        titleWords.title = QStringLiteral("Live Clean");
        auto sameWords = candidate(p);
        sameWords.metadata.title = QStringLiteral("Live-Clean");
        QVERIFY(Matcher::rank(titleWords, {sameWords}).first().highConfidence);
    }
    void strongPreferenceOutranksWeakHigherRawScore() {
        auto p = player();
        p.metadata.album = QStringLiteral("Known Album");
        auto conflict = candidate(p);
        conflict.metadata.artists = {QStringLiteral("Completely Wrong Lead")};
        auto eligible = candidate(p, Source::NetEase);
        eligible.metadata.title += QLatin1Char('x');
        eligible.metadata.durationMs.reset();
        eligible.metadata.album.reset();
        QVERIFY(Matcher::rank(p.metadata, {conflict}).first().score >
                Matcher::rank(p.metadata, {eligible}).first().score);
        QCOMPARE(Matcher::rank(p.metadata, {conflict, eligible}).first().source, Source::NetEase);
        FakeProvider qq(Source::QQ), ne(Source::NetEase);
        LyricsController controller({&qq, &ne});
        controller.setPlayer(p);
        emit qq.searchFinished(qq.searches.last(), {{conflict}, {}});
        emit ne.searchFinished(ne.searches.last(), {{eligible}, {}});
        QCOMPARE(qq.fetches.size(), 0);
        QCOMPARE(ne.fetches.size(), 1);
        emit ne.fetchFinished(ne.fetches.last(), document(QStringLiteral("eligible recording")));
        QCOMPARE(controller.document().lines[0].original.first(), QStringLiteral("eligible recording"));
    }
    void unusableFirstSourceFallsThrough_data() {
        QTest::addColumn<int>("outcome");
        QTest::newRow("unavailable") << 0;
        QTest::newRow("empty") << 1;
        QTest::newRow("plain-text") << 2;
        QTest::newRow("instrumental") << 3;
        QTest::newRow("blank-timestamps") << 4;
    }
    void unusableFirstSourceFallsThrough() {
        QFETCH(int, outcome);
        const auto p = player();
        FakeProvider qq(Source::QQ), ne(Source::NetEase);
        LyricsController controller({&qq, &ne});
        controller.setPlayer(p);
        emit qq.searchFinished(qq.searches.last(), {{candidate(p)}, {}});
        emit ne.searchFinished(ne.searches.last(), {{candidate(p, Source::NetEase)}, {}});
        FetchResult first;
        if (outcome == 0)
            first.error = ProviderError{ErrorCategory::ProviderRejected, QStringLiteral("unavailable"), {}};
        else if (outcome == 2)
            first.document = LyricParser::parse(QStringLiteral("synthetic plain text"));
        else if (outcome == 3)
            first.document.instrumental = true;
        else if (outcome == 4)
            first.document = LyricParser::parse(QStringLiteral("[00:00.00]\n[00:01.00]  "));
        const auto obsolete = qq.fetches.last();
        emit qq.fetchFinished(obsolete, first);
        QCOMPARE(ne.fetches.size(), 1);
        emit ne.fetchFinished(ne.fetches.last(), document(QStringLiteral("next-source timed lyrics")));
        QCOMPARE(controller.document().lines[0].original.first(), QStringLiteral("next-source timed lyrics"));
        emit qq.fetchFinished(obsolete, document(QStringLiteral("obsolete duplicate")));
        QCOMPARE(controller.document().lines[0].original.first(), QStringLiteral("next-source timed lyrics"));
    }
    void continuousMetadataAndStructuralQualifiers() {
        auto p = player(":1.10", 1, QStringLiteral("Synthetic Love"));
        p.metadata.album = QStringLiteral("Synthetic Album");
        auto exact = candidate(p);
        auto similar = exact;
        similar.id = QStringLiteral("similar");
        similar.metadata.title = QStringLiteral("Synthetic Loves");
        similar.metadata.artists = {QStringLiteral("Synthetic Artis")};
        similar.metadata.album = QStringLiteral("Synthetic Albums");
        similar.metadata.durationMs = 205000;
        const auto ranked = Matcher::rank(p.metadata, {similar, exact});
        QCOMPARE(ranked.first().id, exact.id);
        QVERIFY(ranked[1].score > 0.60 && ranked[1].score < ranked.first().score);
        QVERIFY(ranked[1].reasons.contains(QStringLiteral("duration=0.976")));
        auto durationTrack = p.metadata;
        durationTrack.durationMs = 250000;
        auto known = exact;
        known.id = QStringLiteral("z-known-duration");
        known.metadata.durationMs = 261000;
        auto unknown = known;
        unknown.id = QStringLiteral("a-missing-duration");
        unknown.metadata.durationMs.reset();
        const auto durationRanked = Matcher::rank(durationTrack, {unknown, known});
        QCOMPARE(durationRanked.first().id, known.id);
        QVERIFY(durationRanked.first().highConfidence);
        for (const auto &qualifier :
             {QStringLiteral(" (feat. Guest)"), QStringLiteral(" - Original Motion Picture Soundtrack"),
              QStringLiteral("（电影《虚构故事》主题曲）")}) {
            auto qualified = exact;
            qualified.metadata.title += qualifier;
            QVERIFY(Matcher::rank(p.metadata, {qualified}).first().reasons.contains(QStringLiteral("title=1.000")));
        }
        auto genuine = exact;
        genuine.metadata.title = QStringLiteral("Synthetic Love (Part Two)");
        QVERIFY(!Matcher::rank(p.metadata, {genuine}).first().reasons.contains(QStringLiteral("title=1.000")));
        auto shortTitle = p.metadata;
        shortTitle.title = QStringLiteral("AB");
        genuine.metadata.title = QStringLiteral("ABCD");
        QVERIFY(Matcher::rank(shortTitle, {genuine}).first().reasons.contains(QStringLiteral("title=0.500")));
        shortTitle.title = QStringLiteral("Long");
        genuine.metadata.title = QStringLiteral("Long Live");
        const auto genuineRanked = Matcher::rank(shortTitle, {genuine}).first();
        QVERIFY(!genuineRanked.reasons.contains(QStringLiteral("title=1.000")));
        QVERIFY(!genuineRanked.reasons.contains(QStringLiteral("live-version")));
        auto longArtist = p.metadata;
        longArtist.artists = {QString(256, QLatin1Char('a')) + QLatin1Char('x')};
        genuine.metadata = longArtist;
        genuine.metadata.artists = {QString(256, QLatin1Char('a')) + QLatin1Char('y')};
        const auto longEvidence = Matcher::rank(longArtist, {genuine}).first();
        QVERIFY(!longEvidence.reasons.contains(QStringLiteral("artists-exact")));
        QVERIFY(!longEvidence.reasons.contains(QStringLiteral("artists-subset")));
        QVERIFY(Matcher::canAutoSelect({longEvidence}));
    }
    void nonLivePreferenceIncludesStructuralAndAlbumEvidence() {
        auto p = player(":1.10", 1, QStringLiteral("手写的从前"));
        p.metadata.artists = {QStringLiteral("周杰伦")};
        auto studio = candidate(p, Source::NetEase);
        studio.id = QStringLiteral("z-studio");
        for (const auto &suffix : {QStringLiteral("（Live）"), QStringLiteral("【Live】"), QStringLiteral("【現場版】"),
                                   QStringLiteral("-Live"), QStringLiteral(" Live Version")}) {
            auto live = candidate(p);
            live.id = QStringLiteral("a-live");
            live.metadata.title += suffix;
            const auto ranked = Matcher::rank(p.metadata, {live, studio});
            QCOMPARE(ranked.first().id, studio.id);
            QVERIFY(ranked[1].reasons.contains(QStringLiteral("live-version")));
            QVERIFY(Matcher::canAutoSelect(Matcher::rank(p.metadata, {live})));
        }
        auto liveAlbum = candidate(p);
        liveAlbum.id = QStringLiteral("a-album-live");
        liveAlbum.metadata.album = QStringLiteral("Synthetic【Live】");
        QCOMPARE(Matcher::rank(p.metadata, {liveAlbum, studio}).first().id, studio.id);
        for (const auto &literal : {QStringLiteral("Live"), QStringLiteral("Live Forever")}) {
            auto title = p.metadata;
            title.title = literal;
            auto same = studio;
            same.metadata = title;
            QVERIFY(!Matcher::rank(title, {same}).first().reasons.contains(QStringLiteral("live-version")));
        }
        FakeProvider qq(Source::QQ), ne(Source::NetEase);
        LyricsController controller({&qq, &ne});
        auto live = candidate(p);
        live.id = QStringLiteral("a-live");
        live.metadata.title += QStringLiteral("（Live）");
        controller.setPlayer(p);
        emit qq.searchFinished(qq.searches.last(), {{live}, {}});
        emit ne.searchFinished(ne.searches.last(), {{studio}, {}});
        QCOMPARE(ne.fetches.size(), 1);
        QCOMPARE(qq.fetches.size(), 0);
        auto timed = document(QStringLiteral("studio timed result"));
        timed.document.source = Source::NetEase;
        emit ne.fetchFinished(ne.fetches.last(), timed);
        QCOMPARE(controller.document().lines[0].original.first(), QStringLiteral("studio timed result"));
        QCOMPARE(qq.fetches.size(), 0); // A translated Live result cannot refine a valid non-Live result.
    }
    void weakAndOnlyLivePoolsStillChooseAutomatically_data() {
        QTest::addColumn<int>("kind");
        QTest::newRow("low-score") << 0;
        QTest::newRow("wrong-artist") << 1;
        QTest::newRow("only-live") << 2;
        QTest::newRow("wrong-duration") << 3;
    }
    void weakAndOnlyLivePoolsStillChooseAutomatically() {
        QFETCH(int, kind);
        const auto p = player();
        auto weak = candidate(p);
        if (kind == 0) {
            weak.metadata.title = QStringLiteral("Unrelated Work");
            weak.metadata.artists = {QStringLiteral("Unknown Lead")};
            weak.metadata.durationMs.reset();
        } else if (kind == 1)
            weak.metadata.artists = {QStringLiteral("Unknown Lead")};
        else if (kind == 2)
            weak.metadata.title += QStringLiteral(" (Live)");
        else
            weak.metadata.durationMs = 300000;
        FakeProvider provider;
        LyricsController controller({&provider});
        controller.setPlayer(p);
        emit provider.searchFinished(provider.searches.last(), {{weak}, {}});
        QCOMPARE(provider.fetches.size(), 1);
        QVERIFY(!controller.status().contains(QStringLiteral("请选择")));
        emit provider.fetchFinished(provider.fetches.last(), document(QStringLiteral("unconditional default")));
        QCOMPARE(controller.document().lines[0].original.first(), QStringLiteral("unconditional default"));
    }
    void weakCrossSourceFallbackAndPlainQuality() {
        const auto p = player();
        auto first = candidate(p);
        auto weak = candidate(p, Source::NetEase);
        weak.metadata.artists = {QStringLiteral("Unknown Lead")};
        FakeProvider qq(Source::QQ), ne(Source::NetEase);
        LyricsController controller({&qq, &ne});
        controller.setPlayer(p);
        emit qq.searchFinished(qq.searches.last(), {{first}, {}});
        emit ne.searchFinished(ne.searches.last(), {{weak}, {}});
        FetchResult failed;
        failed.error = ProviderError{ErrorCategory::Transport, QStringLiteral("first unavailable"), {}};
        emit qq.fetchFinished(qq.fetches.last(), failed);
        QCOMPARE(ne.fetches.size(), 1);
        FetchResult plain;
        plain.document = LyricParser::parse(QStringLiteral("weak plain fallback"));
        emit ne.fetchFinished(ne.fetches.last(), plain);
        QCOMPARE(controller.document().plainText, QStringLiteral("weak plain fallback"));
        QVERIFY(controller.status().contains(QStringLiteral("未同步")));
        QVERIFY(!controller.status().contains(QStringLiteral("请选择")));
    }
    void duplicateCandidatesDoNotRepeatFetchOrMergeDifferentSources() {
        const auto p = player();
        auto qqCandidate = candidate(p);
        auto neCandidate = candidate(p, Source::NetEase);
        qqCandidate.id = neCandidate.id = QStringLiteral("shared-id");
        FakeProvider qq(Source::QQ), ne(Source::NetEase);
        LyricsController controller({&qq, &ne});
        controller.setPlayer(p);
        emit qq.searchFinished(qq.searches.last(), {{qqCandidate, qqCandidate}, {}});
        emit ne.searchFinished(ne.searches.last(), {{neCandidate, neCandidate}, {}});
        QCOMPARE(controller.candidates().size(), 2);
        QCOMPARE(qq.fetches.size(), 1);
        FetchResult failed;
        failed.error = ProviderError{ErrorCategory::Transport, QStringLiteral("duplicate source unavailable"), {}};
        emit qq.fetchFinished(qq.fetches.last(), failed);
        QCOMPARE(qq.fetches.size(), 1);
        QCOMPARE(ne.fetches.size(), 1);
        emit ne.fetchFinished(ne.fetches.last(), document(QStringLiteral("independent source with same ID")));
        QCOMPARE(controller.document().lines[0].original.first(), QStringLiteral("independent source with same ID"));
        QCOMPARE(controller.reference(), LyricsStore::providerReference(neCandidate));
        QCOMPARE(qq.fetches.size() + ne.fetches.size(), 2);
    }
    void usableNonLiveContentStopsBeforeLive_data() {
        QTest::addColumn<bool>("instrumental");
        QTest::newRow("plain") << false;
        QTest::newRow("instrumental") << true;
    }
    void usableNonLiveContentStopsBeforeLive() {
        QFETCH(bool, instrumental);
        const auto p = player();
        auto studio = candidate(p, Source::NetEase);
        auto live = candidate(p);
        live.metadata.title += QStringLiteral(" (Live)");
        FakeProvider qq(Source::QQ), ne(Source::NetEase);
        LyricsController controller({&qq, &ne});
        controller.setPlayer(p);
        emit qq.searchFinished(qq.searches.last(), {{live}, {}});
        emit ne.searchFinished(ne.searches.last(), {{studio}, {}});
        QCOMPARE(ne.fetches.size(), 1);
        FetchResult result;
        if (instrumental)
            result.document.instrumental = true;
        else
            result.document = LyricParser::parse(QStringLiteral("non-Live plain content"));
        emit ne.fetchFinished(ne.fetches.last(), result);
        QCOMPARE(qq.fetches.size(), 0);
        QCOMPARE(controller.reference(), LyricsStore::providerReference(studio));
        QCOMPARE(controller.document().instrumental, instrumental);
        if (!instrumental)
            QCOMPARE(controller.document().plainText, QStringLiteral("non-Live plain content"));
    }
    void liveFallbackRequiresAllNonLiveContentToBeUnavailable() {
        const auto p = player();
        auto studio = candidate(p, Source::NetEase);
        studio.id = QStringLiteral("a-studio");
        auto otherStudio = studio;
        otherStudio.id = QStringLiteral("b-studio");
        auto live = candidate(p);
        live.metadata.title += QStringLiteral(" (Live)");
        FakeProvider qq(Source::QQ), ne(Source::NetEase);
        LyricsController controller({&qq, &ne});
        controller.setPlayer(p);
        emit qq.searchFinished(qq.searches.last(), {{live}, {}});
        emit ne.searchFinished(ne.searches.last(), {{otherStudio, studio}, {}});
        FetchResult failed;
        failed.error = ProviderError{ErrorCategory::Transport, QStringLiteral("studio unavailable"), {}};
        emit ne.fetchFinished(ne.fetches.last(), failed);
        QCOMPARE(ne.fetches.size(), 2);
        QCOMPARE(qq.fetches.size(), 0);
        emit ne.fetchFinished(ne.fetches.last(), {});
        QCOMPARE(qq.fetches.size(), 1);
        emit qq.fetchFinished(qq.fetches.last(), document(QStringLiteral("only usable Live content")));
        QCOMPARE(controller.document().lines[0].original.first(), QStringLiteral("only usable Live content"));
        QCOMPARE(controller.reference(), LyricsStore::providerReference(live));
    }
    void visibleTimedDocumentHasOnlyTwoBoundedQualityChecks() {
        const auto p = player();
        FakeProvider provider;
        LyricsController controller({&provider});
        QVector<LyricCandidate> pool;
        for (int i = 0; i < 12; ++i) {
            auto c = candidate(p);
            c.id = QStringLiteral("candidate-%1").arg(i, 2, 10, QLatin1Char('0'));
            pool.append(c);
        }
        controller.setPlayer(p);
        emit provider.searchFinished(provider.searches.last(), {pool, {}});
        emit provider.fetchFinished(provider.fetches.last(), document(QStringLiteral("visible first result")));
        QCOMPARE(provider.fetches.size(), 2);
        QCOMPARE(controller.document().lines[0].original.first(), QStringLiteral("visible first result"));
        auto translated = document(QStringLiteral("quality refinement"));
        translated.document.lines[0].translation = {QStringLiteral("aligned translation")};
        emit provider.fetchFinished(provider.fetches.last(), translated);
        QCOMPARE(provider.fetches.size(), 3);
        QCOMPARE(controller.document().lines[0].original.first(), QStringLiteral("quality refinement"));
        FetchResult failed;
        failed.error = ProviderError{ErrorCategory::Timeout, QStringLiteral("optional refinement timed out"), {}};
        emit provider.fetchFinished(provider.fetches.last(), failed);
        QCOMPARE(provider.fetches.size(), 3);
        QCOMPARE(controller.document().lines[0].original.first(), QStringLiteral("quality refinement"));
        QCOMPARE(controller.status(), QStringLiteral("歌词源 · ") + sourceName(controller.document().source));
        QVERIFY(!controller.status().contains(QStringLiteral("失败")));
    }
    void refinementOutsideBandAndAfterManualIsIgnored() {
        const auto p = player();
        auto first = candidate(p);
        first.id = QStringLiteral("first");
        auto distant = first;
        distant.id = QStringLiteral("distant");
        distant.metadata.durationMs.reset();
        distant.metadata.title = QStringLiteral("Track Something");
        FakeProvider provider;
        LyricsController controller({&provider});
        controller.setPlayer(p);
        emit provider.searchFinished(provider.searches.last(), {{first, distant}, {}});
        emit provider.fetchFinished(provider.fetches.last(), document(QStringLiteral("outside-band winner")));
        QCOMPARE(provider.fetches.size(), 1);
        controller.retry();
        auto near = first;
        near.id = QStringLiteral("near");
        emit provider.searchFinished(provider.searches.last(), {{first, near}, {}});
        emit provider.fetchFinished(provider.fetches.last(), document(QStringLiteral("visible automatic")));
        const auto refinement = provider.fetches.last();
        controller.chooseCandidate(1);
        const auto manual = provider.fetches.last();
        emit provider.fetchFinished(manual, document(QStringLiteral("manual during refinement")));
        emit provider.fetchFinished(refinement, document(QStringLiteral("late refinement")));
        QCOMPARE(controller.document().lines[0].original.first(), QStringLiteral("manual during refinement"));
        controller.manualSearch(QStringLiteral("literal correction"));
        const auto before = provider.fetches.size();
        emit provider.searchFinished(provider.searches.last(), {{first, distant}, {}});
        QCOMPARE(provider.fetches.size(), before);
        QVERIFY(controller.status().contains(QStringLiteral("请选择")));
    }
    void detachedPlayerRetainsLyricsUntilNewValidTrack() {
        FakeProvider provider;
        LyricsController controller({&provider});
        auto a = player(QStringLiteral(":1.10"), 1, QStringLiteral("Retained Track"));
        controller.setPlayer(a);
        QCOMPARE(provider.searches.size(), 1);
        emit provider.searchFinished(provider.searches.last(), {{candidate(a)}, {}});
        QCOMPARE(provider.fetches.size(), 1);
        emit provider.fetchFinished(provider.fetches.last(), document(QStringLiteral("retained fixture")));
        QCOMPARE(controller.document().lines.first().original.first(), QStringLiteral("retained fixture"));
        const int searchCount = provider.searches.size();
        const int fetchCount = provider.fetches.size();
        const int cancellations = provider.cancellations;

        auto paused = a;
        paused.state = PlaybackState::Paused;
        controller.setPlayer(paused); // Normal pause keeps everything without a detached hint trigger.
        QCOMPARE(controller.document().lines.first().original.first(), QStringLiteral("retained fixture"));
        QVERIFY(controller.playerLive());
        QCOMPARE(provider.searches.size(), searchCount);

        auto stopped = a;
        stopped.state = PlaybackState::Stopped;
        controller.setPlayer(stopped);
        QVERIFY(!controller.playerLive());
        QCOMPARE(controller.document().lines.first().original.first(), QStringLiteral("retained fixture"));
        QCOMPARE(controller.displayMetadata().title, QStringLiteral("Retained Track"));
        QCOMPARE(provider.cancellations, cancellations);

        controller.setPlayer(PlayerSnapshot{}); // Removed session.
        QCOMPARE(controller.document().lines.first().original.first(), QStringLiteral("retained fixture"));
        QCOMPARE(controller.displayMetadata().title, QStringLiteral("Retained Track"));
        QCOMPARE(provider.searches.size(), searchCount);

        auto incomplete = a;
        incomplete.state = PlaybackState::Paused;
        incomplete.metadata = {};
        incomplete.trackEpoch = 2;
        controller.setPlayer(incomplete); // Blank metadata while the session still exists.
        QCOMPARE(controller.document().lines.first().original.first(), QStringLiteral("retained fixture"));
        QCOMPARE(controller.displayMetadata().title, QStringLiteral("Retained Track"));
        QCOMPARE(provider.fetches.size(), fetchCount);
        QCOMPARE(provider.cancellations, cancellations);

        auto returned = a;
        returned.trackEpoch = 3; // Transient metadata/epoch churn for the same song.
        controller.setPlayer(returned);
        QVERIFY(controller.playerLive());
        QCOMPARE(controller.document().lines.first().original.first(), QStringLiteral("retained fixture"));
        QCOMPARE(provider.searches.size(), searchCount);
        QCOMPARE(provider.cancellations, cancellations);

        auto b = player(QStringLiteral(":1.10"), 4, QStringLiteral("Replacement Track"));
        controller.setPlayer(b);
        QVERIFY(controller.document().lines.isEmpty());
        QCOMPARE(controller.displayMetadata().title, QStringLiteral("Replacement Track"));
        QCOMPARE(provider.searches.size(), searchCount + 1);
        QCOMPARE(provider.targets.last().title, QStringLiteral("Replacement Track"));
    }
    void previewSearchWorksWithoutPlayerAndExitsOnLiveTrack() {
        FakeProvider provider;
        LyricsController controller({&provider});
        controller.manualSearch(QStringLiteral("   "));
        QVERIFY(controller.status().contains(QStringLiteral("请输入")));
        QVERIFY(provider.searches.isEmpty());

        controller.manualSearch(QStringLiteral("稻香"));
        QVERIFY(controller.previewing());
        QVERIFY(!controller.playerLive());
        QCOMPARE(provider.searches.size(), 1);
        QCOMPARE(provider.keywords.last(), QStringLiteral("稻香"));
        QVERIFY(controller.displayMetadata().title.isEmpty());
        QVERIFY(provider.fetches.isEmpty());

        LyricCandidate studio;
        studio.source = Source::QQ;
        studio.id = QStringLiteral("preview-studio");
        studio.metadata.title = QStringLiteral("稻香");
        studio.metadata.artists = {QStringLiteral("周杰伦")};
        studio.metadata.durationMs = 223000;
        studio.metadata.artUrl = QUrl(QStringLiteral("https://example.test/preview-cover.jpg"));
        auto liveVersion = studio;
        liveVersion.id = QStringLiteral("preview-live");
        liveVersion.metadata.title = QStringLiteral("稻香 (Live)");
        emit provider.searchFinished(provider.searches.last(), {{studio, liveVersion}, {}});
        QCOMPARE(controller.candidates().size(), 2);
        QVERIFY(provider.fetches.isEmpty()); // Manual preview never auto-selects.
        QVERIFY(controller.status().contains(QStringLiteral("预览")));
        int studioIndex = -1;
        int liveIndex = -1;
        for (int i = 0; i < controller.candidates().size(); ++i) {
            if (controller.candidates().at(i).id == studio.id)
                studioIndex = i;
            else if (controller.candidates().at(i).id == liveVersion.id)
                liveIndex = i;
        }
        QVERIFY(studioIndex >= 0 && liveIndex >= 0);
        controller.chooseCandidate(studioIndex);
        QCOMPARE(provider.fetches.size(), 1);
        const auto staleFetch = provider.fetches.last();
        controller.chooseCandidate(liveIndex);
        QCOMPARE(provider.fetches.size(), 2);
        emit provider.fetchFinished(staleFetch, document(QStringLiteral("stale preview")));
        QVERIFY(controller.document().lines.isEmpty());
        emit provider.fetchFinished(provider.fetches.last(), document(QStringLiteral("preview fixture")));
        QCOMPARE(controller.document().lines.first().original.first(), QStringLiteral("preview fixture"));
        QCOMPARE(controller.displayMetadata().title, liveVersion.metadata.title);
        QCOMPARE(controller.displayMetadata().artists, liveVersion.metadata.artists);
        QCOMPARE(controller.displayMetadata().artUrl, liveVersion.metadata.artUrl);
        QVERIFY(controller.status().startsWith(QStringLiteral("歌词预览")));

        const auto liveTrack = player(QStringLiteral(":1.10"), 1, QStringLiteral("Live Track"));
        controller.setPlayer(liveTrack);
        QVERIFY(!controller.previewing());
        QVERIFY(controller.playerLive());
        QVERIFY(controller.document().lines.isEmpty());
        QCOMPARE(controller.displayMetadata().title, QStringLiteral("Live Track"));
        QCOMPARE(provider.searches.size(), 2);
        QCOMPARE(provider.targets.last().title, QStringLiteral("Live Track"));
    }
    void previewImportsLocalLrcWithoutPlayerOrPersistence() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-preview-import-XXXXXX"));
        QVERIFY(temporary.isValid());
        const QString path = temporary.filePath(QStringLiteral("Synthetic Preview.lrc"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("[00:00.00]imported preview line\n[00:03.00]second preview line");
        file.close();
        FakeProvider provider;
        LyricsController controller({&provider});
        controller.importFile(path);
        QVERIFY(controller.previewing());
        QVERIFY(!controller.persistenceStatus().contains(QStringLiteral("保存")));
        QTRY_COMPARE(controller.document().lines.size(), 2);
        QCOMPARE(controller.document().lines.first().original.first(), QStringLiteral("imported preview line"));
        QCOMPARE(controller.displayMetadata().title, QStringLiteral("Synthetic Preview"));
        QVERIFY(controller.status().startsWith(QStringLiteral("歌词预览")));
        QVERIFY(controller.persistenceStatus().isEmpty());
    }
};
QTEST_GUILESS_MAIN(CoreTests)
#include "test_core.moc"
