# Third-party notices

## Lyricify Lyrics Helper

QQ Music and NetEase service request formats, payload interpretation, and the QQ
QRC compatibility decoder are adapted from
[WXRIW/Lyricify-Lyrics-Helper](https://github.com/WXRIW/Lyricify-Lyrics-Helper),
pinned commit `e875781e2e889d97c3c518fe388decd14805a56f`.

Copyright and license notices are retained in the adapted source and
[src/providers/NOTICE.md](src/providers/NOTICE.md). The upstream Apache License
2.0 is distributed as [licenses/Lyricify-Lyrics-Helper-Apache-2.0.txt](licenses/Lyricify-Lyrics-Helper-Apache-2.0.txt).
Only the source adapters and required wire-format decoder are adapted; no .NET
runtime or Spotify integration is included.

## Linked dependencies

The native build links system Qt 6, LayerShellQt, wayland-client, OpenSSL,
zlib, and OpenCC. They are not vendored into this source tree. Use the license notices
distributed with the chosen dependency builds when redistributing binaries:

- [Qt licensing](https://www.qt.io/licensing/): module/build-dependent LGPL,
  GPL, or commercial terms.
- [LayerShellQt](https://invent.kde.org/plasma/layer-shell-qt): see upstream
  per-file SPDX notices and LICENSES directory.
- [Wayland](https://gitlab.freedesktop.org/wayland/wayland): upstream MIT license.
- [OpenSSL](https://openssl-library.org/source/license/): Apache License 2.0 for
  the required OpenSSL 3 release series.
- [zlib](https://zlib.net/zlib_license.html): zlib license.
- [OpenCC](https://github.com/BYVoid/OpenCC): Apache License 2.0; runtime
  conversion configuration and dictionaries come from the system installation.

## Matching behavior reference

Continuous candidate scoring, quality-aware default selection and Chinese normalization were
researched from [afeibukaixin/Lyrics-Plus](https://github.com/afeibukaixin/Lyrics-Plus),
MIT, revision `a6f5a32814fee2f3914414fd7fdfe0aeea4d2917`. The Qt matching
implementation is written for this application's existing domain contracts;
the reference application and its Rust runtime are not vendored.

Synthetic test lyrics and the application icon are original project assets.
Downloaded online lyrics remain user data; no commercial lyric text is included
in the source/test fixture distribution.

Choosing a license for the project's original application code is outside this
implementation task. This notice does not assign one.
