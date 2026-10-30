#pragma once
#include "domain/types.h"
namespace Lyrics {
class Matcher {
  public:
    static constexpr double PreferredScore = 0.60;
    static constexpr double NearScoreBand = 0.10;
    static constexpr int MaximumQualityRefinements = 2;
    static QVector<LyricCandidate> rank(const TrackMetadata &track, QVector<LyricCandidate> candidates);
    static bool canAutoSelect(const QVector<LyricCandidate> &ranked);
    static bool samePreferenceTier(const LyricCandidate &left, const LyricCandidate &right);
};
} // namespace Lyrics
