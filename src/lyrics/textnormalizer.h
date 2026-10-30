#pragma once
#include "domain/types.h"

namespace Lyrics {
// Search/comparison forms only; never use these to rewrite display or recording keys.
class TextNormalizer {
  public:
    static bool hasJapaneseKana(const QString &value);
    static bool japaneseMetadata(const TrackMetadata &metadata);
    static QString simplified(const QString &value, bool japanese = false);
    static QString comparison(const QString &value, bool japanese = false);
    static QStringList comparisonVariants(const QString &value, bool japanese = false);
    static QString searchQuery(const TrackMetadata &track, const QString &keyword = {});
    static QString titleQuery(const TrackMetadata &track);
};
} // namespace Lyrics
