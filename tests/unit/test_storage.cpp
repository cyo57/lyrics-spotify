#include "domain/matchingpolicy.h"
#include "lyrics/lyricparser.h"
#include "storage/lyricsstore.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QUuid>
#include <functional>

using namespace Lyrics;

namespace {
TrackMetadata track(const QString &title = QStringLiteral("Synthetic song")) {
    TrackMetadata result;
    result.title = title;
    result.artists = {QStringLiteral("Test Artist"), QStringLiteral("Guest Artist")};
    result.album = QStringLiteral("Test album");
    result.durationMs = 123456;
    return result;
}

LyricCandidate candidate(const QString &id = QStringLiteral("test-mid")) {
    LyricCandidate result;
    result.source = Source::QQ;
    result.id = id;
    result.secondaryId = QStringLiteral("12345");
    result.metadata = track();
    return result;
}

LyricDocument document(const QString &id = QStringLiteral("test-mid")) {
    auto result = LyricParser::parse(QStringLiteral("[00:00.500]Synthetic first\n[00:01.250]Synthetic second"),
                                     QStringLiteral("[00:00.500]测试翻译"));
    result.source = Source::QQ;
    result.sourceId = id;
    return result;
}

RequestContext context(quint64 id = 1) {
    return {QStringLiteral(":1.42"), 9, 17, 23, id};
}

StoragePaths paths(const QString &root) {
    return {root + QStringLiteral("/library"), root + QStringLiteral("/cache")};
}

WriteResult awaitWrite(LyricsStore &store, const std::function<void()> &action) {
    QSignalSpy spy(&store, &LyricsStore::completed);
    action();
    if (spy.isEmpty() && !spy.wait(4000))
        return {};
    return qvariant_cast<WriteResult>(spy.takeFirst().at(1));
}

LookupResult lookup(LyricsStore &store, const TrackMetadata &metadata, const RequestContext &tag = context()) {
    QSignalSpy spy(&store, &LyricsStore::resolved);
    store.resolve(metadata, tag);
    if (spy.isEmpty() && !spy.wait(4000)) {
        LookupResult result;
        result.error = StorageError{StorageErrorCode::Sql, QStringLiteral("Lookup signal timed out")};
        return result;
    }
    return qvariant_cast<LookupResult>(spy.takeFirst().at(1));
}

class Database {
  public:
    explicit Database(const QString &filename) {
        m_name = QStringLiteral("storage-test-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
        m_database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_name);
        m_database.setDatabaseName(filename);
        m_database.open();
    }
    ~Database() {
        m_database.close();
        m_database = {};
        QSqlDatabase::removeDatabase(m_name);
    }
    bool execute(const QString &sql, const QVariantList &parameters = {}) {
        QSqlQuery query(m_database);
        if (!query.prepare(sql))
            return false;
        for (const auto &parameter : parameters)
            query.addBindValue(parameter);
        const bool result = query.exec();
        if (!result)
            qWarning() << query.lastError().text();
        return result;
    }
    QVariant scalar(const QString &sql) {
        QSqlQuery query(m_database);
        if (!query.exec(sql) || !query.next())
            return {};
        return query.value(0);
    }

  private:
    QString m_name;
    QSqlDatabase m_database;
};

bool writeFile(const QString &filename, const QByteArray &content) {
    QFile file(filename);
    return file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
}

int childWriter(const QString &root) {
    LyricsStore store(paths(root));
    if (!awaitWrite(store, [&] { store.saveDownload(track(), candidate(), document(), context(), false); }).success)
        return 2;
    if (!awaitWrite(store, [&] { store.bind(track(), candidate(), context()); }).success)
        return 3;
    if (!awaitWrite(store, [&] {
             store.setAdvance(track(), LyricsStore::providerReference(candidate()), 275, context());
         }).success)
        return 4;
    return 0;
}
} // namespace

class StorageTest : public QObject {
    Q_OBJECT
  private slots:
    void automaticPolicyRoundTripPreservesDocumentAndSchema() {
        QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/lyric-storage-XXXXXX"));
        QVERIFY(directory.isValid());
        const auto original = document();
        {
            LyricsStore store(paths(directory.path()));
            const auto saved =
                awaitWrite(store, [&] { store.saveDownload(track(), candidate(), original, context()); });
            QVERIFY(saved.success);
            QVERIFY(!saved.error);
            QCOMPARE(saved.reference, LyricsStore::providerReference(candidate()));
            const auto current = lookup(store, track());
            QVERIFY(!current.binding);
            QVERIFY(current.automaticPolicyCurrent);
            QVERIFY(current.document);
        }
        {
            LyricsStore reopened(paths(directory.path()));
            const auto restored = lookup(reopened, track());
            QVERIFY(!restored.error);
            QVERIFY(!restored.binding);
            QVERIFY(restored.automaticPolicyCurrent);
            QVERIFY(restored.candidate);
            QCOMPARE(restored.candidate->id, candidate().id);
            QCOMPARE(restored.candidate->secondaryId, candidate().secondaryId);
            QVERIFY(restored.document);
            QCOMPARE(restored.document->source, original.source);
            QCOMPARE(restored.document->sourceId, original.sourceId);
            QCOMPARE(restored.document->version, original.version);
            QCOMPARE(restored.document->rawOriginal, original.rawOriginal);
            QCOMPARE(restored.document->rawTranslation, original.rawTranslation);
            QCOMPARE(restored.document->lines.at(0).translation, original.lines.at(0).translation);
        }
        Database cache(paths(directory.path()).cacheDirectory + QStringLiteral("/lyrics.sqlite"));
        QCOMPARE(cache.scalar(QStringLiteral("PRAGMA user_version")).toInt(), 1);
        const auto encoded =
            QJsonDocument::fromJson(
                cache.scalar(QStringLiteral("SELECT candidate_json FROM automatic_mappings")).toString().toUtf8())
                .object();
        QCOMPARE(encoded.value(QStringLiteral("automaticMatchPolicyRevision")).toInt(), AutomaticMatchPolicyRevision);
        Database library(paths(directory.path()).libraryDirectory + QStringLiteral("/library.sqlite"));
        QCOMPARE(library.scalar(QStringLiteral("PRAGMA user_version")).toInt(), 1);
        QCOMPARE(library.scalar(QStringLiteral("SELECT count(*) FROM bindings")).toInt(), 0);
    }

