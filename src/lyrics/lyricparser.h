#pragma once
#include "domain/types.h"

namespace Lyrics {
class LyricParser {
  public:
    static LyricDocument parse(const QString &original, const QString &translation = {},
                               const QString &format = QStringLiteral("lrc"));
    static int activeLine(const LyricDocument &document, qint64 positionMs, qint64 advanceMs = 0);
};
} // namespace Lyrics
