#include "lyricsstore.h"
#include "domain/matchingpolicy.h"
#include "lyrics/lyricparser.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QUuid>
#include <algorithm>

namespace Lyrics {
namespace {
constexpr int SchemaVersion = 1;
constexpr int ParserVersion = 1;
constexpr qint64 MaximumImportBytes = 2 * 1024 * 1024;
constexpr qint64 MaximumAdvanceMs = 24 * 60 * 60 * 1000LL;
const QString AutomaticMatchPolicyKey = QStringLiteral("automaticMatchPolicyRevision");

struct Failure {
    StorageError error;
};

[[noreturn]] void fail(StorageErrorCode code, const QString &message) {
    throw Failure{{code, message}};
}

QSqlQuery query(QSqlDatabase &database, const QString &statement, const QVariantList &parameters = {}) {
    QSqlQuery result(database);
    if (!result.prepare(statement))
        fail(StorageErrorCode::Sql, result.lastError().text());
    for (const auto &parameter : parameters) {
        // Qt distinguishes a null QString from an empty one; required text columns
        // represent missing translation/content as empty text, not SQL NULL.
        if (parameter.metaType() == QMetaType::fromType<QString>() && parameter.toString().isNull())
            result.addBindValue(QStringLiteral(""));
        else
            result.addBindValue(parameter);
    }
    if (!result.exec())
        fail(StorageErrorCode::Sql, result.lastError().text());
    return result;
}

class Transaction {
  public:
    explicit Transaction(QSqlDatabase &database) : m_database(database) {
        if (!database.transaction())
            fail(StorageErrorCode::Sql, database.lastError().text());
    }
    ~Transaction() {
        if (!m_committed)
            m_database.rollback();
    }
    void commit() {
        if (!m_database.commit())
            fail(StorageErrorCode::Sql, m_database.lastError().text());
        m_committed = true;
    }

  private:
    QSqlDatabase &m_database;
    bool m_committed = false;
};

struct Identity {
    QString hash;
    QString tuple;
};

Identity identity(const TrackMetadata &metadata) {
    const bool knownArtist = std::any_of(metadata.artists.begin(), metadata.artists.end(),
                                         [](const QString &artist) { return !artist.trimmed().isEmpty(); });
    if (metadata.title.trimmed().isEmpty() || !knownArtist)
        fail(StorageErrorCode::InvalidMetadata, QStringLiteral("A title and artist are required for persistence"));
    // Qualifiers and punctuation are deliberately retained; unknown fields remain null.
    return {recordingKey(metadata), QString::fromUtf8(recordingTuple(metadata))};
}

QJsonArray strings(const QStringList &items) {
    QJsonArray result;
    for (const auto &item : items)
        result.append(item);
    return result;
}

QStringList stringList(const QJsonValue &value) {
    if (!value.isArray())
        fail(StorageErrorCode::InvalidData, QStringLiteral("Invalid stored text list"));
    QStringList result;
    for (const auto &item : value.toArray()) {
        if (!item.isString())
            fail(StorageErrorCode::InvalidData, QStringLiteral("Invalid stored text fragment"));
        result.append(item.toString());
    }
    return result;
}

QJsonObject object(const QString &json) {
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(json.toUtf8(), &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
        fail(StorageErrorCode::InvalidData, QStringLiteral("Invalid stored document"));
    return document.object();
}

qint64 integer(const QJsonValue &value) {
    bool valid = false;
    const auto result = value.toString().toLongLong(&valid);
    if (!valid)
        fail(StorageErrorCode::InvalidData, QStringLiteral("Invalid stored time"));
    return result;
}

QString encodeCandidate(const LyricCandidate &candidate, bool automatic = false) {
    const auto &metadata = candidate.metadata;
    QJsonObject result{{QStringLiteral("source"), static_cast<int>(candidate.source)},
                       {QStringLiteral("id"), candidate.id},
                       {QStringLiteral("secondaryId"), candidate.secondaryId},
                       {QStringLiteral("title"), metadata.title},
                       {QStringLiteral("artists"), strings(metadata.artists)},
                       {QStringLiteral("album"), metadata.album ? QJsonValue(*metadata.album) : QJsonValue()},
                       {QStringLiteral("duration"),
                        metadata.durationMs ? QJsonValue(QString::number(*metadata.durationMs)) : QJsonValue()},
                       {QStringLiteral("artUrl"), metadata.artUrl.toString()},
                       {QStringLiteral("sourceUrl"), metadata.sourceUrl.toString()}};
    if (automatic)
        result.insert(AutomaticMatchPolicyKey, AutomaticMatchPolicyRevision);
    return QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact));
}

bool isCurrentAutomaticPolicy(const QString &json) {
    const auto revision = object(json).value(AutomaticMatchPolicyKey);
    return revision.isDouble() && revision.toDouble() == AutomaticMatchPolicyRevision;
}

LyricCandidate decodeCandidate(const QString &json) {
    const auto stored = object(json);
    const int source = stored.value(QStringLiteral("source")).toInt(-1);
    if (source < static_cast<int>(Source::QQ) || source > static_cast<int>(Source::NetEase) ||
        stored.value(QStringLiteral("id")).toString().isEmpty())
        fail(StorageErrorCode::InvalidData, QStringLiteral("Invalid stored provider reference"));
    LyricCandidate result;
    result.source = static_cast<Source>(source);
    result.id = stored.value(QStringLiteral("id")).toString();
    result.secondaryId = stored.value(QStringLiteral("secondaryId")).toString();
    result.metadata.title = stored.value(QStringLiteral("title")).toString();
    result.metadata.artists = stringList(stored.value(QStringLiteral("artists")));
    if (!stored.value(QStringLiteral("album")).isNull())
        result.metadata.album = stored.value(QStringLiteral("album")).toString();
    if (!stored.value(QStringLiteral("duration")).isNull())
        result.metadata.durationMs = integer(stored.value(QStringLiteral("duration")));
    result.metadata.artUrl = QUrl(stored.value(QStringLiteral("artUrl")).toString());
    result.metadata.sourceUrl = QUrl(stored.value(QStringLiteral("sourceUrl")).toString());
    return result;
}

QString encodeDocument(const LyricDocument &document) {
    QJsonArray lines;
    for (const auto &line : document.lines)
        lines.append(
            QJsonObject{{QStringLiteral("start"), QString::number(line.startMs)},
                        {QStringLiteral("end"), line.endMs ? QJsonValue(QString::number(*line.endMs)) : QJsonValue()},
                        {QStringLiteral("original"), strings(line.original)},
                        {QStringLiteral("translation"), strings(line.translation)}});
    const QJsonObject result{{QStringLiteral("version"), document.version},
                             {QStringLiteral("lines"), lines},
                             {QStringLiteral("plainText"), document.plainText},
                             {QStringLiteral("timingMalformed"), document.timingMalformed},
                             {QStringLiteral("diagnostics"), strings(document.diagnostics)}};
    return QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact));
}

