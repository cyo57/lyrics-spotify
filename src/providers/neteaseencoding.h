#pragma once
#include <QByteArray>

namespace Lyrics {
// Service protocol framing: AES-128-ECB/PKCS7 over API path, JSON and MD5 digest.
// Returns uppercase ciphertext hex; a failure never falls back to plaintext.
class NeteaseEncoding {
  public:
    static QByteArray eapi(const QByteArray &apiPath, const QByteArray &json);
};
} // namespace Lyrics