    void staleAutomaticPolicyKeepsOfflinePayload_data() {
        QTest::addColumn<QJsonValue>("revision");
        QTest::newRow("missing") << QJsonValue(QJsonValue::Undefined);
        QTest::newRow("old") << QJsonValue(0);
        QTest::newRow("future") << QJsonValue(AutomaticMatchPolicyRevision + 1);
        QTest::newRow("numeric-string") << QJsonValue(QString::number(AutomaticMatchPolicyRevision));
        QTest::newRow("boolean") << QJsonValue(true);
        QTest::newRow("null") << QJsonValue(QJsonValue::Null);
        QTest::newRow("fractional") << QJsonValue(AutomaticMatchPolicyRevision + 0.5);
        QTest::newRow("object") << QJsonValue(QJsonObject{{QStringLiteral("revision"), AutomaticMatchPolicyRevision}});
        QTest::newRow("array") << QJsonValue(QJsonArray{AutomaticMatchPolicyRevision});
    }

    void staleAutomaticPolicyKeepsOfflinePayload() {
        QFETCH(QJsonValue, revision);
        QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/lyric-storage-XXXXXX"));
        const auto original = document();
        const auto cacheFile = paths(directory.path()).cacheDirectory + QStringLiteral("/lyrics.sqlite");
        const auto reference = LyricsStore::providerReference(candidate());
        {
            LyricsStore store(paths(directory.path()));
            QVERIFY(awaitWrite(store, [&] { store.saveDownload(track(), candidate(), original, context()); }).success);
            QVERIFY(awaitWrite(store, [&] { store.setAdvance(track(), reference, 375, context()); }).success);
        }
        QString legacyJson;
        {
            Database cache(cacheFile);
            auto encoded =
                QJsonDocument::fromJson(
                    cache.scalar(QStringLiteral("SELECT candidate_json FROM automatic_mappings")).toString().toUtf8())
                    .object();
            encoded.remove(QStringLiteral("automaticMatchPolicyRevision"));
            if (!revision.isUndefined())
                encoded.insert(QStringLiteral("automaticMatchPolicyRevision"), revision);
            legacyJson = QString::fromUtf8(QJsonDocument(encoded).toJson(QJsonDocument::Compact));
            QVERIFY(cache.execute(QStringLiteral("UPDATE automatic_mappings SET candidate_json=?"), {legacyJson}));
        }
        {
            LyricsStore reopened(paths(directory.path()));
            const auto restored = lookup(reopened, track());
            QVERIFY(!restored.error);
            QVERIFY(!restored.binding);
            QVERIFY(!restored.automaticPolicyCurrent);
            QVERIFY(restored.candidate);
            QCOMPARE(restored.candidate->id, candidate().id);
            QCOMPARE(restored.reference, reference);
            QCOMPARE(restored.advanceMs, 375);
            QVERIFY(restored.document);
            QCOMPARE(restored.document->version, original.version);
            QCOMPARE(restored.document->rawOriginal, original.rawOriginal);
            QCOMPARE(restored.document->rawTranslation, original.rawTranslation);
            QCOMPARE(restored.document->lines.at(0).startMs, original.lines.at(0).startMs);
            QCOMPARE(restored.document->lines.at(0).original, original.lines.at(0).original);
        }
        Database cache(cacheFile);
        QCOMPARE(cache.scalar(QStringLiteral("SELECT count(*) FROM documents")).toInt(), 1);
        QCOMPARE(cache.scalar(QStringLiteral("SELECT count(*) FROM automatic_mappings")).toInt(), 1);
        QCOMPARE(cache.scalar(QStringLiteral("SELECT candidate_json FROM automatic_mappings")).toString(), legacyJson);
        QCOMPARE(cache.scalar(QStringLiteral("PRAGMA user_version")).toInt(), 1);
    }

