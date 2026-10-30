#pragma once
#include "providertransport.h"
#include <QJsonObject>

namespace Lyrics {
class NeteaseProvider final : public ProviderAdapter {
  public:
    explicit NeteaseProvider(QObject *parent = nullptr, ProviderTransport *transport = nullptr,
                             ProviderPolicy policy = {});
    Source source() const override {
        return Source::NetEase;
    }
    void search(const TrackMetadata &track, const QString &keyword, const RequestContext &context) override;
    void fetch(const LyricCandidate &candidate, const RequestContext &context) override;
    static SearchResult decodeSearch(const QByteArray &payload);
    static FetchResult decodeLyrics(const QByteArray &payload, const QString &songId);

  private:
    void searchQuery(const QString &query, const QString &fallbackTitle, const RequestContext &context);
    static std::optional<ProviderRequest> encodedRequest(const QString &host, const QByteArray &path,
                                                         QJsonObject parameters);
};
} // namespace Lyrics