LyricDocument decodeDocument(const QString &json) {
    const auto stored = object(json);
    if (stored.value(QStringLiteral("version")).toInt(-1) != ParserVersion ||
        !stored.value(QStringLiteral("lines")).isArray() || !stored.value(QStringLiteral("plainText")).isString())
        fail(StorageErrorCode::InvalidData, QStringLiteral("Incompatible normalized lyrics"));
    LyricDocument result;
    result.version = ParserVersion;
    result.plainText = stored.value(QStringLiteral("plainText")).toString();
    result.timingMalformed = stored.value(QStringLiteral("timingMalformed")).toBool();
    result.diagnostics = stringList(stored.value(QStringLiteral("diagnostics")));
    for (const auto &value : stored.value(QStringLiteral("lines")).toArray()) {
        if (!value.isObject())
            fail(StorageErrorCode::InvalidData, QStringLiteral("Invalid stored lyric group"));
        const auto group = value.toObject();
        LyricLineGroup line;
        line.startMs = integer(group.value(QStringLiteral("start")));
        if (!group.value(QStringLiteral("end")).isNull())
            line.endMs = integer(group.value(QStringLiteral("end")));
        line.original = stringList(group.value(QStringLiteral("original")));
        line.translation = stringList(group.value(QStringLiteral("translation")));
        if (line.startMs < 0 || (line.endMs && *line.endMs < line.startMs) ||
            (!result.lines.isEmpty() && result.lines.last().startMs >= line.startMs))
            fail(StorageErrorCode::InvalidData, QStringLiteral("Invalid stored lyric timeline"));
        result.lines.append(line);
    }
    return result;
}

bool supportedFormat(const QString &format) {
    return format == QStringLiteral("lrc") || format == QStringLiteral("qrc") || format == QStringLiteral("yrc");
}

QString rawChecksum(const LyricDocument &document) {
    const QJsonArray raw{document.rawFormat, document.rawOriginal, document.rawTranslation, document.instrumental};
    return QString::fromLatin1(
        QCryptographicHash::hash(QJsonDocument(raw).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256)
            .toHex());
}

LyricDocument reparse(const QString &original, const QString &translation, const QString &format, bool instrumental) {
    if (!supportedFormat(format) || (original.isEmpty() && !instrumental))
        fail(StorageErrorCode::InvalidData, QStringLiteral("Cached lyrics cannot be reparsed"));
    auto result = LyricParser::parse(original, translation, format);
    result.instrumental = instrumental;
    result.version = ParserVersion;
    return result;
}

