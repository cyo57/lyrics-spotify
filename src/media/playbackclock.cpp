#include "playbackclock.h"
#include "timingpolicy.h"
#include <QDateTime>
#include <algorithm>
#include <cmath>

namespace Lyrics {
PlaybackClock::PlaybackClock(std::function<qint64()> now, std::function<qint64()> wallNow) {
    m_now = now ? std::move(now) : [] { return monotonicNowMs(); };
    m_wallNow = wallNow ? std::move(wallNow) : [] { return QDateTime::currentMSecsSinceEpoch(); };
}

std::optional<qint64> PlaybackClock::positionMs() const {
    if (!m_anchor)
        return {};
    const double elapsed = m_state == PlaybackState::Playing ? static_cast<double>(m_now() - m_anchorTime) * m_rate : 0;
    const double predicted = static_cast<double>(*m_anchor) + elapsed;
    const double maximum =
        m_duration ? static_cast<double>(*m_duration) : static_cast<double>(std::numeric_limits<qint64>::max() / 2);
    return static_cast<qint64>(std::clamp(predicted, 0.0, maximum));
}

void PlaybackClock::update(const PlayerSnapshot &snapshot, bool calibrated) {
    const bool newTrack = m_owner != snapshot.uniqueOwner || m_connection != snapshot.connectionGeneration ||
                          m_trackEpoch != snapshot.trackEpoch;
    auto current = newTrack ? std::optional<qint64>() : positionMs();
    m_owner = snapshot.uniqueOwner;
    m_connection = snapshot.connectionGeneration;
    m_trackEpoch = snapshot.trackEpoch;
    m_state = snapshot.state;
    m_rate = std::isfinite(snapshot.rate) && snapshot.rate > 0 ? snapshot.rate : 1;
    m_duration = snapshot.metadata.durationMs;
    const qint64 now = m_now();
    m_anchorTime = now;
    m_lastObservation = now;
    m_lastWallObservation = m_wallNow();
    if (snapshot.state == PlaybackState::Stopped || snapshot.uniqueOwner.isEmpty())
        m_anchor.reset();
    else if (calibrated) {
        const bool stale = snapshot.positionSampleTimeMs &&
                           (now - *snapshot.positionSampleTimeMs > TimingPolicy::maximumDbusLatencyMs ||
                            *snapshot.positionSampleTimeMs > now);
        const bool uncertain =
            snapshot.positionUncertaintyMs && *snapshot.positionUncertaintyMs > TimingPolicy::maximumDbusLatencyMs / 2;
        m_anchor = stale || uncertain ? std::nullopt : snapshot.positionMs;
        if (m_anchor && snapshot.positionSampleTimeMs)
            m_anchorTime = *snapshot.positionSampleTimeMs;
    } else
        m_anchor = current;
}

void PlaybackClock::invalidate() {
    m_anchor.reset();
}
void PlaybackClock::freeze() {
    if (!m_anchor)
        return;
    const auto current = positionMs();
    m_anchor = current;
    m_anchorTime = m_now();
    m_state = PlaybackState::Paused;
}
bool PlaybackClock::observeGap() {
    const qint64 now = m_now();
    const qint64 wall = m_wallNow();
    const bool gap = m_state == PlaybackState::Playing && m_lastObservation && m_lastWallObservation &&
                     (now - *m_lastObservation > TimingPolicy::longGapMs ||
                      wall - *m_lastWallObservation > TimingPolicy::longGapMs || now < *m_lastObservation);
    m_lastObservation = now;
    m_lastWallObservation = wall;
    if (gap)
        invalidate();
    return gap;
}
} // namespace Lyrics