    void automaticProvenanceDoesNotChangeManualOrImportPriority() {
        QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/lyric-storage-XXXXXX"));
        const auto manual = candidate(QStringLiteral("manual-mid"));
        const auto automatic = candidate(QStringLiteral("automatic-mid"));
        const auto importedTrack = track(QStringLiteral("Imported song"));
        const auto filename = directory.filePath(QStringLiteral("import.lrc"));
        QVERIFY(writeFile(filename, QByteArray("[00:01]Durable import")));
        QString importedReference;
        {
            LyricsStore store(paths(directory.path()));
            QVERIFY(awaitWrite(store, [&] {
                        store.saveDownload(track(), automatic, document(automatic.id), context());
                    }).success);
            QVERIFY(awaitWrite(store, [&] {
                        store.saveDownload(track(), manual, document(manual.id), context(), false);
                    }).success);
            QVERIFY(awaitWrite(store, [&] { store.bind(track(), manual, context()); }).success);
            QVERIFY(awaitWrite(store, [&] {
                        store.setAdvance(track(), LyricsStore::providerReference(manual), 250, context());
                    }).success);
            const auto imported = awaitWrite(store, [&] { store.importFile(importedTrack, filename, context()); });
            QVERIFY(imported.success);
            importedReference = imported.reference;
            QVERIFY(awaitWrite(store, [&] {
                        store.saveDownload(importedTrack, automatic, document(automatic.id), context());
                    }).success);
            QVERIFY(awaitWrite(store, [&] {
                        store.setAdvance(importedTrack, importedReference, -125, context());
                    }).success);
        }
        {
            Database cache(paths(directory.path()).cacheDirectory + QStringLiteral("/lyrics.sqlite"));
            auto encoded = QJsonDocument::fromJson(
                               cache.scalar(QStringLiteral("SELECT candidate_json FROM automatic_mappings LIMIT 1"))
                                   .toString()
                                   .toUtf8())
                               .object();
            encoded.remove(QStringLiteral("automaticMatchPolicyRevision"));
            QVERIFY(cache.execute(QStringLiteral("UPDATE automatic_mappings SET candidate_json=?"),
                                  {QString::fromUtf8(QJsonDocument(encoded).toJson(QJsonDocument::Compact))}));
            Database library(paths(directory.path()).libraryDirectory + QStringLiteral("/library.sqlite"));
            auto binding = QJsonDocument::fromJson(
                               library
                                   .scalar(QStringLiteral("SELECT candidate_json FROM bindings WHERE candidate_json "
                                                          "IS NOT NULL"))
                                   .toString()
                                   .toUtf8())
                               .object();
            QVERIFY(!binding.contains(QStringLiteral("automaticMatchPolicyRevision")));
            // A stray automatic-policy field must never make a manual binding refreshable.
            binding.insert(QStringLiteral("automaticMatchPolicyRevision"), QStringLiteral("malformed"));
            QVERIFY(
                library.execute(QStringLiteral("UPDATE bindings SET candidate_json=? WHERE candidate_json IS NOT NULL"),
                                {QString::fromUtf8(QJsonDocument(binding).toJson(QJsonDocument::Compact))}));
        }
        QVERIFY(QFile::remove(filename));
        LyricsStore reopened(paths(directory.path()));
        const auto bound = lookup(reopened, track());
        QVERIFY(!bound.error);
        QVERIFY(bound.binding);
        QVERIFY(!bound.automaticPolicyCurrent);
        QVERIFY(bound.candidate);
        QCOMPARE(bound.candidate->id, manual.id);
        QVERIFY(bound.document);
        QCOMPARE(bound.document->sourceId, manual.id);
        QCOMPARE(bound.advanceMs, 250);
        const auto imported = lookup(reopened, importedTrack);
        QVERIFY(!imported.error);
        QVERIFY(imported.binding);
        QVERIFY(!imported.automaticPolicyCurrent);
        QVERIFY(!imported.candidate);
        QCOMPARE(imported.reference, importedReference);
        QCOMPARE(imported.advanceMs, -125);
        QVERIFY(imported.document);
        QCOMPARE(imported.document->source, Source::Local);
        QCOMPARE(imported.document->rawOriginal, QStringLiteral("[00:01]Durable import"));
    }

    void policyRefreshReplacesOnlyMappingAndPreservesAdjustments() {
        QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/lyric-storage-XXXXXX"));
        const auto previous = candidate(QStringLiteral("old-policy-mid"));
        const auto revised = candidate(QStringLiteral("new-policy-mid"));
        const auto previousReference = LyricsStore::providerReference(previous);
        const auto revisedReference = LyricsStore::providerReference(revised);
        const auto cacheFile = paths(directory.path()).cacheDirectory + QStringLiteral("/lyrics.sqlite");
        {
            LyricsStore store(paths(directory.path()));
            QVERIFY(awaitWrite(store, [&] {
                        store.saveDownload(track(), previous, document(previous.id), context());
                    }).success);
            QVERIFY(awaitWrite(store, [&] { store.setAdvance(track(), previousReference, 450, context()); }).success);
            QVERIFY(awaitWrite(store, [&] { store.setAdvance(track(), revisedReference, -150, context()); }).success);
        }
        {
            Database cache(cacheFile);
            auto encoded =
                QJsonDocument::fromJson(
                    cache.scalar(QStringLiteral("SELECT candidate_json FROM automatic_mappings")).toString().toUtf8())
                    .object();
            encoded.remove(QStringLiteral("automaticMatchPolicyRevision"));
            QVERIFY(cache.execute(QStringLiteral("UPDATE automatic_mappings SET candidate_json=?"),
                                  {QString::fromUtf8(QJsonDocument(encoded).toJson(QJsonDocument::Compact))}));
        }
        {
            LyricsStore reopened(paths(directory.path()));
            const auto old = lookup(reopened, track());
            QVERIFY(old.document);
            QVERIFY(!old.automaticPolicyCurrent);
            QCOMPARE(old.reference, previousReference);
            QCOMPARE(old.advanceMs, 450);
            const auto saved =
                awaitWrite(reopened, [&] { reopened.saveDownload(track(), revised, document(revised.id), context()); });
            QVERIFY(saved.success);
            QCOMPARE(saved.advanceMs, -150);
        }
        LyricsStore reopened(paths(directory.path()));
        const auto current = lookup(reopened, track());
        QVERIFY(!current.error);
        QVERIFY(!current.binding);
        QVERIFY(current.automaticPolicyCurrent);
        QCOMPARE(current.reference, revisedReference);
        QCOMPARE(current.advanceMs, -150);
        QVERIFY(current.document);
        QCOMPARE(current.document->sourceId, revised.id);
        Database cache(cacheFile);
        QCOMPARE(cache.scalar(QStringLiteral("SELECT count(*) FROM documents")).toInt(), 2);
        QCOMPARE(cache.scalar(QStringLiteral("SELECT count(*) FROM automatic_mappings")).toInt(), 1);
        QCOMPARE(cache.scalar(QStringLiteral("SELECT raw_original FROM documents WHERE reference='qq:old-policy-mid'"))
                     .toString(),
                 document(previous.id).rawOriginal);
        Database library(paths(directory.path()).libraryDirectory + QStringLiteral("/library.sqlite"));
        QCOMPARE(library.scalar(QStringLiteral("SELECT count(*) FROM bindings")).toInt(), 0);
        QCOMPARE(library.scalar(QStringLiteral("SELECT count(*) FROM adjustments")).toInt(), 2);
    }

