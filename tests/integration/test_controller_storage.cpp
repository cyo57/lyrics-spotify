#include "lyrics/lyricparser.h"
#include "lyrics/lyricscontroller.h"
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUuid>
#include <QtTest>
#include <functional>

using namespace Lyrics;
namespace {
class DelayedProvider : public LyricsProvider {
  public:
    Source source() const override {
        return Source::QQ;
    }
    void search(const TrackMetadata &, const QString &, const RequestContext &context) override {
        searches.append(context);
    }
    void fetch(const LyricCandidate &candidate, const RequestContext &context) override {
        fetches.append(context);
        fetched.append(candidate);
    }
    void cancelAll() override {}
    QVector<RequestContext> searches;
    QVector<RequestContext> fetches;
    QVector<LyricCandidate> fetched;
};
PlayerSnapshot snapshot(quint64 epoch = 1, const QString &title = QStringLiteral("Synthetic Recording")) {
    PlayerSnapshot p;
    p.uniqueOwner = QStringLiteral(":fixture");
    p.connectionGeneration = 1;
    p.trackEpoch = epoch;
    p.trackId = QStringLiteral("/track/") + QString::number(epoch);
    p.metadata.title = title;
    p.metadata.artists = {QStringLiteral("Synthetic Artist")};
    p.metadata.album = QStringLiteral("Synthetic Album");
    p.metadata.durationMs = 200000;
    p.state = PlaybackState::Playing;
    p.positionMs = 0;
    return p;
}
LyricCandidate choice(const PlayerSnapshot &p) {
    LyricCandidate c;
    c.source = Source::QQ;
    c.id = QStringLiteral("synthetic-source-id");
    c.metadata = p.metadata;
    return c;
}
FetchResult lyrics(const QString &text, const LyricCandidate &c) {
    FetchResult result;
    result.document = LyricParser::parse(QStringLiteral("[00:01.00]") + text + QStringLiteral("\n[00:02.00]second"));
    result.document.source = c.source;
    result.document.sourceId = c.id;
    return result;
}
QString writeLrc(const QString &directory) {
    const QString path = directory + QStringLiteral("/original.lrc");
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return {};
    file.write("[00:00.00]imported fixture\n[00:03.00]copied content");
    return path;
}

StoragePaths storagePaths(const QString &root) {
    return {root + QStringLiteral("/library"), root + QStringLiteral("/cache")};
}
RequestContext storageContext() {
    return {QStringLiteral(":storage-fixture"), 7, 11, 13, 17};
}
WriteResult awaitWrite(LyricsStore &store, const std::function<void()> &action) {
    QSignalSpy completed(&store, &LyricsStore::completed);
    action();
    if (completed.isEmpty() && !completed.wait(4000))
        return {};
    return qvariant_cast<WriteResult>(completed.first().at(1));
}
LookupResult storedLyrics(LyricsStore &store, const TrackMetadata &metadata) {
    QSignalSpy resolved(&store, &LyricsStore::resolved);
    store.resolve(metadata, storageContext());
    if (resolved.isEmpty() && !resolved.wait(4000)) {
        LookupResult result;
        result.error = StorageError{StorageErrorCode::Sql, QStringLiteral("Fixture lookup timed out")};
        return result;
    }
    return qvariant_cast<LookupResult>(resolved.first().at(1));
}
bool makeAutomaticPolicyStale(const StoragePaths &paths, const TrackMetadata &metadata) {
    const auto name = QStringLiteral("controller-storage-legacy-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    auto database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
    database.setDatabaseName(paths.cacheDirectory + QStringLiteral("/lyrics.sqlite"));
    bool changed = false;
    if (database.open()) {
        QSqlQuery query(database);
        query.prepare(
            QStringLiteral("SELECT candidate_json FROM automatic_mappings WHERE track_hash=? AND track_tuple=?"));
        query.addBindValue(recordingKey(metadata));
        query.addBindValue(QString::fromUtf8(recordingTuple(metadata)));
        if (query.exec() && query.next()) {
            const auto candidate = QJsonDocument::fromJson(query.value(0).toString().toUtf8());
            query.finish();
            if (candidate.isObject()) {
                auto object = candidate.object();
                object.remove(QStringLiteral("automaticMatchPolicyRevision"));
                query.prepare(QStringLiteral(
                    "UPDATE automatic_mappings SET candidate_json=? WHERE track_hash=? AND track_tuple=?"));
                query.addBindValue(QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact)));
                query.addBindValue(recordingKey(metadata));
                query.addBindValue(QString::fromUtf8(recordingTuple(metadata)));
                changed = query.exec() && query.numRowsAffected() == 1;
            }
        }
    }
    database.close();
    database = {};
    QSqlDatabase::removeDatabase(name);
    return changed;
}
bool seedAutomatic(const StoragePaths &paths, const PlayerSnapshot &player, const LyricCandidate &candidate,
                   int advance = 0, bool legacy = true) {
    {
        LyricsStore store(paths);
        const auto saved = awaitWrite(store, [&] {
            store.saveDownload(player.metadata, candidate, lyrics(QStringLiteral("cached fixture"), candidate).document,
                               storageContext());
        });
        if (!saved.success)
            return false;
        if (!awaitWrite(store, [&] {
                 store.setAdvance(player.metadata, LyricsStore::providerReference(candidate), advance,
                                  storageContext());
             }).success)
            return false;
    }
    return !legacy || makeAutomaticPolicyStale(paths, player.metadata);
}
int candidateIndex(const LyricsController &controller, const QString &id) {
    for (int index = 0; index < controller.candidates().size(); ++index)
        if (controller.candidates().at(index).id == id)
            return index;
    return -1;
}
} // namespace

