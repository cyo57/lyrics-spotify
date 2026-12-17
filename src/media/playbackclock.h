#pragma once
#include "domain/types.h"
#include <functional>

namespace Lyrics {
class PlaybackClock {
  public:
    explicit PlaybackClock(std::function<qint64()> now = {}, std::function<qint64()> wallNow = {});
    void update(const PlayerSnapshot &snapshot, bool calibrated);
    void invalidate();
    void freeze();
    bool observeGap();
    std::optional<qint64> positionMs() const;
    bool synchronized() const {
        return positionMs().has_value();
    }

  private:
    std::function<qint64()> m_now;
    std::function<qint64()> m_wallNow;
    std::optional<qint64> m_lastObservation;
    std::optional<qint64> m_lastWallObservation;
    std::optional<qint64> m_anchor;
    qint64 m_anchorTime = 0;
    PlaybackState m_state = PlaybackState::Stopped;
    double m_rate = 1;
    std::optional<qint64> m_duration;
    QString m_owner;
    quint64 m_connection = 0;
    quint64 m_trackEpoch = 0;
};
} // namespace Lyrics