void open(QSqlDatabase &database, const QString &connection, const QString &directory, const QString &filename,
          const QStringList &schema, bool durable) {
    if (directory.isEmpty() || !QDir().mkpath(directory))
        fail(StorageErrorCode::Open, QStringLiteral("Cannot create lyrics data directory"));
    database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
    database.setDatabaseName(QDir(directory).filePath(filename));
    database.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=500"));
    if (!database.open())
        fail(StorageErrorCode::Open, database.lastError().text());
    auto version = query(database, QStringLiteral("PRAGMA user_version"));
    version.next();
    const int existing = version.value(0).toInt();
    version.finish();
    if (existing != 0 && existing != SchemaVersion)
        fail(StorageErrorCode::UnsupportedSchema, QStringLiteral("Unsupported lyrics database schema; data preserved"));
    if (existing == 0) {
        auto tables =
            query(database,
                  QStringLiteral("SELECT count(*) FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%'"));
        tables.next();
        const bool empty = tables.value(0).toInt() == 0;
        tables.finish();
        if (!empty)
            fail(StorageErrorCode::UnsupportedSchema, QStringLiteral("Unversioned lyrics database; data preserved"));
        if (!durable)
            query(database, QStringLiteral("PRAGMA auto_vacuum=FULL"));
        Transaction transaction(database);
        for (const auto &statement : schema)
            query(database, statement);
        query(database, QStringLiteral("PRAGMA user_version=1"));
        transaction.commit();
    }
    query(database, QStringLiteral("PRAGMA foreign_keys=ON"));
    query(database, durable ? QStringLiteral("PRAGMA synchronous=FULL") : QStringLiteral("PRAGMA synchronous=NORMAL"));
}

const QString DocumentColumns = QStringLiteral("normalized_json,raw_original,raw_translation,raw_format,instrumental,"
                                               "parser_version,source,source_id,raw_checksum");
} // namespace

class StorageWorker final : public QObject {
    Q_OBJECT
  public:
    StorageWorker(StoragePaths paths, CacheLimits limits) : m_paths(std::move(paths)), m_limits(limits) {}

