Provider endpoint fields and NetEase EAPI request framing were adapted from
WXRIW/Lyricify-Lyrics-Helper, revision
e875781e2e889d97c3c518fe388decd14805a56f (Apache-2.0):
https://github.com/WXRIW/Lyricify-Lyrics-Helper

The C++ adapters use Qt Network for transport and OpenSSL 3's public EVP APIs for
standard AES/MD5. qqqrcdecoder.cpp adapts the pinned reference's QQ-specific DES
tables, byte order and key compression, isolated as legacy QRC format decoding.
The original Apache-2.0 license is preserved in LYRICIFY-LICENSE.txt.
QQ song-mid LRC/Base64 and NetEase LRC/YRC requests require no account credentials.
These observed service interfaces can change independently of the application.

The numeric QQ fallback supports plaintext and encrypted LRC/QRC responses.
Encrypted input and zlib output have explicit size bounds; invalid hex, bad
compression, invalid UTF-8/XML and malformed timing are distinct from absent
lyrics. Literal line breaks in LyricContent XML attributes are preserved before
the XML reader performs whitespace normalization.

Live evidence is produced by provider_probe, which reports request HTTP status,
source/native IDs, timing-group counts and provenance without lyric bodies.
Synthetic unit tests contain no commercial lyrics.