    void downloadCompletionRestoresOnlyItsReferenceAdjustment() {
        QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/lyric-storage-XXXXXX"));
        const auto first = candidate(QStringLiteral("first-mid"));
        const auto second = candidate(QStringLiteral("second-mid"));
        const auto third = candidate(QStringLiteral("third-mid"));
        const auto firstReference = LyricsStore::providerReference(first);
        const auto secondReference = LyricsStore::providerReference(second);
        LyricsStore store(paths(directory.path()));
        QVERIFY(awaitWrite(store, [&] { store.setAdvance(track(), firstReference, 300, context()); }).success);
        QVERIFY(awaitWrite(store, [&] { store.setAdvance(track(), secondReference, -200, context()); }).success);
        const auto firstDownload =
            awaitWrite(store, [&] { store.saveDownload(track(), first, document(first.id), context()); });
        QVERIFY(firstDownload.success);
        QVERIFY(!firstDownload.error);
        QCOMPARE(firstDownload.advanceMs, 300);
        QCOMPARE(lookup(store, track()).advanceMs, 300);
        const auto secondDownload =
            awaitWrite(store, [&] { store.saveDownload(track(), second, document(second.id), context()); });
        QVERIFY(secondDownload.success);
        QVERIFY(!secondDownload.error);
        QCOMPARE(secondDownload.advanceMs, -200);
        QCOMPARE(lookup(store, track()).advanceMs, -200);
        const auto thirdDownload =
            awaitWrite(store, [&] { store.saveDownload(track(), third, document(third.id), context()); });
        QVERIFY(thirdDownload.success);
        QCOMPARE(thirdDownload.advanceMs, 0);
        QCOMPARE(lookup(store, track()).advanceMs, 0);
        const auto firstAgain =
            awaitWrite(store, [&] { store.saveDownload(track(), first, document(first.id), context()); });
        QVERIFY(firstAgain.success);
        QCOMPARE(firstAgain.advanceMs, 300);
        Database library(paths(directory.path()).libraryDirectory + QStringLiteral("/library.sqlite"));
        QCOMPARE(library.scalar(QStringLiteral("SELECT count(*) FROM adjustments")).toInt(), 2);
    }

    void unavailableAdjustmentDoesNotFailCommittedDownload() {
        QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/lyric-storage-XXXXXX"));
        auto locations = paths(directory.path());
        locations.libraryDirectory = directory.filePath(QStringLiteral("library-is-a-file"));
        QVERIFY(writeFile(locations.libraryDirectory, QByteArray("preserved sentinel")));
        LyricsStore store(locations);
        const auto saved = awaitWrite(store, [&] { store.saveDownload(track(), candidate(), document(), context()); });
        QVERIFY(saved.success);
        QVERIFY(saved.error);
        QCOMPARE(saved.error->code, StorageErrorCode::Open);
        QCOMPARE(saved.reference, LyricsStore::providerReference(candidate()));
        const auto restored = lookup(store, track());
        QVERIFY(restored.error);
        QCOMPARE(restored.error->code, StorageErrorCode::Open);
        QVERIFY(restored.document);
        QVERIFY(restored.automaticPolicyCurrent);
        QCOMPARE(restored.document->rawOriginal, document().rawOriginal);
        const auto binding = awaitWrite(store, [&] { store.bind(track(), candidate(), context()); });
        QVERIFY(!binding.success);
        QVERIFY(binding.error);
        QCOMPARE(binding.error->code, StorageErrorCode::Open);
        Database cache(locations.cacheDirectory + QStringLiteral("/lyrics.sqlite"));
        QCOMPARE(cache.scalar(QStringLiteral("SELECT count(*) FROM documents")).toInt(), 1);
        QCOMPARE(cache.scalar(QStringLiteral("SELECT count(*) FROM automatic_mappings")).toInt(), 1);
    }

    void invalidAutomaticAdjustmentKeepsVerifiedOfflineDocument_data() {
        QTest::addColumn<qint64>("invalidAdvance");
        QTest::newRow("too-far-forward") << qint64(24 * 60 * 60 * 1000LL + 1);
        QTest::newRow("too-far-backward") << qint64(-24 * 60 * 60 * 1000LL - 1);
    }

    void invalidAutomaticAdjustmentKeepsVerifiedOfflineDocument() {
        QFETCH(qint64, invalidAdvance);
        QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/lyric-storage-XXXXXX"));
        const auto locations = paths(directory.path());
        const auto original = document();
        const auto reference = LyricsStore::providerReference(candidate());
        {
            LyricsStore store(locations);
            QVERIFY(awaitWrite(store, [&] { store.saveDownload(track(), candidate(), original, context()); }).success);
            QVERIFY(awaitWrite(store, [&] { store.setAdvance(track(), reference, 150, context()); }).success);
        }
        {
            Database library(locations.libraryDirectory + QStringLiteral("/library.sqlite"));
            QVERIFY(library.execute(QStringLiteral("UPDATE adjustments SET advance_ms=?"), {invalidAdvance}));
        }
        {
            LyricsStore reopened(locations);
            const auto saved =
                awaitWrite(reopened, [&] { reopened.saveDownload(track(), candidate(), original, context()); });
            QVERIFY(saved.success);
            QVERIFY(saved.error);
            QCOMPARE(saved.error->code, StorageErrorCode::InvalidData);
            QCOMPARE(saved.reference, reference);
            QCOMPARE(saved.advanceMs, 0);
        }
        LyricsStore reopened(locations);
        const auto restored = lookup(reopened, track());
        QVERIFY(restored.error);
        QCOMPARE(restored.error->code, StorageErrorCode::InvalidData);
        QVERIFY(!restored.binding);
        QVERIFY(restored.automaticPolicyCurrent);
        QVERIFY(restored.candidate);
        QCOMPARE(restored.candidate->id, candidate().id);
        QCOMPARE(restored.reference, reference);
        QCOMPARE(restored.advanceMs, 0);
        QVERIFY(restored.document);
        QCOMPARE(restored.document->source, original.source);
        QCOMPARE(restored.document->sourceId, original.sourceId);
        QCOMPARE(restored.document->rawOriginal, original.rawOriginal);
        QCOMPARE(restored.document->rawTranslation, original.rawTranslation);
        QCOMPARE(restored.document->lines.at(0).original, original.lines.at(0).original);
        Database cache(locations.cacheDirectory + QStringLiteral("/lyrics.sqlite"));
        QCOMPARE(cache.scalar(QStringLiteral("SELECT count(*) FROM documents")).toInt(), 1);
        QCOMPARE(cache.scalar(QStringLiteral("SELECT count(*) FROM automatic_mappings")).toInt(), 1);
        Database library(locations.libraryDirectory + QStringLiteral("/library.sqlite"));
        QCOMPARE(library.scalar(QStringLiteral("SELECT advance_ms FROM adjustments")).toLongLong(), invalidAdvance);
    }

