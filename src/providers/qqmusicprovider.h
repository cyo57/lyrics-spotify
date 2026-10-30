#pragma once
#include "providertransport.h"

namespace Lyrics {
class QqMusicProvider final : public ProviderAdapter {
  public:
    explicit QqMusicProvider(QObject *parent = nullptr, ProviderTransport *transport = nullptr,
                             ProviderPolicy policy = {});
    Source source() const override {
        return Source::QQ;
    }
    void search(const TrackMetadata &track, const QString &keyword, const RequestContext &context) override;
    void fetch(const LyricCandidate &candidate, const RequestContext &context) override;
    void cancelAll() override;
    static SearchResult decodeSearch(const QByteArray &payload);
    static FetchResult decodeLyrics(const QByteArray &payload, const QString &songMid);
    static FetchResult decodeNumericLyrics(const QByteArray &payload, const QString &songMid);

  private:
    static ProviderRequest qqRequest(const QUrl &url);
    void searchQuery(const QString &query, const QString &fallbackTitle, const RequestContext &context);
    void fetchNumeric(const LyricCandidate &candidate, const RequestContext &context, const FetchResult &primary);
    quint64 m_decodeEpoch = 0;
};
} // namespace Lyrics