    void initialize() {
        m_libraryConnection = QStringLiteral("lyrics-library-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
        m_cacheConnection = QStringLiteral("lyrics-cache-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (m_paths.libraryDirectory.isEmpty())
            m_paths.libraryDirectory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (m_paths.cacheDirectory.isEmpty())
            m_paths.cacheDirectory = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        const QStringList librarySchema{
            QStringLiteral("CREATE TABLE bindings (track_hash TEXT NOT NULL,track_tuple TEXT NOT NULL,reference TEXT "
                           "NOT NULL,candidate_json TEXT,PRIMARY KEY(track_hash,track_tuple))"),
            QStringLiteral("CREATE TABLE imports (reference TEXT PRIMARY KEY,normalized_json TEXT NOT "
                           "NULL,raw_original TEXT NOT NULL,raw_translation TEXT NOT NULL,raw_format TEXT NOT "
                           "NULL,instrumental INTEGER NOT NULL,parser_version INTEGER NOT NULL,source INTEGER NOT "
                           "NULL,source_id TEXT NOT NULL,raw_checksum TEXT NOT NULL)"),
            QStringLiteral("CREATE TABLE adjustments (track_hash TEXT NOT NULL,track_tuple TEXT NOT NULL,reference "
                           "TEXT NOT NULL,advance_ms INTEGER NOT NULL,PRIMARY KEY(track_hash,track_tuple,reference))")};
        const QStringList cacheSchema{
            QStringLiteral(
                "CREATE TABLE documents (reference TEXT PRIMARY KEY,normalized_json TEXT NOT NULL,raw_original TEXT "
                "NOT NULL,raw_translation TEXT NOT NULL,raw_format TEXT NOT NULL,instrumental INTEGER NOT "
                "NULL,parser_version INTEGER NOT NULL,source INTEGER NOT NULL,source_id TEXT NOT NULL,raw_checksum "
                "TEXT NOT NULL,bytes INTEGER NOT NULL,last_access INTEGER NOT NULL)"),
            QStringLiteral("CREATE TABLE automatic_mappings (track_hash TEXT NOT NULL,track_tuple TEXT NOT "
                           "NULL,reference TEXT NOT NULL REFERENCES documents(reference) ON DELETE "
                           "CASCADE,candidate_json TEXT NOT NULL,PRIMARY KEY(track_hash,track_tuple))")};
        try {
            open(m_library, m_libraryConnection, m_paths.libraryDirectory, QStringLiteral("library.sqlite"),
                 librarySchema, true);
        } catch (const Failure &failure) {
            m_libraryError = failure.error;
        }
        try {
            open(m_cache, m_cacheConnection, m_paths.cacheDirectory, QStringLiteral("lyrics.sqlite"), cacheSchema,
                 false);
        } catch (const Failure &failure) {
            m_cacheError = failure.error;
        }
    }

    void shutdown() {
        m_library.close();
        m_cache.close();
        m_library = {};
        m_cache = {};
        QSqlDatabase::removeDatabase(m_libraryConnection);
        QSqlDatabase::removeDatabase(m_cacheConnection);
    }

    void resolve(const TrackMetadata &metadata, const RequestContext &context) {
        LookupResult result;
        try {
            const auto track = identity(metadata);
            if (!m_libraryError) {
                auto binding =
                    query(m_library,
                          QStringLiteral(
                              "SELECT reference,candidate_json FROM bindings WHERE track_hash=? AND track_tuple=?"),
                          {track.hash, track.tuple});
                if (binding.next()) {
                    result.binding = true;
                    result.reference = binding.value(0).toString();
                    if (!binding.value(1).isNull())
                        result.candidate = decodeCandidate(binding.value(1).toString());
                    binding.finish();
                    result.advanceMs = advance(track, result.reference);
                    if (result.candidate) {
                        if (LyricsStore::providerReference(*result.candidate) != result.reference)
                            fail(StorageErrorCode::InvalidData,
                                 QStringLiteral("Stored binding reference disagrees with its source"));
                        result.document = cachedDocument(result.reference, *result.candidate);
                    } else {
                        auto stored = query(m_library,
                                            QStringLiteral("SELECT ") + DocumentColumns +
                                                QStringLiteral(" FROM imports WHERE reference=?"),
                                            {result.reference});
                        if (!stored.next())
                            fail(StorageErrorCode::InvalidData,
                                 QStringLiteral("Imported lyrics are unavailable; binding preserved"));
                        result.document = storedDocument(stored);
                        if (result.document->source != Source::Local ||
                            result.document->sourceId != result.reference.mid(6))
                            fail(StorageErrorCode::InvalidData,
                                 QStringLiteral("Imported lyric provenance is invalid; binding preserved"));
                    }
                    emit resolved(context, result);
                    return;
                }
            } else {
                result.error = m_libraryError;
            }
            if (!m_cacheError) {
                auto mapping = query(
                    m_cache,
                    QStringLiteral(
                        "SELECT reference,candidate_json FROM automatic_mappings WHERE track_hash=? AND track_tuple=?"),
                    {track.hash, track.tuple});
                if (mapping.next()) {
                    const auto reference = mapping.value(0).toString();
                    const auto candidateJson = mapping.value(1).toString();
                    const auto candidate = decodeCandidate(candidateJson);
                    const bool currentPolicy = isCurrentAutomaticPolicy(candidateJson);
                    mapping.finish();
                    if (LyricsStore::providerReference(candidate) == reference) {
                        result.document = cachedDocument(reference, candidate);
                        if (result.document) {
                            result.candidate = candidate;
                            result.reference = reference;
                            result.automaticPolicyCurrent = currentPolicy;
                            if (!m_libraryError) {
                                try {
                                    result.advanceMs = advance(track, reference);
                                } catch (const Failure &failure) {
                                    // Adjustment corruption does not invalidate verified cached lyrics.
                                    result.error = failure.error;
                                    result.advanceMs = 0;
                                }
                            }
                        }
                    }
                }
            } else if (!result.error) {
                result.error = m_cacheError;
            }
        } catch (const Failure &failure) {
            result.error = failure.error;
            if (failure.error.code == StorageErrorCode::InvalidData)
                result.document.reset();
        }
        emit resolved(context, result);
    }

    void saveDownload(const TrackMetadata &metadata, const LyricCandidate &candidate, LyricDocument document,
                      const RequestContext &context, bool automatic) {
        write(context, StorageOperation::Download, [&](WriteResult &result) {
            requireCache();
            const auto track = identity(metadata);
            result.reference = checkedReference(candidate);
            if (document.source != candidate.source || document.sourceId != candidate.id)
                fail(StorageErrorCode::InvalidData,
                     QStringLiteral("Downloaded lyric source does not match its candidate"));
            if (document.version != ParserVersion)
                document = reparse(document.rawOriginal, document.rawTranslation, document.rawFormat.toLower(),
                                   document.instrumental);
            document.source = candidate.source;
            document.sourceId = candidate.id;
            document.rawFormat = document.rawFormat.toLower();
            const auto normalized = encodeDocument(document);
            // Validate the same representation that future readers consume.
            decodeDocument(normalized);
            const qint64 bytes = normalized.toUtf8().size() + document.rawOriginal.toUtf8().size() +
                                 document.rawTranslation.toUtf8().size();
            if (m_limits.entries < 1 || bytes > m_limits.bytes)
                fail(StorageErrorCode::InvalidData, QStringLiteral("Downloaded lyrics exceed the cache limit"));
            try {
                requireLibrary();
                result.advanceMs = advance(track, result.reference);
            } catch (const Failure &failure) {
                // An unavailable adjustment must not prevent disposable content caching.
                result.error = failure.error;
            }
            Transaction transaction(m_cache);
            query(m_cache,
                  QStringLiteral("INSERT INTO documents(reference,") + DocumentColumns +
                      QStringLiteral(
                          ",bytes,last_access) VALUES(?,?,?,?,?,?,?,?,?,?,?,?) ON CONFLICT(reference) DO UPDATE SET "
                          "normalized_json=excluded.normalized_json,raw_original=excluded.raw_original,raw_translation="
                          "excluded.raw_translation,raw_format=excluded.raw_format,instrumental=excluded.instrumental,"
                          "parser_version=excluded.parser_version,source=excluded.source,source_id=excluded.source_id,"
                          "raw_checksum=excluded.raw_checksum,bytes=excluded.bytes,last_access=excluded.last_access"),
                  {result.reference, normalized, document.rawOriginal, document.rawTranslation, document.rawFormat,
                   document.instrumental, ParserVersion, static_cast<int>(document.source), document.sourceId,
                   rawChecksum(document), bytes, QDateTime::currentMSecsSinceEpoch()});
            if (automatic)
                query(m_cache,
                      QStringLiteral("INSERT INTO automatic_mappings(track_hash,track_tuple,reference,candidate_json) "
                                     "VALUES(?,?,?,?) ON CONFLICT(track_hash,track_tuple) DO UPDATE SET "
                                     "reference=excluded.reference,candidate_json=excluded.candidate_json"),
                      {track.hash, track.tuple, result.reference, encodeCandidate(candidate, true)});
            evict();
            transaction.commit();
        });
    }

    void bind(const TrackMetadata &metadata, const LyricCandidate &candidate, const RequestContext &context) {
        write(context, StorageOperation::Bind, [&](WriteResult &result) {
            requireLibrary();
            const auto track = identity(metadata);
            result.reference = checkedReference(candidate);
            Transaction transaction(m_library);
            storeBinding(track, result.reference, encodeCandidate(candidate));
            result.advanceMs = advance(track, result.reference);
            transaction.commit();
        });
    }

    void importFile(const TrackMetadata &metadata, const QString &path, const RequestContext &context) {
        write(context, StorageOperation::Import, [&](WriteResult &result) {
            requireLibrary();
            const auto track = identity(metadata);
            const QUrl url(path);
            QFile file(url.isLocalFile() ? url.toLocalFile() : path);
            if (!QFileInfo(file).isFile())
                fail(StorageErrorCode::Io, QStringLiteral("Import requires a regular local LRC file"));
            if (!file.open(QIODevice::ReadOnly))
                fail(StorageErrorCode::Io, file.errorString());
            if (file.size() > MaximumImportBytes)
                fail(StorageErrorCode::InvalidData, QStringLiteral("Imported LRC exceeds 2 MiB"));
            const auto bytes = file.read(MaximumImportBytes + 1);
            if (file.error() != QFileDevice::NoError)
                fail(StorageErrorCode::Io, file.errorString());
            if (bytes.size() > MaximumImportBytes)
                fail(StorageErrorCode::InvalidData, QStringLiteral("Imported LRC exceeds 2 MiB"));
            QStringDecoder decoder(QStringDecoder::Utf8);
            const QString original = decoder(bytes);
            if (decoder.hasError() || original.trimmed().isEmpty())
                fail(StorageErrorCode::InvalidData, QStringLiteral("Import requires nonempty UTF-8 LRC content"));
            auto document = LyricParser::parse(original);
            if (document.timingMalformed && document.lines.isEmpty())
                fail(StorageErrorCode::InvalidData,
                     QStringLiteral("Imported LRC contains invalid timing and no usable lines"));
            document.source = Source::Local;
            document.sourceId = QUuid::createUuid().toString(QUuid::WithoutBraces);
            result.reference = QStringLiteral("local:") + document.sourceId;
            Transaction transaction(m_library);
            query(m_library,
                  QStringLiteral("INSERT INTO imports(reference,") + DocumentColumns +
                      QStringLiteral(") VALUES(?,?,?,?,?,?,?,?,?,?)"),
                  {result.reference, encodeDocument(document), document.rawOriginal, document.rawTranslation,
                   document.rawFormat, document.instrumental, ParserVersion, static_cast<int>(Source::Local),
                   document.sourceId, rawChecksum(document)});
            storeBinding(track, result.reference, QVariant());
            transaction.commit();
            result.document = document;
        });
    }

    void setAdvance(const TrackMetadata &metadata, const QString &reference, qint64 value,
                    const RequestContext &context) {
        write(context, StorageOperation::Advance, [&](WriteResult &result) {
            requireLibrary();
            const auto track = identity(metadata);
            if (reference.isEmpty() || value < -MaximumAdvanceMs || value > MaximumAdvanceMs)
                fail(StorageErrorCode::InvalidData, QStringLiteral("Invalid timing adjustment"));
            result.reference = reference;
            result.advanceMs = value;
            Transaction transaction(m_library);
            query(m_library,
                  QStringLiteral(
                      "INSERT INTO adjustments(track_hash,track_tuple,reference,advance_ms) VALUES(?,?,?,?) ON "
                      "CONFLICT(track_hash,track_tuple,reference) DO UPDATE SET advance_ms=excluded.advance_ms"),
                  {track.hash, track.tuple, reference, value});
            transaction.commit();
        });
    }

    void resetBinding(const TrackMetadata &metadata, const RequestContext &context) {
        write(context, StorageOperation::ResetBinding, [&](WriteResult &) {
            requireLibrary();
            const auto track = identity(metadata);
            Transaction transaction(m_library);
            query(m_library, QStringLiteral("DELETE FROM bindings WHERE track_hash=? AND track_tuple=?"),
                  {track.hash, track.tuple});
            transaction.commit();
        });
    }

    void clearCache(const RequestContext &context) {
        write(context, StorageOperation::ClearCache, [&](WriteResult &) {
            requireCache();
            Transaction transaction(m_cache);
            query(m_cache, QStringLiteral("DELETE FROM automatic_mappings"));
            query(m_cache, QStringLiteral("DELETE FROM documents"));
            transaction.commit();
        });
    }

    void aliasMetadata(const TrackMetadata &previous, const TrackMetadata &enriched, const RequestContext &context) {
        write(context, StorageOperation::MetadataAlias, [&](WriteResult &) {
            requireLibrary();
            const auto oldTrack = identity(previous);
            const auto newTrack = identity(enriched);
            if (!isMetadataEnrichment(previous, enriched))
                fail(StorageErrorCode::InvalidMetadata,
                     QStringLiteral("Only proven missing-field metadata enrichment can be aliased"));
            if (oldTrack.tuple == newTrack.tuple)
                return;
            Transaction libraryTransaction(m_library);
            auto existing =
                query(m_library, QStringLiteral("SELECT reference FROM bindings WHERE track_hash=? AND track_tuple=?"),
                      {newTrack.hash, newTrack.tuple});
            QString existingReference;
            if (existing.next())
                existingReference = existing.value(0).toString();
            existing.finish();
            auto oldBinding = query(
                m_library,
                QStringLiteral("SELECT reference,candidate_json FROM bindings WHERE track_hash=? AND track_tuple=?"),
                {oldTrack.hash, oldTrack.tuple});
            if (oldBinding.next()) {
                const auto oldReference = oldBinding.value(0).toString();
                const auto candidate = oldBinding.value(1).isNull() ? QVariant() : oldBinding.value(1);
                oldBinding.finish();
                if (!existingReference.isEmpty() && existingReference != oldReference)
                    fail(StorageErrorCode::InvalidData,
                         QStringLiteral("Enriched track already has a different user binding"));
                storeBinding(newTrack, oldReference, candidate);
            }
            query(
                m_library,
                QStringLiteral("INSERT OR IGNORE INTO adjustments(track_hash,track_tuple,reference,advance_ms) SELECT "
                               "?,?,reference,advance_ms FROM adjustments WHERE track_hash=? AND track_tuple=?"),
                {newTrack.hash, newTrack.tuple, oldTrack.hash, oldTrack.tuple});
            if (!m_cacheError) {
                Transaction cacheTransaction(m_cache);
                query(m_cache,
                      QStringLiteral(
                          "INSERT OR IGNORE INTO automatic_mappings(track_hash,track_tuple,reference,candidate_json) "
                          "SELECT ?,?,reference,candidate_json FROM automatic_mappings WHERE track_hash=? AND "
                          "track_tuple=?"),
                      {newTrack.hash, newTrack.tuple, oldTrack.hash, oldTrack.tuple});
                cacheTransaction.commit();
            }
            libraryTransaction.commit();
        });
    }

  signals:
    void resolved(const Lyrics::RequestContext &context, const Lyrics::LookupResult &result);
    void completed(const Lyrics::RequestContext &context, const Lyrics::WriteResult &result);

  private:
    template <class Function> void write(const RequestContext &context, StorageOperation operation, Function function) {
        WriteResult result;
        result.operation = operation;
        try {
            function(result);
            result.success = true;
        } catch (const Failure &failure) {
            result.error = failure.error;
            result.reference.clear();
            result.document.reset();
            result.advanceMs = 0;
        }
        emit completed(context, result);
    }

    void requireLibrary() const {
        if (m_libraryError)
            throw Failure{*m_libraryError};
    }
    void requireCache() const {
        if (m_cacheError)
            throw Failure{*m_cacheError};
    }
    QString checkedReference(const LyricCandidate &candidate) const {
        if ((candidate.source != Source::QQ && candidate.source != Source::NetEase) || candidate.id.isEmpty())
            fail(StorageErrorCode::InvalidData, QStringLiteral("A provider binding needs an exact source ID"));
        return LyricsStore::providerReference(candidate);
    }

    void storeBinding(const Identity &track, const QString &reference, const QVariant &candidate) {
        const QVariant storedCandidate = candidate.isNull() ? QVariant() : candidate;
        query(m_library,
              QStringLiteral("INSERT INTO bindings(track_hash,track_tuple,reference,candidate_json) VALUES(?,?,?,?) ON "
                             "CONFLICT(track_hash,track_tuple) DO UPDATE SET "
                             "reference=excluded.reference,candidate_json=excluded.candidate_json"),
              {track.hash, track.tuple, reference, storedCandidate});
    }

    qint64 advance(const Identity &track, const QString &reference) {
        auto stored = query(
            m_library,
            QStringLiteral("SELECT advance_ms FROM adjustments WHERE track_hash=? AND track_tuple=? AND reference=?"),
            {track.hash, track.tuple, reference});
        if (!stored.next())
            return 0;
        const auto result = stored.value(0).toLongLong();
        if (result < -MaximumAdvanceMs || result > MaximumAdvanceMs)
            fail(StorageErrorCode::InvalidData, QStringLiteral("Invalid stored timing adjustment"));
        return result;
    }

    LyricDocument storedDocument(QSqlQuery &stored) {
        const auto original = stored.value(1).toString();
        const auto translation = stored.value(2).toString();
        const auto format = stored.value(3).toString();
        const bool instrumental = stored.value(4).toBool();
        const int source = stored.value(6).toInt();
        if (source < static_cast<int>(Source::QQ) || source > static_cast<int>(Source::Local) ||
            stored.value(7).toString().isEmpty())
            fail(StorageErrorCode::InvalidData, QStringLiteral("Invalid stored lyric provenance"));
        LyricDocument raw;
        raw.rawOriginal = original;
        raw.rawTranslation = translation;
        raw.rawFormat = format;
        raw.instrumental = instrumental;
        if (rawChecksum(raw) != stored.value(8).toString())
            fail(StorageErrorCode::InvalidData, QStringLiteral("Stored lyric content checksum failed"));
        LyricDocument result;
        try {
            if (stored.value(5).toInt() != ParserVersion)
                fail(StorageErrorCode::InvalidData, QStringLiteral("Old parser version"));
            result = decodeDocument(stored.value(0).toString());
        } catch (const Failure &) {
            result = reparse(original, translation, format, instrumental);
        }
        result.rawOriginal = original;
        result.rawTranslation = translation;
        result.rawFormat = format;
        result.instrumental = instrumental;
        result.source = static_cast<Source>(source);
        result.sourceId = stored.value(7).toString();
        return result;
    }

    std::optional<LyricDocument> cachedDocument(const QString &reference, const LyricCandidate &candidate) {
        requireCache();
        auto stored = query(
            m_cache, QStringLiteral("SELECT ") + DocumentColumns + QStringLiteral(" FROM documents WHERE reference=?"),
            {reference});
        if (!stored.next())
            return {};
        std::optional<LyricDocument> result;
        try {
            result = storedDocument(stored);
            if (result->source != candidate.source || result->sourceId != candidate.id)
                fail(StorageErrorCode::InvalidData, QStringLiteral("Cached lyric source does not match its reference"));
        } catch (const Failure &failure) {
            if (failure.error.code != StorageErrorCode::InvalidData)
                throw;
            result.reset();
        }
        stored.finish();
        if (!result) {
            Transaction transaction(m_cache);
            query(m_cache, QStringLiteral("DELETE FROM documents WHERE reference=?"), {reference});
            transaction.commit();
            return {};
        }
        const auto normalized = encodeDocument(*result);
        const qint64 bytes =
            normalized.toUtf8().size() + result->rawOriginal.toUtf8().size() + result->rawTranslation.toUtf8().size();
        Transaction transaction(m_cache);
        query(m_cache,
              QStringLiteral(
                  "UPDATE documents SET last_access=?,normalized_json=?,parser_version=?,bytes=? WHERE reference=?"),
              {QDateTime::currentMSecsSinceEpoch(), normalized, ParserVersion, bytes, reference});
        evict();
        transaction.commit();
        return result;
    }

    void evict() {
        while (true) {
            auto totals = query(m_cache, QStringLiteral("SELECT count(*),coalesce(sum(bytes),0) FROM documents"));
            totals.next();
            const bool exceeded =
                totals.value(0).toInt() > m_limits.entries || totals.value(1).toLongLong() > m_limits.bytes;
            totals.finish();
            if (!exceeded)
                return;
            query(m_cache, QStringLiteral("DELETE FROM documents WHERE reference=(SELECT reference FROM documents "
                                          "ORDER BY last_access,rowid LIMIT 1)"));
        }
    }

    StoragePaths m_paths;
    CacheLimits m_limits;
    QSqlDatabase m_library;
    QSqlDatabase m_cache;
    QString m_libraryConnection;
    QString m_cacheConnection;
    std::optional<StorageError> m_libraryError;
    std::optional<StorageError> m_cacheError;
};

LyricsStore::LyricsStore(StoragePaths paths, QObject *parent, CacheLimits limits) : QObject(parent) {
    qRegisterMetaType<RequestContext>();
    qRegisterMetaType<LookupResult>();
    qRegisterMetaType<WriteResult>();
    m_worker = new StorageWorker(std::move(paths), limits);
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::started, m_worker, &StorageWorker::initialize);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_worker, &StorageWorker::resolved, this, &LyricsStore::resolved, Qt::QueuedConnection);
    connect(m_worker, &StorageWorker::completed, this, &LyricsStore::completed, Qt::QueuedConnection);
    m_thread.setObjectName(QStringLiteral("Lyrics persistence"));
    m_thread.start();
}

