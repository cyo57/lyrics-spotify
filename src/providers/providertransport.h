#pragma once

#include "domain/lyricsprovider.h"
#include <QHash>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QPointer>
#include <QTimer>
#include <functional>
#include <memory>

namespace Lyrics {
struct ProviderRequest {
    QNetworkRequest network;
    QByteArray method = "POST";
    QByteArray body;
};
struct ProviderResponse {
    QByteArray body;
    std::optional<ProviderError> error;
    std::optional<int> httpStatus;
    std::optional<int> retryAfterMs;
};
// Injected transports must outlive the adapter and complete asynchronously exactly once.
class ProviderTransport : public QObject {
  public:
    using Callback = std::function<void(ProviderResponse)>;
    using QObject::QObject;
    virtual quint64 send(const ProviderRequest &request, Callback callback) = 0;
    virtual void cancel(quint64 token) = 0;
};

class NetworkProviderTransport final : public ProviderTransport {
  public:
    explicit NetworkProviderTransport(QObject *parent = nullptr, ProviderPolicy policy = {});
    quint64 send(const ProviderRequest &request, Callback callback) override;
    void cancel(quint64 token) override;

  private:
    struct Pending;
    QNetworkAccessManager m_network;
    ProviderPolicy m_policy;
    quint64 m_nextToken = 0;
    QHash<quint64, std::shared_ptr<Pending>> m_pending;
};

// Shared ownership for retries/cancellation, without mixing provider schemas.
class ProviderAdapter : public LyricsProvider {
  public:
    explicit ProviderAdapter(QObject *parent, ProviderTransport *transport, ProviderPolicy policy,
                             int sequentialRequests = 1);
    ~ProviderAdapter() override;
    void cancelAll() override;
    int operationTimeoutMs() const override {
        return m_policy.operationTimeoutMs(m_sequentialRequests);
    }

  protected:
    void perform(const ProviderRequest &request, ProviderTransport::Callback callback);
    static ProviderRequest request(const QUrl &url, const QByteArray &referer);
    static QString searchKeyword(const TrackMetadata &track, const QString &keyword);

  private:
    struct Operation;
    void attempt(quint64 id);
    QPointer<ProviderTransport> m_transport;
    ProviderPolicy m_policy;
    int m_sequentialRequests;
    quint64 m_nextOperation = 0;
    QHash<quint64, std::shared_ptr<Operation>> m_operations;
};
} // namespace Lyrics
