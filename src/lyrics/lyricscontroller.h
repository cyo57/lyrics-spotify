#pragma once
#include "domain/lyricsprovider.h"
#include "storage/lyricsstore.h"
#include <QHash>

namespace Lyrics {
class LyricsController : public QObject {
    Q_OBJECT
  public:
    explicit LyricsController(const QVector<LyricsProvider *> &providers, LyricsStore *store = nullptr,
                              QObject *parent = nullptr);
    void setPlayer(const PlayerSnapshot &snapshot);
    void retry();
    void manualSearch(const QString &keyword);
    void chooseCandidate(int index);
    void importDocument(const LyricDocument &document);
    void importFile(const QString &path);
    void setAdvance(int milliseconds);
    void resetBinding();
    void clearCache();
    const LyricDocument &document() const {
        return m_document;
    }
    // Metadata currently presented in both views. Preview uses the selected
    // provider candidate; detached playback retains the last valid live track.
    const TrackMetadata &displayMetadata() const {
        return m_preview ? m_previewMetadata : m_player.metadata;
    }
    bool previewing() const {
        return m_preview;
    }
    bool playerLive() const {
        return m_live;
    }
    bool hasDisplayedTrack() const;
    const QVector<LyricCandidate> &candidates() const {
        return m_candidates;
    }
    QString status() const {
        return m_status;
    }
    QString persistenceStatus() const {
        return m_persistenceStatus;
    }
    int advanceMs() const {
        return m_advance;
    }
    QString reference() const {
        return m_reference;
    }
    RequestContext context() const;
  signals:
    void documentChanged();
    void displayMetadataChanged();
    void candidatesChanged();
    void statusChanged();
    void persistenceChanged();
    void advanceChanged();

  private:
    void invalidate();
    void resetTrackState();
    void lookup();
    void receiveLookup(const RequestContext &context, const LookupResult &result);
    void receiveWrite(const RequestContext &context, const WriteResult &result);
    RequestContext writeContext(StorageOperation operation);
    void search(const QString &keyword, bool manual, bool refreshCache = false);
    void runSearch(const TrackMetadata &target, const QString &keyword, bool manual, bool refreshCache);
    void startPreviewSearch(const QString &keyword);
    void startPreviewImport(const QString &path);
    void receiveSearch(const RequestContext &context, const SearchResult &result);
    void receiveFetch(const RequestContext &context, const FetchResult &result);
    void finishSearch();
    void fetch(const LyricCandidate &candidate, bool manual);
    void advanceAutomatic();
    void finishAutomatic();
    void applyAutomatic();
    void acceptDocument(const LyricDocument &document, const QString &reference, int advance);
    bool sameOperation(const RequestContext &context) const;
    void setStatus(const QString &status);
    void setPersistenceStatus(const QString &status);
    LyricsProvider *provider(Source source) const;
    QVector<LyricsProvider *> m_providers;
    LyricsStore *m_store;
    PlayerSnapshot m_player;
    TrackMetadata m_previewMetadata;
    TrackMetadata m_previewSearchMetadata;
    QString m_previewKeyword;
    quint64 m_previewEpoch = 0;
    bool m_preview = false;
    bool m_live = false;
    quint64 m_revision = 0;
    quint64 m_request = 0;
    QHash<quint64, Source> m_searches;
    QHash<quint64, StorageOperation> m_writes;
    std::optional<RequestContext> m_lookup;
    std::optional<RequestContext> m_fetch;
    std::optional<quint64> m_latestAdvance;
    std::optional<LyricCandidate> m_fetchCandidate;
    std::optional<LyricCandidate> m_selectedCandidate;
    struct DocumentChoice {
        LyricDocument document;
        LyricCandidate candidate;
        int index = 0;
    };
    std::optional<DocumentChoice> m_bestAutomatic;
    std::optional<LyricCandidate> m_defaultCandidate;
    std::optional<LyricCandidate> m_qualityAnchor;
    std::optional<int> m_appliedAutomatic;
    int m_qualityChecks = 0;
    bool m_refreshingCache = false;
    bool m_manual = false;
    bool m_manualSearch = false;
    int m_searchErrors = 0;
    QStringList m_errors;
    QStringList m_fetchErrors;
    int m_fetchIndex = 0;
    int m_advance = 0;
    quint64 m_lastAdvanceRequest = 0;
    QString m_reference;
    LyricDocument m_document;
    QVector<LyricCandidate> m_candidates;
    QString m_status = QStringLiteral("等待播放器");
    QString m_persistenceStatus;
};
} // namespace Lyrics
