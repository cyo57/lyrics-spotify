#pragma once

#include <QtGlobal>
#include <limits>

namespace Lyrics {
struct ProviderPolicy {
    int timeoutMs = 8000;
    int retryDelayMs = 350;
    int maximumRetryDelayMs = 8000;
    int transientRetries = 1;
    qsizetype maximumResponseBytes = 2 * 1024 * 1024;

    // One operation can contain sequential source fallbacks. Leave a bounded
    // completion allowance for decoding and queued delivery after transport.
    int operationTimeoutMs(int sequentialRequests = 1) const {
        const qint64 attempts = qMax(0, transientRetries);
        const qint64 requestBudget = qMax(1, timeoutMs) * (attempts + 1) + qMax(0, maximumRetryDelayMs) * attempts;
        const qint64 count = qMax(1, sequentialRequests);
        const qint64 maximum = std::numeric_limits<int>::max();
        return static_cast<int>(qMin(maximum, qMin(requestBudget, (maximum - 1000) / count) * count + 1000));
    }
};
} // namespace Lyrics