LyricsStore::~LyricsStore() {
    QMetaObject::invokeMethod(m_worker, &StorageWorker::shutdown, Qt::BlockingQueuedConnection);
    m_thread.quit();
    m_thread.wait();
}

void LyricsStore::resolve(const TrackMetadata &metadata, const RequestContext &context) {
    QMetaObject::invokeMethod(
        m_worker, [worker = m_worker, metadata, context] { worker->resolve(metadata, context); }, Qt::QueuedConnection);
}

void LyricsStore::saveDownload(const TrackMetadata &metadata, const LyricCandidate &candidate,
                               const LyricDocument &document, const RequestContext &context, bool automatic) {
    QMetaObject::invokeMethod(
        m_worker,
        [worker = m_worker, metadata, candidate, document, context, automatic] {
            worker->saveDownload(metadata, candidate, document, context, automatic);
        },
        Qt::QueuedConnection);
}

void LyricsStore::bind(const TrackMetadata &metadata, const LyricCandidate &candidate, const RequestContext &context) {
    QMetaObject::invokeMethod(
        m_worker, [worker = m_worker, metadata, candidate, context] { worker->bind(metadata, candidate, context); },
        Qt::QueuedConnection);
}

void LyricsStore::importFile(const TrackMetadata &metadata, const QString &filePath, const RequestContext &context) {
    QMetaObject::invokeMethod(
        m_worker, [worker = m_worker, metadata, filePath, context] { worker->importFile(metadata, filePath, context); },
        Qt::QueuedConnection);
}