class ControllerStorageTests : public QObject {
    Q_OBJECT
  private slots:
    void currentPolicyCacheRestartAvoidsProviderRequests() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-controller-current-policy-XXXXXX"));
        const auto paths = storagePaths(temporary.path());
        const auto p = snapshot();
        const auto c = choice(p);
        QVERIFY(seedAutomatic(paths, p, c, 175, false));
        LyricsStore store(paths);
        DelayedProvider provider;
        LyricsController controller({&provider}, &store);
        controller.setPlayer(p);
        QTRY_VERIFY(!controller.document().lines.isEmpty());
        QCOMPARE(controller.document().lines.first().original.first(), QStringLiteral("cached fixture"));
        QCOMPARE(controller.reference(), LyricsStore::providerReference(c));
        QCOMPARE(controller.advanceMs(), 175);
        const auto cached = storedLyrics(store, p.metadata);
        QVERIFY(cached.automaticPolicyCurrent);
        QVERIFY(!cached.binding);
        QVERIFY(provider.searches.isEmpty());
        QVERIFY(provider.fetches.isEmpty());
    }

    void staleCacheDisplaysBeforeRefreshAndKeepsSameReferenceOffset() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-controller-refresh-same-XXXXXX"));
        const auto paths = storagePaths(temporary.path());
        const auto p = snapshot();
        const auto c = choice(p);
        QVERIFY(seedAutomatic(paths, p, c, 320));
        {
            LyricsStore store(paths);
            DelayedProvider provider;
            LyricsController controller({&provider}, &store);
            controller.setPlayer(p);
            QTRY_COMPARE(provider.searches.size(), 1);
            QCOMPARE(controller.document().lines.first().original.first(), QStringLiteral("cached fixture"));
            QCOMPARE(controller.reference(), LyricsStore::providerReference(c));
            QCOMPARE(controller.advanceMs(), 320);
            emit provider.searchFinished(provider.searches.first(), {{c}, {}});
            QCOMPARE(provider.fetches.size(), 1);
            QCOMPARE(controller.document().lines.first().original.first(), QStringLiteral("cached fixture"));
            emit provider.fetchFinished(provider.fetches.first(),
                                        lyrics(QStringLiteral("refreshed same reference"), c));
            QCOMPARE(controller.document().lines.first().original.first(), QStringLiteral("refreshed same reference"));
            QCOMPARE(controller.advanceMs(), 320);
            const auto refreshed = storedLyrics(store, p.metadata);
            QVERIFY(!refreshed.error);
            QVERIFY(refreshed.automaticPolicyCurrent);
            QVERIFY(!refreshed.binding);
            QVERIFY(refreshed.document);
            QCOMPARE(refreshed.document->lines.first().original.first(), QStringLiteral("refreshed same reference"));
            QCOMPARE(refreshed.advanceMs, 320);
        }
        LyricsStore reopened(paths);
        DelayedProvider provider;
        LyricsController controller({&provider}, &reopened);
        controller.setPlayer(p);
        QTRY_VERIFY(!controller.document().lines.isEmpty());
        QCOMPARE(controller.document().lines.first().original.first(), QStringLiteral("refreshed same reference"));
        QCOMPARE(controller.advanceMs(), 320);
        QVERIFY(provider.searches.isEmpty());
    }

    void refreshedReferenceRestoresItsOwnStoredOffset() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-controller-refresh-offset-XXXXXX"));
        const auto paths = storagePaths(temporary.path());
        const auto p = snapshot();
        const auto old = choice(p);
        auto revised = choice(p);
        revised.id = QStringLiteral("revised-source-id");
        QVERIFY(seedAutomatic(paths, p, old, 420));
        LyricsStore store(paths);
        QVERIFY(awaitWrite(store, [&] {
                    store.setAdvance(p.metadata, LyricsStore::providerReference(revised), -240, storageContext());
                }).success);
        DelayedProvider provider;
        LyricsController controller({&provider}, &store);
        controller.setPlayer(p);
        QTRY_COMPARE(provider.searches.size(), 1);
        QCOMPARE(controller.advanceMs(), 420);
        emit provider.searchFinished(provider.searches.first(), {{revised}, {}});
        emit provider.fetchFinished(provider.fetches.first(), lyrics(QStringLiteral("revised recording"), revised));
        QCOMPARE(controller.reference(), LyricsStore::providerReference(revised));
        QCOMPARE(controller.document().lines.first().original.first(), QStringLiteral("revised recording"));
        QTRY_COMPARE(controller.advanceMs(), -240);
        const auto refreshed = storedLyrics(store, p.metadata);
        QVERIFY(refreshed.automaticPolicyCurrent);
        QVERIFY(!refreshed.binding);
        QCOMPARE(refreshed.reference, LyricsStore::providerReference(revised));
        QCOMPARE(refreshed.advanceMs, -240);
    }

    void newerUserAdvanceWinsQueuedDownloadCompletion_data() {
        QTest::addColumn<bool>("sameReference");
        QTest::newRow("same-reference") << true;
        QTest::newRow("different-reference") << false;
    }
    void newerUserAdvanceWinsQueuedDownloadCompletion() {
        QFETCH(bool, sameReference);
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-controller-advance-race-XXXXXX"));
        const auto paths = storagePaths(temporary.path());
        const auto p = snapshot();
        const auto old = choice(p);
        auto revised = choice(p);
        if (!sameReference)
            revised.id = QStringLiteral("different-adjusted-id");
        const int priorAdvance = sameReference ? 350 : -225;
        QVERIFY(seedAutomatic(paths, p, old, 350));
        LyricsStore store(paths);
        if (!sameReference)
            QVERIFY(awaitWrite(store, [&] {
                        store.setAdvance(p.metadata, LyricsStore::providerReference(revised), priorAdvance,
                                         storageContext());
                    }).success);
        DelayedProvider provider;
        LyricsController controller({&provider}, &store);
        controller.setPlayer(p);
        QTRY_COMPARE(provider.searches.size(), 1);
        emit provider.searchFinished(provider.searches.first(), {{revised}, {}});
        QSignalSpy completed(&store, &LyricsStore::completed);
        emit provider.fetchFinished(provider.fetches.first(),
                                    lyrics(QStringLiteral("refresh before user adjustment"), revised));
        controller.setAdvance(850); // The older Download reply remains queued on the controller thread.
        QCOMPARE(controller.advanceMs(), 850);
        QTRY_VERIFY(controller.persistenceStatus().contains(QStringLiteral("调整已保存")));
        QTRY_VERIFY(completed.size() >= 2);
        bool sawEarlierOffset = false;
        for (const auto &reply : completed) {
            const auto result = qvariant_cast<WriteResult>(reply.at(1));
            if (result.operation == StorageOperation::Download) {
                QVERIFY(result.success);
                QVERIFY(!result.error);
                QCOMPARE(result.advanceMs, priorAdvance);
                sawEarlierOffset = true;
            }
        }
        QVERIFY(sawEarlierOffset);
        QCOMPARE(controller.advanceMs(), 850);
        const auto persisted = storedLyrics(store, p.metadata);
        QVERIFY(persisted.document);
        QCOMPARE(persisted.advanceMs, 850);
        QCOMPARE(persisted.reference, LyricsStore::providerReference(revised));
        QVERIFY(persisted.automaticPolicyCurrent);
    }

    void unsuccessfulRefreshRetainsOfflineLyricsAndOldMapping_data() {
        QTest::addColumn<QString>("failureMode");
        QTest::newRow("empty-search") << QStringLiteral("empty-search");
        QTest::newRow("failed-search") << QStringLiteral("failed-search");
        QTest::newRow("empty-documents") << QStringLiteral("empty-documents");
        QTest::newRow("failed-documents") << QStringLiteral("failed-documents");
    }
    void unsuccessfulRefreshRetainsOfflineLyricsAndOldMapping() {
        QFETCH(QString, failureMode);
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-controller-offline-refresh-XXXXXX"));
        const auto paths = storagePaths(temporary.path());
        const auto p = snapshot();
        const auto old = choice(p);
        QVERIFY(seedAutomatic(paths, p, old, 420));
        LyricsStore store(paths);
        DelayedProvider provider;
        LyricsController controller({&provider}, &store);
        controller.setPlayer(p);
        QTRY_COMPARE(provider.searches.size(), 1);
        QCOMPARE(controller.document().lines.first().original.first(), QStringLiteral("cached fixture"));
        const ProviderError failure{ErrorCategory::Transport, QStringLiteral("offline fixture"), {}};
        if (failureMode == QStringLiteral("empty-search"))
            emit provider.searchFinished(provider.searches.first(), {});
        else if (failureMode == QStringLiteral("failed-search"))
            emit provider.searchFinished(provider.searches.first(), {{}, failure});
        else {
            auto first = choice(p);
            first.id = QStringLiteral("first-refresh-id");
            auto second = choice(p);
            second.id = QStringLiteral("second-refresh-id");
            emit provider.searchFinished(provider.searches.first(), {{first, second}, {}});
            QCOMPARE(provider.fetches.size(), 1);
            FetchResult result;
            if (failureMode == QStringLiteral("failed-documents"))
                result.error = failure;
            emit provider.fetchFinished(provider.fetches.first(), result);
            QCOMPARE(provider.fetches.size(), 2);
            emit provider.fetchFinished(provider.fetches.last(), result);
        }
        QVERIFY(controller.status().contains(QStringLiteral("继续使用缓存")));
        QCOMPARE(controller.document().lines.first().original.first(), QStringLiteral("cached fixture"));
        QCOMPARE(controller.reference(), LyricsStore::providerReference(old));
        QCOMPARE(controller.advanceMs(), 420);
        const auto preserved = storedLyrics(store, p.metadata);
        QVERIFY(!preserved.error);
        QVERIFY(!preserved.binding);
        QVERIFY(!preserved.automaticPolicyCurrent);
        QCOMPARE(preserved.reference, LyricsStore::providerReference(old));
        QCOMPARE(preserved.advanceMs, 420);
        QVERIFY(preserved.document);
        QCOMPARE(preserved.document->lines.first().original.first(), QStringLiteral("cached fixture"));
    }

    void manualChoiceFencesLateStaleCacheRefresh() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-controller-manual-refresh-XXXXXX"));
        const auto paths = storagePaths(temporary.path());
        const auto p = snapshot();
        const auto old = choice(p);
        auto automatic = choice(p);
        automatic.id = QStringLiteral("a-automatic-refresh");
        auto manual = choice(p);
        manual.id = QStringLiteral("z-manual-choice");
        QVERIFY(seedAutomatic(paths, p, old, 225));
        LyricsStore store(paths);
        DelayedProvider provider;
        LyricsController controller({&provider}, &store);
        controller.setPlayer(p);
        QTRY_COMPARE(provider.searches.size(), 1);
        const auto staleSearch = provider.searches.first();
        emit provider.searchFinished(staleSearch, {{automatic, manual}, {}});
        QCOMPARE(provider.fetches.size(), 1);
        QCOMPARE(provider.fetched.first().id, automatic.id);
        const auto staleFetch = provider.fetches.first();
        const int index = candidateIndex(controller, manual.id);
        QVERIFY(index >= 0);
        controller.chooseCandidate(index);
        QCOMPARE(provider.fetches.size(), 2);
        emit provider.fetchFinished(provider.fetches.last(), lyrics(QStringLiteral("explicit manual fixture"), manual));
        const auto bound = storedLyrics(store, p.metadata);
        QVERIFY(bound.binding);
        QVERIFY(bound.document);
        QCOMPARE(bound.reference, LyricsStore::providerReference(manual));
        emit provider.searchFinished(staleSearch, {{automatic}, {}});
        emit provider.fetchFinished(staleFetch, lyrics(QStringLiteral("late automatic must lose"), automatic));
        QCOMPARE(controller.document().lines.first().original.first(), QStringLiteral("explicit manual fixture"));
        QCOMPARE(controller.reference(), LyricsStore::providerReference(manual));
        const auto persisted = storedLyrics(store, p.metadata);
        QVERIFY(persisted.binding);
        QCOMPARE(persisted.document->sourceId, manual.id);
        QCOMPARE(persisted.document->lines.first().original.first(), QStringLiteral("explicit manual fixture"));
    }

    void importFencesLateStaleCacheRefresh() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-controller-import-refresh-XXXXXX"));
        const auto paths = storagePaths(temporary.path());
        const auto p = snapshot();
        const auto old = choice(p);
        auto automatic = choice(p);
        automatic.id = QStringLiteral("automatic-refresh-id");
        QVERIFY(seedAutomatic(paths, p, old, 125));
        const auto file = writeLrc(temporary.path());
        QVERIFY(!file.isEmpty());
        {
            LyricsStore store(paths);
            DelayedProvider provider;
            LyricsController controller({&provider}, &store);
            controller.setPlayer(p);
            QTRY_COMPARE(provider.searches.size(), 1);
            const auto staleSearch = provider.searches.first();
            emit provider.searchFinished(staleSearch, {{automatic}, {}});
            const auto staleFetch = provider.fetches.first();
            controller.importFile(file);
            QTRY_VERIFY(controller.reference().startsWith(QStringLiteral("local:")));
            const auto reference = controller.reference();
            emit provider.fetchFinished(staleFetch, lyrics(QStringLiteral("late automatic after import"), automatic));
            emit provider.searchFinished(staleSearch, {{automatic}, {}});
            QCOMPARE(controller.document().lines.first().original.first(), QStringLiteral("imported fixture"));
            QCOMPARE(controller.reference(), reference);
            controller.setAdvance(270);
            QTRY_VERIFY(controller.persistenceStatus().contains(QStringLiteral("调整已保存")));
            const auto imported = storedLyrics(store, p.metadata);
            QVERIFY(imported.binding);
            QVERIFY(imported.document);
            QCOMPARE(imported.document->source, Source::Local);
            QCOMPARE(imported.advanceMs, 270);
            QCOMPARE(imported.reference, reference);
        }
        QVERIFY(QFile::remove(file));
        LyricsStore reopened(paths);
        DelayedProvider provider;
        LyricsController controller({&provider}, &reopened);
        controller.setPlayer(p);
        QTRY_VERIFY(!controller.document().lines.isEmpty());
        QCOMPARE(controller.document().lines.first().original.first(), QStringLiteral("imported fixture"));
        QCOMPARE(controller.advanceMs(), 270);
        QVERIFY(provider.searches.isEmpty());
        QVERIFY(provider.fetches.isEmpty());
    }

    void refreshRepliesCannotCrossRuntimeGenerations_data() {
        QTest::addColumn<QString>("transition");
        QTest::newRow("track-change") << QStringLiteral("track");
        QTest::newRow("owner-restart") << QStringLiteral("owner");
        QTest::newRow("connection-generation") << QStringLiteral("connection");
        QTest::newRow("A-B-A") << QStringLiteral("A-B-A");
    }
    void refreshRepliesCannotCrossRuntimeGenerations() {
        QFETCH(QString, transition);
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-controller-refresh-generation-XXXXXX"));
        const auto paths = storagePaths(temporary.path());
        const auto a = snapshot();
        const auto old = choice(a);
        auto revisedA = choice(a);
        revisedA.id = QStringLiteral("updated-A-id");
        QVERIFY(seedAutomatic(paths, a, old, 150));
        LyricsStore store(paths);
        DelayedProvider provider;
        LyricsController controller({&provider}, &store);
        controller.setPlayer(a);
        QTRY_COMPARE(provider.searches.size(), 1);
        emit provider.searchFinished(provider.searches.first(), {{revisedA}, {}});
        const auto oldFetch = provider.fetches.first();
        PlayerSnapshot current = a;
        if (transition == QStringLiteral("track") || transition == QStringLiteral("A-B-A"))
            current = snapshot(2, QStringLiteral("Other Recording"));
        else if (transition == QStringLiteral("owner")) {
            current.uniqueOwner = QStringLiteral(":replacement-owner");
            ++current.connectionGeneration;
        } else
            ++current.connectionGeneration;
        controller.setPlayer(current);
        QTRY_COMPARE(provider.searches.size(), 2);
        std::optional<RequestContext> abandonedB;
        if (transition == QStringLiteral("A-B-A")) {
            abandonedB = provider.searches.last();
            current = snapshot(3);
            controller.setPlayer(current);
            QTRY_COMPARE(provider.searches.size(), 3);
        }
        emit provider.fetchFinished(oldFetch, lyrics(QStringLiteral("obsolete refresh"), revisedA));
        if (current.metadata.title == a.metadata.title)
            QCOMPARE(controller.document().lines.first().original.first(), QStringLiteral("cached fixture"));
        else
            QVERIFY(controller.document().lines.isEmpty());
        if (abandonedB)
            emit provider.searchFinished(*abandonedB, {{choice(snapshot(2, QStringLiteral("Other Recording")))}, {}});
        QCOMPARE(provider.fetches.size(), 1);
        auto fresh = choice(current);
        fresh.id = QStringLiteral("current-generation-id");
        emit provider.searchFinished(provider.searches.last(), {{fresh}, {}});
        QCOMPARE(provider.fetches.size(), 2);
        emit provider.fetchFinished(provider.fetches.last(),
                                    lyrics(QStringLiteral("current generation fixture"), fresh));
        emit provider.fetchFinished(oldFetch, lyrics(QStringLiteral("obsolete refresh replay"), revisedA));
        QCOMPARE(controller.document().lines.first().original.first(), QStringLiteral("current generation fixture"));
        QCOMPARE(controller.reference(), LyricsStore::providerReference(fresh));
        const auto persisted = storedLyrics(store, current.metadata);
        QVERIFY(persisted.document);
        QVERIFY(persisted.automaticPolicyCurrent);
        QCOMPARE(persisted.document->sourceId, fresh.id);
        QCOMPARE(persisted.document->lines.first().original.first(), QStringLiteral("current generation fixture"));
    }

    void failedWriteLeavesCurrentLyricsReadable() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-controller-error-XXXXXX"));
        QFile file(temporary.path() + QStringLiteral("/blocked-library"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("regular file");
        file.close();
        LyricsStore store({file.fileName(), temporary.path() + QStringLiteral("/cache")});
        DelayedProvider provider;
        LyricsController controller({&provider}, &store);
        const auto p = snapshot();
        const auto c = choice(p);
        controller.setPlayer(p);
        QTRY_COMPARE(provider.searches.size(), 1);
        emit provider.searchFinished(provider.searches.last(), {{c}, {}});
        controller.chooseCandidate(0);
        emit provider.fetchFinished(provider.fetches.last(), lyrics(QStringLiteral("in-memory fixture"), c));
        controller.setAdvance(800);
        QTRY_VERIFY(controller.persistenceStatus().contains(QStringLiteral("未保存")));
        QCOMPARE(controller.document().lines[0].original.first(), QStringLiteral("in-memory fixture"));
        QCOMPARE(controller.advanceMs(), 800);
    }
    void restartBindingOffsetAndBoundCacheMiss() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-controller-XXXXXX"));
        QVERIFY(temporary.isValid());
        const StoragePaths paths{temporary.path() + QStringLiteral("/library"),
                                 temporary.path() + QStringLiteral("/cache")};
        const auto p = snapshot();
        const auto c = choice(p);
        {
            LyricsStore store(paths);
            DelayedProvider provider;
            LyricsController controller({&provider}, &store);
            controller.setPlayer(p);
            QTRY_COMPARE(provider.searches.size(), 1);
            emit provider.searchFinished(provider.searches.last(), {{c}, {}});
            const auto staleAutomatic = provider.fetches.last();
            controller.chooseCandidate(0);
            emit provider.fetchFinished(provider.fetches.last(), lyrics(QStringLiteral("chosen fixture"), c));
            emit provider.fetchFinished(staleAutomatic, lyrics(QStringLiteral("stale automatic"), c));
            QCOMPARE(controller.document().lines[0].original.first(), QStringLiteral("chosen fixture"));
            controller.setAdvance(100);
            controller.setAdvance(500);
            QTRY_VERIFY(controller.persistenceStatus().contains(QStringLiteral("调整已保存")));
            QCOMPARE(controller.advanceMs(), 500);
        }
        {
            LyricsStore store(paths);
            DelayedProvider provider;
            LyricsController controller({&provider}, &store);
            controller.setPlayer(p);
            QTRY_VERIFY(!controller.document().lines.isEmpty());
            QCOMPARE(controller.document().lines[0].original.first(), QStringLiteral("chosen fixture"));
            QCOMPARE(controller.advanceMs(), 500);
            QVERIFY(provider.searches.isEmpty());
            QVERIFY(provider.fetches.isEmpty());
            controller.clearCache();
            QTRY_VERIFY(controller.persistenceStatus().contains(QStringLiteral("缓存已清理")));
            QVERIFY(!controller.document().lines.isEmpty());
        }
        {
            LyricsStore store(paths);
            DelayedProvider provider;
            LyricsController controller({&provider}, &store);
            controller.setPlayer(p);
            QTRY_COMPARE(provider.fetches.size(), 1);
            QCOMPARE(provider.fetched.first().id, c.id);
            QVERIFY(provider.searches.isEmpty());
            FetchResult failure;
            failure.error = ProviderError{ErrorCategory::Transport, QStringLiteral("offline fixture"), {}};
            emit provider.fetchFinished(provider.fetches.first(), failure);
            QVERIFY(controller.status().contains(QStringLiteral("已绑定歌词暂不可用")));
            QVERIFY(provider.searches.isEmpty());
        }
    }
    void copiedImportSurvivesClearAndSourceDeletion() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-controller-import-XXXXXX"));
        QVERIFY(temporary.isValid());
        const StoragePaths paths{temporary.path() + QStringLiteral("/library"),
                                 temporary.path() + QStringLiteral("/cache")};
        const auto p = snapshot();
        const QString file = writeLrc(temporary.path());
        QVERIFY(!file.isEmpty());
        {
            LyricsStore store(paths);
            DelayedProvider provider;
            LyricsController controller({&provider}, &store);
            controller.setPlayer(p);
            QTRY_COMPARE(provider.searches.size(), 1);
            const auto oldSearch = provider.searches.first();
            controller.importFile(file);
            QTRY_VERIFY(controller.reference().startsWith(QStringLiteral("local:")));
            QCOMPARE(controller.document().lines[0].original.first(), QStringLiteral("imported fixture"));
            emit provider.searchFinished(oldSearch, {{choice(p)}, {}});
            QVERIFY(provider.fetches.isEmpty());
            controller.setAdvance(300);
            QTRY_VERIFY(controller.persistenceStatus().contains(QStringLiteral("调整已保存")));
            controller.clearCache();
            QTRY_VERIFY(controller.persistenceStatus().contains(QStringLiteral("缓存已清理")));
        }
        QVERIFY(QFile::remove(file));
        {
            LyricsStore store(paths);
            DelayedProvider provider;
            LyricsController controller({&provider}, &store);
            controller.setPlayer(p);
            QTRY_VERIFY(!controller.document().lines.isEmpty());
            QCOMPARE(controller.document().lines[0].original.first(), QStringLiteral("imported fixture"));
            QCOMPARE(controller.advanceMs(), 300);
            QVERIFY(provider.searches.isEmpty());
            controller.resetBinding();
            QTRY_COMPARE(provider.searches.size(), 1);
            QCOMPARE(controller.advanceMs(), 0);
            QVERIFY(controller.document().lines.isEmpty());
        }
    }
    void previewSearchNeverBindsOrCachesPlayerStorage() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-controller-preview-XXXXXX"));
        QVERIFY(temporary.isValid());
        const StoragePaths paths{temporary.path() + QStringLiteral("/library"),
                                 temporary.path() + QStringLiteral("/cache")};
        LyricsStore store(paths);
        DelayedProvider provider;
        LyricsController controller({&provider}, &store);
        controller.manualSearch(QStringLiteral("Preview Query"));
        QVERIFY(controller.previewing());
        QCOMPARE(provider.searches.size(), 1);
        QVERIFY(provider.fetches.isEmpty());
        LyricCandidate c;
        c.source = Source::QQ;
        c.id = QStringLiteral("preview-store-id");
        c.metadata.title = QStringLiteral("Preview Query");
        c.metadata.artists = {QStringLiteral("Preview Artist")};
        emit provider.searchFinished(provider.searches.last(), {{c}, {}});
        QVERIFY(provider.fetches.isEmpty());
        controller.chooseCandidate(0);
        QCOMPARE(provider.fetches.size(), 1);
        emit provider.fetchFinished(provider.fetches.last(), lyrics(QStringLiteral("preview storage fixture"), c));
        QCOMPARE(controller.document().lines.first().original.first(), QStringLiteral("preview storage fixture"));
        controller.setAdvance(500);
        QCOMPARE(controller.advanceMs(), 500);
        QTest::qWait(80);
        const auto stored = storedLyrics(store, c.metadata);
        QVERIFY(!stored.binding);
        QVERIFY(!stored.document);
        QVERIFY(controller.persistenceStatus().isEmpty());
    }
    void staleImportCommitCannotReplaceNextTrack() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-controller-race-XXXXXX"));
        const StoragePaths paths{temporary.path() + QStringLiteral("/library"),
                                 temporary.path() + QStringLiteral("/cache")};
        LyricsStore store(paths);
        DelayedProvider provider;
        LyricsController controller({&provider}, &store);
        auto a = snapshot();
        auto b = snapshot(2, QStringLiteral("Next Recording"));
        controller.setPlayer(a);
        controller.importFile(writeLrc(temporary.path()));
        controller.setPlayer(b);
        QTRY_VERIFY(!provider.searches.isEmpty());
        const auto c = choice(b);
        emit provider.searchFinished(provider.searches.last(), {{c}, {}});
        emit provider.fetchFinished(provider.fetches.last(), lyrics(QStringLiteral("current B"), c));
        QTest::qWait(80);
        QCOMPARE(controller.document().lines[0].original.first(), QStringLiteral("current B"));
        controller.setPlayer(a);
        QTRY_VERIFY(!controller.document().lines.isEmpty());
        QCOMPARE(controller.document().lines[0].original.first(), QStringLiteral("imported fixture"));
    }
};
QTEST_GUILESS_MAIN(ControllerStorageTests)
#include "test_controller_storage.moc"
