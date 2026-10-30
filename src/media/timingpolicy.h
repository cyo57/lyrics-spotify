#pragma once
#include <QtGlobal>
#include <chrono>

namespace Lyrics {
struct TimingPolicy {
    static constexpr int displayIntervalMs = 50;
    static constexpr int calibrationIntervalMs = 2000;
    static constexpr int maximumDbusLatencyMs = 500;
    static constexpr int positionTimeoutMs = 1500;
    static constexpr int seekMethodTimeoutMs = 1500;
    static constexpr int transportMethodTimeoutMs = 1500;
    static constexpr int seekConfirmationTimeoutMs = 4500;
    static constexpr int seekConfirmationPollMs = 120;
    static constexpr int seekPositionToleranceMs = 200;
    static constexpr int longGapMs = 5000;
    static constexpr int failuresBeforeUnavailable = 3;
    static constexpr int maximumBackoffMs = 30000;
};

inline qint64 monotonicNowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}
} // namespace Lyrics
