#pragma once
#include <QByteArray>
#include <QString>
#include <optional>

namespace Lyrics {
// Legacy QQ QRC wire-format conversion, not a general-purpose security API.
class QqQrcDecoder {
  public:
    static std::optional<QString> decode(const QByteArray &cipherHex, QString &error,
                                         qsizetype maximumOutputBytes = 2 * 1024 * 1024);
};
} // namespace Lyrics