    void processRestartRestoresExactProviderAndOffset() {
        QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/lyric-storage-XXXXXX"));
        QVERIFY(directory.isValid());
        QProcess child;
        child.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--storage-child"), directory.path()});
        QVERIFY(child.waitForFinished(10000));
        QCOMPARE(child.exitCode(), 0);
        LyricsStore reopened(paths(directory.path()));
        const auto restored = lookup(reopened, track());
        QVERIFY(!restored.error);
        QVERIFY(restored.binding);
        QVERIFY(restored.candidate);
        QCOMPARE(restored.candidate->id, QStringLiteral("test-mid"));
        QCOMPARE(restored.candidate->secondaryId, QStringLiteral("12345"));
        QVERIFY(restored.document);
        QCOMPARE(restored.document->source, Source::QQ);
        QCOMPARE(restored.document->sourceId, QStringLiteral("test-mid"));
        QCOMPARE(restored.document->lines.at(0).translation, QStringList{QStringLiteral("测试翻译")});
        QCOMPARE(restored.advanceMs, 275);
    }

    void copiedImportSurvivesDeletionAndCacheClear() {
        QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/lyric-storage-XXXXXX"));
        QVERIFY(directory.isValid());
        const auto filename = directory.filePath(QStringLiteral("source.lrc"));
        const auto original = QByteArray::fromHex("efbbbf") +
                              QByteArray("[offset:+100]\n[00:00.50][00:01.250]Alpha\n[00:00.500]Also alpha\n");
        QVERIFY(writeFile(filename, original));
        QString reference;
        {
            LyricsStore store(paths(directory.path()));
            const auto imported = awaitWrite(store, [&] { store.importFile(track(), filename, context()); });
            QVERIFY2(imported.success,
                     qPrintable(imported.error ? imported.error->message : QStringLiteral("No import result")));
            QVERIFY(imported.document);
            reference = imported.reference;
            QVERIFY(reference.startsWith(QStringLiteral("local:")));
            QCOMPARE(imported.document->lines.size(), 2);
            QCOMPARE(imported.document->lines.at(0).startMs, 400);
            QCOMPARE(imported.document->lines.at(0).original.size(), 2);
            QCOMPARE(imported.document->lines.at(1).startMs, 1150);
            QVERIFY(awaitWrite(store, [&] { store.setAdvance(track(), reference, 175, context()); }).success);
            QVERIFY(awaitWrite(store, [&] {
                        store.saveDownload(track(QStringLiteral("Other song")), candidate(), document(), context());
                    }).success);
            QVERIFY(awaitWrite(store, [&] { store.clearCache(context()); }).success);
            QVERIFY(!lookup(store, track(QStringLiteral("Other song"))).document);
        }
        QVERIFY(QFile::remove(filename));
        LyricsStore reopened(paths(directory.path()));
        const auto restored = lookup(reopened, track());
        QVERIFY(!restored.error);
        QVERIFY(restored.binding);
        QVERIFY(!restored.candidate);
        QCOMPARE(restored.reference, reference);
        QCOMPARE(restored.advanceMs, 175);
        QVERIFY(restored.document);
        QCOMPARE(restored.document->source, Source::Local);
        QCOMPARE(restored.document->lines.size(), 2);
        QCOMPARE(restored.document->rawOriginal.toUtf8(), original.mid(3));
    }

    void cacheMissKeepsManualBindingAndDocumentSpecificOffset() {
        QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/lyric-storage-XXXXXX"));
        LyricsStore store(paths(directory.path()));
        QVERIFY(awaitWrite(store, [&] { store.bind(track(), candidate(), context()); }).success);
        const auto firstReference = LyricsStore::providerReference(candidate());
        QVERIFY(awaitWrite(store, [&] { store.setAdvance(track(), firstReference, 350, context()); }).success);
        QVERIFY(awaitWrite(store, [&] { store.clearCache(context()); }).success);
        auto restored = lookup(store, track());
        QVERIFY(restored.binding);
        QVERIFY(restored.candidate);
        QVERIFY(!restored.document);
        QCOMPARE(restored.candidate->id, QStringLiteral("test-mid"));
        QCOMPARE(restored.advanceMs, 350);
        const auto other = candidate(QStringLiteral("alternate-mid"));
        QVERIFY(awaitWrite(store, [&] { store.bind(track(), other, context()); }).success);
        QCOMPARE(lookup(store, track()).advanceMs, 0);
        QVERIFY(awaitWrite(store, [&] { store.bind(track(), candidate(), context()); }).success);
        QCOMPARE(lookup(store, track()).advanceMs, 350);
        QVERIFY(awaitWrite(store, [&] { store.resetBinding(track(), context()); }).success);
        QVERIFY(!lookup(store, track()).binding);
    }

    void recordingVersionsAndFullTuplePreventFalseBinding() {
        QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/lyric-storage-XXXXXX"));
        {
            LyricsStore store(paths(directory.path()));
            QVERIFY(awaitWrite(store, [&] { store.bind(track(), candidate(), context()); }).success);
            auto normalized = track(QStringLiteral("Ｓｙｎｔｈｅｔｉｃ song"));
            normalized.artists = {QStringLiteral("guest ARTIST"), QStringLiteral("test artist")};
            QVERIFY(lookup(store, normalized).binding);
            QVERIFY(!lookup(store, track(QStringLiteral("Synthetic song (Live)"))).binding);
            auto distinct = track();
            distinct.durationMs = 222000;
            QVERIFY(!lookup(store, distinct).binding);
        }
        const auto live = track(QStringLiteral("Synthetic song (Live)"));
        {
            Database database(paths(directory.path()).libraryDirectory + QStringLiteral("/library.sqlite"));
            QVERIFY(database.execute(QStringLiteral("UPDATE bindings SET track_hash=?"), {recordingKey(live)}));
        }
        LyricsStore reopened(paths(directory.path()));
        QVERIFY(!lookup(reopened, live).binding);
    }

