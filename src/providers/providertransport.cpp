#include "providertransport.h"
#include "lyrics/textnormalizer.h"
#include <QDateTime>
#include <QNetworkProxyFactory>
#include <QNetworkReply>
#include <algorithm>

namespace Lyrics {
struct NetworkProviderTransport::Pending {
    QPointer<QNetworkReply> reply;
    QPointer<QTimer> timer;
    Callback callback;
    QByteArray body;
    std::optional<ProviderError> error;
};

NetworkProviderTransport::NetworkProviderTransport(QObject *parent, ProviderPolicy policy)
    : ProviderTransport(parent), m_network(this), m_policy(policy) {
    QNetworkProxyFactory::setUseSystemConfiguration(true);
}

quint64 NetworkProviderTransport::send(const ProviderRequest &request, Callback callback) {
    const auto token = ++m_nextToken;
    auto pending = std::make_shared<Pending>();
    pending->callback = std::move(callback);
    auto *reply = m_network.sendCustomRequest(request.network, request.method, request.body);
    pending->reply = reply;
    auto *timer = new QTimer(reply);
    timer->setSingleShot(true);
    pending->timer = timer;
    m_pending.insert(token, pending);
    connect(timer, &QTimer::timeout, reply, [reply, pending] {
        pending->error = ProviderError{ErrorCategory::Timeout, QStringLiteral("Provider request timed out"), {}};
        reply->abort();
    });
    connect(reply, &QNetworkReply::readyRead, this, [this, reply, pending] {
        if (reply->isOpen())
            pending->body += reply->readAll();
        if (pending->body.size() > m_policy.maximumResponseBytes) {
            pending->body.clear();
            pending->error = ProviderError{
                ErrorCategory::InvalidPayload, QStringLiteral("Provider response exceeds the size limit"), {}};
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, token, pending, reply] {
        pending->timer->stop();
        if (reply->isOpen())
            pending->body += reply->readAll();
        ProviderResponse result;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status)
            result.httpStatus = status;
        result.body = std::move(pending->body);
        result.error = pending->error;
        if (!result.error && result.body.size() > m_policy.maximumResponseBytes)
            result.error = ProviderError{ErrorCategory::InvalidPayload, QStringLiteral("Provider response too large"),
                                         result.httpStatus};
        if (!result.error && status >= 400) {
            result.error = ProviderError{status == 429 ? ErrorCategory::RateLimited : ErrorCategory::ProviderRejected,
                                         QStringLiteral("Provider HTTP status %1").arg(status), result.httpStatus};
        } else if (!result.error && reply->error() != QNetworkReply::NoError) {
            result.error = ProviderError{ErrorCategory::Transport, reply->errorString(), result.httpStatus};
        }
        const auto retryHeader = reply->rawHeader("Retry-After");
        bool secondsValid = false;
        const auto seconds = retryHeader.toLongLong(&secondsValid);
        if (secondsValid && seconds >= 0 && seconds <= m_policy.maximumRetryDelayMs / 1000)
            result.retryAfterMs = int(seconds * 1000);
        else if (!retryHeader.isEmpty()) {
            const auto retryDate = QDateTime::fromString(QString::fromLatin1(retryHeader), Qt::RFC2822Date);
            const auto delta = QDateTime::currentDateTimeUtc().msecsTo(retryDate);
            if (retryDate.isValid() && delta >= 0 && delta <= m_policy.maximumRetryDelayMs)
                result.retryAfterMs = int(delta);
            else
                result.retryAfterMs = m_policy.maximumRetryDelayMs + 1;
        }
        m_pending.remove(token);
        reply->deleteLater();
        pending->callback(std::move(result));
    });
    timer->start(std::max(1, m_policy.timeoutMs));
    return token;
}

void NetworkProviderTransport::cancel(quint64 token) {
    auto pending = m_pending.value(token);
    if (!pending || !pending->reply)
        return;
    pending->error = ProviderError{ErrorCategory::Canceled, QStringLiteral("Provider request canceled"), {}};
    pending->reply->abort();
}

struct ProviderAdapter::Operation {
    ProviderRequest request;
    ProviderTransport::Callback callback;
    quint64 transportToken = 0;
    int attempts = 0;
    QPointer<QTimer> retry;
};

ProviderAdapter::ProviderAdapter(QObject *parent, ProviderTransport *transport, ProviderPolicy policy,
                                 int sequentialRequests)
    : LyricsProvider(parent), m_transport(transport), m_policy(policy), m_sequentialRequests(sequentialRequests) {
    if (!transport)
        m_transport = new NetworkProviderTransport(this, policy);
}

ProviderAdapter::~ProviderAdapter() {
    const auto operations = m_operations;
    m_operations.clear();
    for (const auto &operation : operations) {
        if (operation->retry)
            operation->retry->stop();
        if (m_transport && operation->transportToken)
            m_transport->cancel(operation->transportToken);
    }
}

void ProviderAdapter::cancelAll() {
    const auto operations = m_operations;
    m_operations.clear();
    for (const auto &operation : operations) {
        if (operation->retry) {
            operation->retry->stop();
            operation->retry->deleteLater();
        }
        if (m_transport && operation->transportToken)
            m_transport->cancel(operation->transportToken);
        ProviderResponse response;
        response.error = ProviderError{ErrorCategory::Canceled, QStringLiteral("Provider request canceled"), {}};
        operation->callback(std::move(response));
    }
}

void ProviderAdapter::perform(const ProviderRequest &request, ProviderTransport::Callback callback) {
    auto operation = std::make_shared<Operation>();
    operation->request = request;
    operation->callback = std::move(callback);
    const auto id = ++m_nextOperation;
    m_operations.insert(id, operation);
    attempt(id);
}

void ProviderAdapter::attempt(quint64 id) {
    auto operation = m_operations.value(id);
    if (!operation)
        return;
    if (!m_transport) {
        m_operations.remove(id);
        ProviderResponse response;
        response.error = ProviderError{ErrorCategory::Transport, QStringLiteral("Provider transport unavailable"), {}};
        operation->callback(std::move(response));
        return;
    }
    ++operation->attempts;
    const QPointer<ProviderAdapter> guard(this);
    operation->transportToken = m_transport->send(operation->request, [guard, id](ProviderResponse response) {
        if (!guard)
            return;
        auto operation = guard->m_operations.value(id);
        if (!operation)
            return;
        operation->transportToken = 0;
        const bool transient = response.error && (response.error->category == ErrorCategory::Transport ||
                                                  response.error->category == ErrorCategory::Timeout ||
                                                  response.error->category == ErrorCategory::RateLimited ||
                                                  (response.httpStatus && *response.httpStatus >= 500));
        const int delay = response.retryAfterMs.value_or(guard->m_policy.retryDelayMs);
        if (transient && operation->attempts <= guard->m_policy.transientRetries &&
            delay <= guard->m_policy.maximumRetryDelayMs) {
            auto *timer = new QTimer(guard);
            operation->retry = timer;
            timer->setSingleShot(true);
            QObject::connect(timer, &QTimer::timeout, guard, [guard, id, timer] {
                timer->deleteLater();
                if (guard)
                    guard->attempt(id);
            });
            timer->start(std::max(0, delay));
            return;
        }
        guard->m_operations.remove(id);
        operation->callback(std::move(response));
    });
}

ProviderRequest ProviderAdapter::request(const QUrl &url, const QByteArray &referer) {
    ProviderRequest value;
    value.network = QNetworkRequest(url);
    value.network.setRawHeader("Referer", referer);
    value.network.setRawHeader("User-Agent",
                               "Mozilla/5.0 (Linux; Android 9) AppleWebKit/537.36 Chrome/70.0 Mobile Safari/537.36");
    value.network.setRawHeader("Accept", "application/json");
    value.network.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    return value;
}

QString ProviderAdapter::searchKeyword(const TrackMetadata &track, const QString &keyword) {
    return TextNormalizer::searchQuery(track, keyword);
}
} // namespace Lyrics
