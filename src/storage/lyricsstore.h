#pragma once

#include "domain/types.h"
#include <QObject>
#include <QThread>

namespace Lyrics {

enum class StorageErrorCode { Open, Sql, InvalidMetadata, InvalidData, Io, UnsupportedSchema };
struct StorageError {
    StorageErrorCode code = StorageErrorCode::Sql;
    QString message;
};

struct StoragePaths {
    QString libraryDirectory;
    QString cacheDirectory;
};
struct CacheLimits {
    int entries = 256;
    qint64 bytes = 16 * 1024 * 1024;
};

struct LookupResult {
    // A binding remains explicit even when its cached provider document is absent.
    bool binding = false;
    // Stale automatic documents remain usable while the controller refreshes the match.
    bool automaticPolicyCurrent = false;
    std::optional<LyricCandidate> candidate;
    std::optional<LyricDocument> document;
    QString reference;
    qint64 advanceMs = 0;
    std::optional<StorageError> error;
};

enum class StorageOperation { Download, Bind, Import, Advance, ResetBinding, ClearCache, MetadataAlias };
struct WriteResult {
    StorageOperation operation = StorageOperation::Download;
    bool success = false;
    QString reference;
    qint64 advanceMs = 0;
    std::optional<LyricDocument> document;
    // A successful Download may report an unavailable adjustment; its cache is committed.
    std::optional<StorageError> error;
};

class StorageWorker;
class LyricsStore final : public QObject {
    Q_OBJECT
  public:
    explicit LyricsStore(StoragePaths paths = {}, QObject *parent = nullptr, CacheLimits limits = {});
    ~LyricsStore() override;

    void resolve(const TrackMetadata &metadata, const RequestContext &context);
    void saveDownload(const TrackMetadata &metadata, const LyricCandidate &candidate, const LyricDocument &document,
                      const RequestContext &context, bool automatic = true);
    void bind(const TrackMetadata &metadata, const LyricCandidate &candidate, const RequestContext &context);
    void importFile(const TrackMetadata &metadata, const QString &filePath, const RequestContext &context);
    void setAdvance(const TrackMetadata &metadata, const QString &reference, qint64 advanceMs,
                    const RequestContext &context);
    void resetBinding(const TrackMetadata &metadata, const RequestContext &context);
    void clearCache(const RequestContext &context);
    // The caller must first prove continuity of the active runtime track.
    void aliasMetadata(const TrackMetadata &previous, const TrackMetadata &enriched, const RequestContext &context);

    static QString providerReference(const LyricCandidate &candidate);

  signals:
    void resolved(const Lyrics::RequestContext &context, const Lyrics::LookupResult &result);
    void completed(const Lyrics::RequestContext &context, const Lyrics::WriteResult &result);

  private:
    QThread m_thread;
    StorageWorker *m_worker = nullptr;
};
} // namespace Lyrics

Q_DECLARE_METATYPE(Lyrics::LookupResult)
Q_DECLARE_METATYPE(Lyrics::WriteResult)