void LyricsStore::setAdvance(const TrackMetadata &metadata, const QString &reference, qint64 advanceMs,
                             const RequestContext &context) {
    QMetaObject::invokeMethod(
        m_worker,
        [worker = m_worker, metadata, reference, advanceMs, context] {
            worker->setAdvance(metadata, reference, advanceMs, context);
        },
        Qt::QueuedConnection);
}

void LyricsStore::resetBinding(const TrackMetadata &metadata, const RequestContext &context) {
    QMetaObject::invokeMethod(
        m_worker, [worker = m_worker, metadata, context] { worker->resetBinding(metadata, context); },
        Qt::QueuedConnection);
}

void LyricsStore::clearCache(const RequestContext &context) {
    QMetaObject::invokeMethod(
        m_worker, [worker = m_worker, context] { worker->clearCache(context); }, Qt::QueuedConnection);
}

void LyricsStore::aliasMetadata(const TrackMetadata &previous, const TrackMetadata &enriched,
                                const RequestContext &context) {
    QMetaObject::invokeMethod(
        m_worker,
        [worker = m_worker, previous, enriched, context] { worker->aliasMetadata(previous, enriched, context); },
        Qt::QueuedConnection);
}

QString LyricsStore::providerReference(const LyricCandidate &candidate) {
    const QString source = candidate.source == Source::QQ        ? QStringLiteral("qq:")
                           : candidate.source == Source::NetEase ? QStringLiteral("netease:")
                                                                 : QStringLiteral("local:");
    return source + candidate.id;
}
} // namespace Lyrics

#include "lyricsstore.moc"