    void cacheVersionAndCorruptionReparseOrMiss() {
        QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/lyric-storage-XXXXXX"));
        const auto cacheFile = paths(directory.path()).cacheDirectory + QStringLiteral("/lyrics.sqlite");
        {
            LyricsStore store(paths(directory.path()));
            QVERIFY(
                awaitWrite(store, [&] { store.saveDownload(track(), candidate(), document(), context()); }).success);
            QVERIFY(awaitWrite(store, [&] { store.bind(track(), candidate(), context()); }).success);
        }
        {
            Database database(cacheFile);
            QVERIFY(database.execute(QStringLiteral("UPDATE documents SET parser_version=0,normalized_json='broken'")));
        }
        {
            LyricsStore store(paths(directory.path()));
            const auto restored = lookup(store, track());
            QVERIFY(restored.binding);
            QVERIFY(restored.document);
            QCOMPARE(restored.document->version, 1);
            QCOMPARE(restored.document->lines.at(0).original.at(0), QStringLiteral("Synthetic first"));
        }
        {
            Database database(cacheFile);
            QCOMPARE(database.scalar(QStringLiteral("SELECT parser_version FROM documents")).toInt(), 1);
            QVERIFY(database.execute(QStringLiteral("UPDATE documents SET normalized_json='broken'")));
        }
        {
            LyricsStore store(paths(directory.path()));
            QVERIFY(lookup(store, track()).document);
        }
        {
            Database database(cacheFile);
            QVERIFY(database.execute(QStringLiteral("UPDATE documents SET raw_original='unexpected altered content'")));
        }
        {
            LyricsStore store(paths(directory.path()));
            const auto missing = lookup(store, track());
            QVERIFY(missing.binding);
            QVERIFY(missing.candidate);
            QVERIFY(!missing.document);
            QCOMPARE(missing.candidate->id, candidate().id);
        }
        Database database(cacheFile);
        QCOMPARE(database.scalar(QStringLiteral("SELECT count(*) FROM documents")).toInt(), 0);
        QCOMPARE(database.scalar(QStringLiteral("SELECT count(*) FROM automatic_mappings")).toInt(), 0);
    }

    void corruptedSourceCannotMasqueradeAsBoundDocument() {
        QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/lyric-storage-XXXXXX"));
        {
            LyricsStore store(paths(directory.path()));
            QVERIFY(
                awaitWrite(store, [&] { store.saveDownload(track(), candidate(), document(), context()); }).success);
            QVERIFY(awaitWrite(store, [&] { store.bind(track(), candidate(), context()); }).success);
        }
        {
            Database database(paths(directory.path()).cacheDirectory + QStringLiteral("/lyrics.sqlite"));
            QVERIFY(database.execute(QStringLiteral("UPDATE documents SET source_id='another-song'")));
        }
        LyricsStore store(paths(directory.path()));
        const auto missing = lookup(store, track());
        QVERIFY(missing.binding);
        QVERIFY(missing.candidate);
        QVERIFY(!missing.document);
    }

    void failedImportRollsBackBothContentAndBinding() {
        QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/lyric-storage-XXXXXX"));
        const auto filename = directory.filePath(QStringLiteral("source.lrc"));
        QVERIFY(writeFile(filename, QByteArray("[00:01]Atomic import")));
        LyricsStore store(paths(directory.path()));
        QVERIFY(awaitWrite(store, [&] { store.bind(track(), candidate(), context()); }).success);
        {
            Database database(paths(directory.path()).libraryDirectory + QStringLiteral("/library.sqlite"));
            QVERIFY(database.execute(QStringLiteral("CREATE TRIGGER reject_binding BEFORE INSERT ON bindings BEGIN "
                                                    "SELECT RAISE(ABORT,'test write failure'); END")));
        }
        const auto failed = awaitWrite(store, [&] { store.importFile(track(), filename, context()); });
        QVERIFY(!failed.success);
        QVERIFY(failed.error);
        QCOMPARE(failed.error->code, StorageErrorCode::Sql);
        QVERIFY(failed.error->message.contains(QStringLiteral("test write failure")));
        QVERIFY(!failed.document);
        QVERIFY(failed.reference.isEmpty());
        const auto previous = lookup(store, track());
        QVERIFY(previous.binding);
        QCOMPARE(previous.candidate->id, candidate().id);
        Database database(paths(directory.path()).libraryDirectory + QStringLiteral("/library.sqlite"));
        QCOMPARE(database.scalar(QStringLiteral("SELECT count(*) FROM imports")).toInt(), 0);
    }

    void importsRejectInvalidUtf8AndOversizedFiles() {
        QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/lyric-storage-XXXXXX"));
        LyricsStore store(paths(directory.path()));
        const auto filename = directory.filePath(QStringLiteral("invalid.lrc"));
        QVERIFY(writeFile(filename, QByteArray::fromHex("5b30303a30315dfffe")));
        const auto invalid = awaitWrite(store, [&] { store.importFile(track(), filename, context()); });
        QVERIFY(!invalid.success);
        QCOMPARE(invalid.error->code, StorageErrorCode::InvalidData);
        QVERIFY(writeFile(filename, QByteArray(2 * 1024 * 1024 + 1, 'x')));
        const auto oversized = awaitWrite(store, [&] { store.importFile(track(), filename, context()); });
        QVERIFY(!oversized.success);
        QCOMPARE(oversized.error->code, StorageErrorCode::InvalidData);
        QVERIFY(writeFile(filename, QByteArray("[00:99]Invalid timestamp")));
        const auto malformed = awaitWrite(store, [&] { store.importFile(track(), filename, context()); });
        QVERIFY(!malformed.success);
        QCOMPARE(malformed.error->code, StorageErrorCode::InvalidData);
        QVERIFY(!lookup(store, track()).binding);
    }

