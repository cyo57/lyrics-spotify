// SPDX-License-Identifier: Apache-2.0
// QQ QRC format tables/framing adapted from WXRIW/Lyricify-Lyrics-Helper:
// Decrypter/Qrc/{DESHelper,Decrypter}.cs at e875781e2e889d97c3c518fe388decd14805a56f.
// This differs from standard DES in byte order, key compression and S-box entries.
// Use OpenSSL for standard cryptography; this isolated codec exists only for QRC.
#include "qqqrcdecoder.h"
#include <QStringDecoder>
#include <algorithm>
#include <array>
#include <cstdint>
#include <zlib.h>

namespace Lyrics {
namespace {
using RoundKeys = std::array<std::array<uint8_t, 6>, 16>;
constexpr std::array<std::array<uint8_t, 64>, 8> boxes{
    {{{14, 4,  13, 1, 2,  15, 11, 8, 3, 10, 6, 12, 5,  9,  0,  7,  0,  15, 7,  4,  14, 2,
       13, 1,  10, 6, 12, 11, 9,  5, 3, 8,  4, 1,  14, 8,  13, 6,  2,  11, 15, 12, 9,  7,
       3,  10, 5,  0, 15, 12, 8,  2, 4, 9,  1, 7,  5,  11, 3,  14, 10, 0,  6,  13}},
     {{15, 1,  8,  14, 6,  11, 3,  4, 9,  7,  2, 13, 12, 0,  5,  10, 3,  13, 4,  7, 15, 2,
       8,  15, 12, 0,  1,  10, 6,  9, 11, 5,  0, 14, 7,  11, 10, 4,  13, 1,  5,  8, 12, 6,
       9,  3,  2,  15, 13, 8,  10, 1, 3,  15, 4, 2,  11, 6,  7,  12, 0,  5,  14, 9}},
     {{10, 0,  9,  14, 6, 3,  15, 5,  1,  13, 12, 7, 11, 4,  2,  8,  13, 7, 0,  9, 3, 4,
       6,  10, 2,  8,  5, 14, 12, 11, 15, 1,  13, 6, 4,  9,  8,  15, 3,  0, 11, 1, 2, 12,
       5,  10, 14, 7,  1, 10, 13, 0,  6,  9,  8,  7, 4,  15, 14, 3,  11, 5, 2,  12}},
     {{7, 13, 14, 3, 0, 6,  9, 10, 1,  2,  8,  5, 11, 12, 4,  15, 13, 8,  11, 5, 6, 15,
       0, 3,  4,  7, 2, 12, 1, 10, 14, 9,  10, 6, 9,  0,  12, 11, 7,  13, 15, 1, 3, 14,
       5, 2,  8,  4, 3, 15, 0, 6,  10, 10, 13, 8, 9,  4,  5,  11, 12, 7,  2,  14}},
     {{2,  12, 4, 1,  7,  10, 11, 6, 8, 5,  3, 15, 13, 0,  14, 9,  14, 11, 2,  12, 4,  7,
       13, 1,  5, 0,  15, 10, 3,  9, 8, 6,  4, 2,  1,  11, 10, 13, 7,  8,  15, 9,  12, 5,
       6,  3,  0, 14, 11, 8,  12, 7, 1, 14, 2, 13, 6,  15, 0,  9,  10, 4,  5,  3}},
     {{12, 1,  10, 15, 9,  2,  6, 8,  0, 13, 3,  4,  14, 7,  5, 11, 10, 15, 4, 2, 7, 12,
       9,  5,  6,  1,  13, 14, 0, 11, 3, 8,  9,  14, 15, 5,  2, 8,  12, 3,  7, 0, 4, 10,
       1,  13, 11, 6,  4,  3,  2, 12, 9, 5,  15, 10, 11, 14, 1, 7,  6,  0,  8, 13}},
     {{4, 11, 2,  14, 15, 0,  8,  13, 3, 12, 9,  7, 5,  10, 6,  1,  13, 0,  11, 7,  4, 9,
       1, 10, 14, 3,  5,  12, 2,  15, 8, 6,  1,  4, 11, 13, 12, 3,  7,  14, 10, 15, 6, 8,
       0, 5,  9,  2,  6,  11, 13, 8,  1, 4,  10, 7, 9,  5,  0,  15, 14, 2,  3,  12}},
     {{13, 2, 8,  4, 6, 15, 11, 1,  10, 9,  3, 14, 5,  0,  12, 7,  1,  15, 13, 8, 10, 3,
       7,  4, 12, 5, 6, 11, 0,  14, 9,  2,  7, 11, 4,  1,  9,  12, 14, 2,  0,  6, 10, 13,
       15, 3, 5,  8, 2, 1,  14, 7,  4,  10, 8, 13, 15, 12, 9,  0,  3,  5,  6,  11}}}};
constexpr int keyC[] = {56, 48, 40, 32, 24, 16, 8,  0,  57, 49, 41, 33, 25, 17,
                        9,  1,  58, 50, 42, 34, 26, 18, 10, 2,  59, 51, 43, 35};
constexpr int keyD[] = {62, 54, 46, 38, 30, 22, 14, 6,  61, 53, 45, 37, 29, 21,
                        13, 5,  60, 52, 44, 36, 28, 20, 12, 4,  27, 19, 11, 3};
constexpr int compression[] = {13, 16, 10, 23, 0,  4,  2,  27, 14, 5,  20, 9,  22, 18, 11, 3,
                               25, 7,  15, 6,  26, 19, 12, 1,  40, 51, 30, 36, 46, 54, 29, 39,
                               50, 44, 32, 47, 43, 48, 38, 55, 33, 52, 45, 41, 49, 35, 28, 31};
constexpr int rotations[] = {1, 1, 2, 2, 2, 2, 2, 2, 1, 2, 2, 2, 2, 2, 2, 1};
constexpr int expansion[] = {31, 0,  1,  2,  3,  4,  3,  4,  5,  6,  7,  8,  7,  8,  9,  10,
                             11, 12, 11, 12, 13, 14, 15, 16, 15, 16, 17, 18, 19, 20, 19, 20,
                             21, 22, 23, 24, 23, 24, 25, 26, 27, 28, 27, 28, 29, 30, 31, 0};
constexpr int permutation[] = {15, 6, 19, 20, 28, 11, 27, 16, 0,  14, 22, 25, 4,  17, 30, 9,
                               1,  7, 23, 13, 31, 26, 2,  8,  18, 12, 29, 5,  21, 10, 3,  24};
constexpr int initial[] = {57, 49, 41, 33, 25, 17, 9,  1,  59, 51, 43, 35, 27, 19, 11, 3,  61, 53, 45, 37, 29, 21,
                           13, 5,  63, 55, 47, 39, 31, 23, 15, 7,  56, 48, 40, 32, 24, 16, 8,  0,  58, 50, 42, 34,
                           26, 18, 10, 2,  60, 52, 44, 36, 28, 20, 12, 4,  62, 54, 46, 38, 30, 22, 14, 6};
constexpr int inverse[] = {39, 7,  47, 15, 55, 23, 63, 31, 38, 6,  46, 14, 54, 22, 62, 30, 37, 5,  45, 13, 53, 21,
                           61, 29, 36, 4,  44, 12, 52, 20, 60, 28, 35, 3,  43, 11, 51, 19, 59, 27, 34, 2,  42, 10,
                           50, 18, 58, 26, 33, 1,  41, 9,  49, 17, 57, 25, 32, 0,  40, 8,  48, 16, 56, 24};

uint32_t wireBit(const uint8_t *bytes, int bit) {
    return (bytes[bit / 32 * 4 + 3 - bit % 32 / 8] >> (7 - bit % 8)) & 1U;
}

RoundKeys schedule(const uint8_t *key, bool decrypt) {
    uint32_t c = 0, d = 0;
    for (int index = 0; index < 28; ++index) {
        c |= wireBit(key, keyC[index]) << (31 - index);
        d |= wireBit(key, keyD[index]) << (31 - index);
    }
    RoundKeys keys{};
    for (int round = 0; round < 16; ++round) {
        const auto shift = rotations[round];
        c = ((c << shift) | (c >> (28 - shift))) & 0xfffffff0U;
        d = ((d << shift) | (d >> (28 - shift))) & 0xfffffff0U;
        auto &output = keys[decrypt ? 15 - round : round];
        for (int index = 0; index < 48; ++index) {
            const auto state = index < 24 ? c : d;
            const auto bit = index < 24 ? compression[index] : compression[index] - 27;
            output[index / 8] |= uint8_t(((state >> (31 - bit)) & 1U) << (7 - index % 8));
        }
    }
    return keys;
}

uint32_t roundFunction(uint32_t state, const std::array<uint8_t, 6> &key) {
    uint64_t expanded = 0;
    for (int bit : expansion)
        expanded = (expanded << 1) | ((state >> (31 - bit)) & 1U);
    uint64_t keyBits = 0;
    for (uint8_t byte : key)
        keyBits = (keyBits << 8) | byte;
    expanded ^= keyBits;
    uint32_t substituted = 0;
    for (int box = 0; box < 8; ++box) {
        const auto value = uint8_t((expanded >> (42 - box * 6)) & 0x3f);
        const auto index = (value & 0x20) | ((value & 0x1f) >> 1) | ((value & 1) << 4);
        substituted = (substituted << 4) | boxes[box][index];
    }
    uint32_t output = 0;
    for (int bit : permutation)
        output = (output << 1) | ((substituted >> (31 - bit)) & 1U);
    return output;
}

void cryptBlock(const uint8_t *input, uint8_t *output, const RoundKeys &key) {
    uint64_t state = 0;
    for (int bit : initial)
        state = (state << 1) | wireBit(input, bit);
    uint32_t left = uint32_t(state >> 32), right = uint32_t(state);
    for (int round = 0; round < 15; ++round) {
        const auto previous = right;
        right = roundFunction(right, key[round]) ^ left;
        left = previous;
    }
    left ^= roundFunction(right, key[15]);
    state = uint64_t(left) << 32 | right;
    uint64_t result = 0;
    for (int bit : inverse)
        result = (result << 1) | ((state >> (63 - bit)) & 1U);
    for (int byte = 0; byte < 8; ++byte)
        output[byte / 4 * 4 + 3 - byte % 4] = uint8_t(result >> (56 - byte * 8));
}
} // namespace

std::optional<QString> QqQrcDecoder::decode(const QByteArray &cipherHex, QString &error, qsizetype maximumOutputBytes) {
    error.clear();
    if (cipherHex.isEmpty() || cipherHex.size() > 4 * 1024 * 1024 || cipherHex.size() % 16 != 0 ||
        maximumOutputBytes <= 0) {
        error = QStringLiteral("Invalid QRC encrypted length");
        return {};
    }
    maximumOutputBytes = std::min<qsizetype>(maximumOutputBytes, 2 * 1024 * 1024);
    for (char character : cipherHex) {
        if (!((character >= '0' && character <= '9') || (character >= 'a' && character <= 'f') ||
              (character >= 'A' && character <= 'F'))) {
            error = QStringLiteral("Invalid QRC encrypted hex");
            return {};
        }
    }
    const auto encrypted = QByteArray::fromHex(cipherHex);
    QByteArray compressed(encrypted.size(), Qt::Uninitialized);
    constexpr uint8_t key[] = "!@#)(*$%123ZXC!@!@#)(NHL";
    static const std::array<RoundKeys, 3> keys{
        {schedule(key + 16, true), schedule(key + 8, false), schedule(key, true)}};
    for (qsizetype offset = 0; offset < encrypted.size(); offset += 8) {
        std::array<uint8_t, 8> block{};
        cryptBlock(reinterpret_cast<const uint8_t *>(encrypted.constData() + offset), block.data(), keys[0]);
        cryptBlock(block.data(), block.data(), keys[1]);
        cryptBlock(block.data(), reinterpret_cast<uint8_t *>(compressed.data() + offset), keys[2]);
    }
    z_stream stream{};
    stream.next_in = reinterpret_cast<Bytef *>(compressed.data());
    stream.avail_in = uInt(compressed.size());
    if (inflateInit(&stream) != Z_OK) {
        error = QStringLiteral("QRC decompressor initialization failed");
        return {};
    }
    QByteArray inflated;
    int status;
    do {
        std::array<char, 4096> buffer{};
        stream.next_out = reinterpret_cast<Bytef *>(buffer.data());
        stream.avail_out = uInt(buffer.size());
        status = inflate(&stream, Z_NO_FLUSH);
        const auto length = qsizetype(buffer.size() - stream.avail_out);
        if (inflated.size() + length > maximumOutputBytes) {
            inflateEnd(&stream);
            error = QStringLiteral("QRC decompressed content exceeds the size limit");
            return {};
        }
        inflated.append(buffer.data(), length);
    } while (status == Z_OK);
    const auto paddingLength = stream.avail_in;
    const bool validPadding =
        paddingLength < 8 &&
        std::all_of(compressed.cend() - paddingLength, compressed.cend(), [](char value) { return value == 0; });
    inflateEnd(&stream);
    if (status != Z_STREAM_END || !validPadding) {
        error = QStringLiteral("Invalid QRC compressed stream");
        return {};
    }
    QStringDecoder utf8(QStringDecoder::Utf8);
    const QString decoded = utf8(inflated);
    if (utf8.hasError()) {
        error = QStringLiteral("QRC content is not UTF-8");
        return {};
    }
    return decoded;
}
} // namespace Lyrics
