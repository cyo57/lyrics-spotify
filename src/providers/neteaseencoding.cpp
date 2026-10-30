#include "neteaseencoding.h"
#include <memory>
#include <openssl/evp.h>

namespace Lyrics {
QByteArray NeteaseEncoding::eapi(const QByteArray &apiPath, const QByteArray &json) {
    if (!apiPath.startsWith("/api/") || json.size() > 1024 * 1024)
        return {};
    const auto message = "nobody" + apiPath + "use" + json + "md5forencrypt";
    unsigned char digest[EVP_MAX_MD_SIZE];
    size_t digestLength = 0;
    if (!EVP_Q_digest(nullptr, "MD5", nullptr, message.constData(), size_t(message.size()), digest, &digestLength))
        return {};
    const auto frame = apiPath + "-36cd479b6b5-" + json + "-36cd479b6b5-" +
                       QByteArray(reinterpret_cast<const char *>(digest), qsizetype(digestLength)).toHex();
    using Context = std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)>;
    Context context(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
    constexpr unsigned char key[] = "e82ckenh8dichen8";
    if (!context || !EVP_EncryptInit_ex(context.get(), EVP_aes_128_ecb(), nullptr, key, nullptr))
        return {};
    QByteArray encrypted(frame.size() + EVP_MAX_BLOCK_LENGTH, Qt::Uninitialized);
    int length = 0, tail = 0;
    auto *output = reinterpret_cast<unsigned char *>(encrypted.data());
    if (!EVP_EncryptUpdate(context.get(), output, &length, reinterpret_cast<const unsigned char *>(frame.constData()),
                           int(frame.size())) ||
        !EVP_EncryptFinal_ex(context.get(), output + length, &tail))
        return {};
    encrypted.resize(length + tail);
    return encrypted.toHex().toUpper();
}
} // namespace Lyrics