    void openFailurePreservesBindingAndReportsFailure() {
        QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/lyric-storage-XXXXXX"));
        auto locations = paths(directory.path());
        locations.cacheDirectory = directory.filePath(QStringLiteral("cache-is-a-file"));
        QVERIFY(writeFile(locations.cacheDirectory, QByteArray("sentinel")));
        LyricsStore store(locations);
        QVERIFY(awaitWrite(store, [&] { store.bind(track(), candidate(), context()); }).success);
        const auto reference = LyricsStore::providerReference(candidate());
        QVERIFY(awaitWrite(store, [&] { store.setAdvance(track(), reference, 400, context()); }).success);
        const auto restored = lookup(store, track());
        QVERIFY(restored.binding);
        QVERIFY(restored.candidate);
        QVERIFY(!restored.document);
        QCOMPARE(restored.advanceMs, 400);
        QVERIFY(restored.error);
        QCOMPARE(restored.error->code, StorageErrorCode::Open);
        const auto failed = awaitWrite(store, [&] { store.saveDownload(track(), candidate(), document(), context()); });
        QVERIFY(!failed.success);
        QVERIFY(failed.error);
        QCOMPARE(failed.error->code, StorageErrorCode::Open);
    }

    void unsupportedSchemaPreservesOriginalData() {
        QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/lyric-storage-XXXXXX"));
        const auto databaseFile = directory.filePath(QStringLiteral("library.sqlite"));
        {
            Database database(databaseFile);
            QVERIFY(database.execute(QStringLiteral("CREATE TABLE precious(payload TEXT)")));
            QVERIFY(database.execute(QStringLiteral("INSERT INTO precious VALUES('original user data')")));
            QVERIFY(database.execute(QStringLiteral("PRAGMA user_version=99")));
        }
        QFile original(databaseFile);
        QVERIFY(original.open(QIODevice::ReadOnly));
        const auto before = original.readAll();
        original.close();
        {
            LyricsStore store({directory.path(), directory.filePath(QStringLiteral("cache"))});
            const auto failed = awaitWrite(store, [&] { store.bind(track(), candidate(), context()); });
            QVERIFY(!failed.success);
            QCOMPARE(failed.error->code, StorageErrorCode::UnsupportedSchema);
        }
        QVERIFY(original.open(QIODevice::ReadOnly));
        QCOMPARE(original.readAll(), before);
        Database database(databaseFile);
        QCOMPARE(database.scalar(QStringLiteral("SELECT payload FROM precious")).toString(),
                 QStringLiteral("original user data"));
    }

    void slowWorkerKeepsUiResponsiveAndPreservesTags() {
        QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/lyric-storage-XXXXXX"));
        LyricsStore store(paths(directory.path()));
        QVERIFY(awaitWrite(store, [&] { store.bind(track(), candidate(), context()); }).success);
        Database locked(paths(directory.path()).libraryDirectory + QStringLiteral("/library.sqlite"));
        QVERIFY(locked.execute(QStringLiteral("BEGIN EXCLUSIVE")));
        int ticks = 0;
        QTimer timer;
        timer.setInterval(5);
        connect(&timer, &QTimer::timeout, this, [&] { ++ticks; });
        timer.start();
        QSignalSpy spy(&store, &LyricsStore::resolved);
        const auto delayed = context(100);
        QElapsedTimer elapsed;
        elapsed.start();
        store.resolve(track(), delayed);
        QVERIFY(spy.wait(3000));
        QVERIFY(elapsed.elapsed() >= 300);
        QVERIFY(ticks >= 10);
        const auto first = spy.takeFirst();
        QVERIFY(qvariant_cast<RequestContext>(first.at(0)) == delayed);
        QVERIFY(qvariant_cast<LookupResult>(first.at(1)).error);
        QVERIFY(locked.execute(QStringLiteral("ROLLBACK")));
        const auto restarted = RequestContext{QStringLiteral(":1.99"), 10, 19, 30, 101};
        store.resolve(track(), restarted);
        QVERIFY(spy.wait(3000));
        QVERIFY(qvariant_cast<RequestContext>(spy.first().at(0)) == restarted);
        QVERIFY(qvariant_cast<LookupResult>(spy.first().at(1)).binding);
    }

    void boundedCacheEvictsMappingsWithoutTouchingManualChoice() {
        QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/lyric-storage-XXXXXX"));
        LyricsStore store(paths(directory.path()), nullptr, {2, 8192});
        const auto a = track(QStringLiteral("A"));
        const auto b = track(QStringLiteral("B"));
        const auto c = track(QStringLiteral("C"));
        QVERIFY(awaitWrite(store, [&] {
                    store.saveDownload(a, candidate(QStringLiteral("a")), document(QStringLiteral("a")), context());
                }).success);
        QVERIFY(awaitWrite(store, [&] { store.bind(b, candidate(QStringLiteral("b")), context()); }).success);
        QTest::qWait(2);
        QVERIFY(awaitWrite(store, [&] {
                    store.saveDownload(b, candidate(QStringLiteral("b")), document(QStringLiteral("b")), context());
                }).success);
        QTest::qWait(2);
        QVERIFY(lookup(store, a).document);
        QTest::qWait(2);
        QVERIFY(awaitWrite(store, [&] {
                    store.saveDownload(c, candidate(QStringLiteral("c")), document(QStringLiteral("c")), context());
                }).success);
        QVERIFY(lookup(store, a).document);
        const auto evicted = lookup(store, b);
        QVERIFY(evicted.binding);
        QVERIFY(evicted.candidate);
        QVERIFY(!evicted.document);
        QVERIFY(lookup(store, c).document);
        Database database(paths(directory.path()).cacheDirectory + QStringLiteral("/lyrics.sqlite"));
        QCOMPARE(database.scalar(QStringLiteral("SELECT count(*) FROM documents")).toInt(), 2);
        QCOMPARE(database.scalar(QStringLiteral("SELECT count(*) FROM automatic_mappings")).toInt(), 2);
        QVERIFY(database.scalar(QStringLiteral("SELECT sum(bytes) FROM documents")).toLongLong() <= 8192);
    }

    void byteBoundRejectsOversizedDownloads() {
        QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/lyric-storage-XXXXXX"));
        LyricsStore store(paths(directory.path()), nullptr, {100, 100});
        const auto failed = awaitWrite(store, [&] { store.saveDownload(track(), candidate(), document(), context()); });
        QVERIFY(!failed.success);
        QCOMPARE(failed.error->code, StorageErrorCode::InvalidData);
        QVERIFY(!lookup(store, track()).document);
    }

    void provenEnrichmentCopiesImportsAndOffsetsConservatively() {
        QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/lyric-storage-XXXXXX"));
        const auto filename = directory.filePath(QStringLiteral("import.lrc"));
        QVERIFY(writeFile(filename, QByteArray("[00:01]Alias import")));
        auto initial = track();
        initial.album.reset();
        initial.durationMs.reset();
        const auto enriched = track();
        LyricsStore store(paths(directory.path()));
        const auto imported = awaitWrite(store, [&] { store.importFile(initial, filename, context()); });
        QVERIFY2(imported.success,
                 qPrintable(imported.error ? imported.error->message : QStringLiteral("No import result")));
        QVERIFY(awaitWrite(store, [&] { store.setAdvance(initial, imported.reference, 125, context()); }).success);
        QVERIFY(!lookup(store, enriched).binding);
        QVERIFY(awaitWrite(store, [&] { store.aliasMetadata(initial, enriched, context()); }).success);
        const auto restored = lookup(store, enriched);
        QVERIFY(restored.binding);
        QVERIFY(restored.document);
        QCOMPARE(restored.reference, imported.reference);
        QCOMPARE(restored.advanceMs, 125);
        QVERIFY(lookup(store, initial).binding);
        auto live = enriched;
        live.title += QStringLiteral(" (Live)");
        const auto refused = awaitWrite(store, [&] { store.aliasMetadata(enriched, live, context()); });
        QVERIFY(!refused.success);
        QCOMPARE(refused.error->code, StorageErrorCode::InvalidMetadata);
        auto changedKnown = enriched;
        changedKnown.durationMs = 222000;
        QVERIFY(!awaitWrite(store, [&] { store.aliasMetadata(enriched, changedKnown, context()); }).success);
        QVERIFY(!lookup(store, live).binding);
    }

    void enrichmentCannotOverwriteExistingManualBinding() {
        QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/lyric-storage-XXXXXX"));
        LyricsStore store(paths(directory.path()));
        auto initial = track();
        initial.durationMs.reset();
        QVERIFY(awaitWrite(store, [&] {
                    store.bind(initial, candidate(QStringLiteral("old-choice")), context());
                }).success);
        QVERIFY(awaitWrite(store, [&] {
                    store.bind(track(), candidate(QStringLiteral("new-choice")), context());
                }).success);
        QVERIFY(!awaitWrite(store, [&] { store.aliasMetadata(initial, track(), context()); }).success);
        QCOMPARE(lookup(store, track()).candidate->id, QStringLiteral("new-choice"));
        QCOMPARE(lookup(store, initial).candidate->id, QStringLiteral("old-choice"));
    }

    void incompleteIdentityIsNeverPersisted() {
        QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/lyric-storage-XXXXXX"));
        LyricsStore store(paths(directory.path()));
        auto incomplete = track();
        incomplete.artists.clear();
        const auto failed = awaitWrite(store, [&] { store.bind(incomplete, candidate(), context()); });
        QVERIFY(!failed.success);
        QCOMPARE(failed.error->code, StorageErrorCode::InvalidMetadata);
        QVERIFY(!lookup(store, incomplete).binding);
    }

    void downloadedProvenanceMustMatchCandidate() {
        QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/lyric-storage-XXXXXX"));
        LyricsStore store(paths(directory.path()));
        auto incorrect = document();
        incorrect.source = Source::NetEase;
        auto result = awaitWrite(store, [&] { store.saveDownload(track(), candidate(), incorrect, context()); });
        QVERIFY(!result.success);
        QCOMPARE(result.error->code, StorageErrorCode::InvalidData);
        incorrect = document(QStringLiteral("other-source-id"));
        result = awaitWrite(store, [&] { store.saveDownload(track(), candidate(), incorrect, context()); });
        QVERIFY(!result.success);
        QCOMPARE(result.error->code, StorageErrorCode::InvalidData);
        auto invalid = candidate();
        invalid.source = static_cast<Source>(999);
        result = awaitWrite(store, [&] { store.bind(track(), invalid, context()); });
        QVERIFY(!result.success);
        QCOMPARE(result.error->code, StorageErrorCode::InvalidData);
        QVERIFY(!lookup(store, track()).document);
    }

    void untranslatedAndInstrumentalDocumentsRemainCacheable() {
        QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/lyric-storage-XXXXXX"));
        LyricsStore store(paths(directory.path()));
        auto untranslated = LyricParser::parse(QStringLiteral("[00:01]Original only"));
        untranslated.source = Source::QQ;
        untranslated.sourceId = candidate().id;
        QVERIFY(awaitWrite(store, [&] { store.saveDownload(track(), candidate(), untranslated, context()); }).success);
        const auto restored = lookup(store, track());
        QVERIFY(restored.document);
        QVERIFY(restored.document->lines.at(0).translation.isEmpty());
        auto instrumental = LyricParser::parse(QString());
        instrumental.instrumental = true;
        auto instrumentalCandidate = candidate(QStringLiteral("456"));
        instrumentalCandidate.source = Source::NetEase;
        instrumental.source = Source::NetEase;
        instrumental.sourceId = instrumentalCandidate.id;
        const auto other = track(QStringLiteral("Instrumental recording"));
        QVERIFY(awaitWrite(store, [&] {
                    store.saveDownload(other, instrumentalCandidate, instrumental, context());
                }).success);
        const auto restoredInstrumental = lookup(store, other);
        QVERIFY(restoredInstrumental.document);
        QVERIFY(restoredInstrumental.document->instrumental);
        QCOMPARE(restoredInstrumental.document->source, Source::NetEase);
        QCOMPARE(restoredInstrumental.document->sourceId, QStringLiteral("456"));
        QVERIFY(restoredInstrumental.document->lines.isEmpty());
    }
};

int main(int argc, char **argv) {
    QCoreApplication application(argc, argv);
    const auto arguments = application.arguments();
    if (arguments.size() == 3 && arguments.at(1) == QStringLiteral("--storage-child"))
        return childWriter(arguments.at(2));
    StorageTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_storage.moc"
