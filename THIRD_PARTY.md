# License and third-party notices

## Project license

The original application code in this repository is licensed under the GNU
General Public License, version 3 only (SPDX: `GPL-3.0-only`). The full text is
in [LICENSE](LICENSE). Adapted components remain under their own licenses, as
listed below; they are compatible with GPL-3.0 distribution.

## Lyricify Lyrics Helper

QQ Music and NetEase service request formats, payload interpretation, and the QQ
QRC compatibility decoder are adapted from
[WXRIW/Lyricify-Lyrics-Helper](https://github.com/WXRIW/Lyricify-Lyrics-Helper),
pinned commit `e875781e2e889d97c3c518fe388decd14805a56f`.

Copyright and license notices are retained in the adapted source and
[src/providers/NOTICE.md](src/providers/NOTICE.md). The upstream Apache License
2.0 is distributed as
[licenses/Lyricify-Lyrics-Helper-Apache-2.0.txt](licenses/Lyricify-Lyrics-Helper-Apache-2.0.txt)
(also available as [licenses/Apache-2.0.txt](licenses/Apache-2.0.txt)).
Only the source adapters and required wire-format decoder are adapted; no .NET
runtime or Spotify integration is included.

## Linked and bundled dependencies

The Linux packages depend on system libraries. The Windows packages statically
link OpenCC, OpenSSL and zlib into the executable and deploy Qt as DLLs. None of
these libraries are vendored into the source tree. License texts shipped with
the binary packages are under [licenses/](licenses/):

- **Qt 6** ([licensing](https://www.qt.io/licensing/)): used under the
  LGPL-3.0 / GPL-3.0 terms (or a commercial license); license text in
  [licenses/LGPL-3.0.txt](licenses/LGPL-3.0.txt). Windows packages deploy Qt
  DLLs and plugins unchanged so they remain replaceable.
- **LayerShellQt** (https://invent.kde.org/plasma/layer-shell-qt): LGPL-2.1-or-later
  or later; see upstream per-file SPDX notices and LICENSES directory.
- **Wayland** (https://gitlab.freedesktop.org/wayland/wayland): MIT license.
- **OpenSSL 3** (https://openssl-library.org/source/license/): Apache License
  2.0; text in [licenses/Apache-2.0.txt](licenses/Apache-2.0.txt).
- **zlib** (https://zlib.net/zlib_license.html): zlib license; text in
  [licenses/zlib.txt](licenses/zlib.txt).
- **OpenCC** (https://github.com/BYVoid/OpenCC): Apache License 2.0; text in
  [licenses/Apache-2.0.txt](licenses/Apache-2.0.txt). Runtime conversion
  configuration and dictionaries come from the system installation on Linux and
  are shipped in the `opencc/` directory on Windows.

## Matching behavior reference

Continuous candidate scoring, quality-aware default selection and Chinese
normalization were researched from
[afeibukaixin/Lyrics-Plus](https://github.com/afeibukaixin/Lyrics-Plus), MIT,
revision `a6f5a32814fee2f3914414fd7fdfe0aeea4d2917`. The Qt matching
implementation is written for this application's existing domain contracts;
the reference application and its Rust runtime are not vendored.

Synthetic test lyrics and the application icon are original project assets.
Downloaded online lyrics remain user data; no commercial lyric text is included
in the source/test fixture distribution.

QQ Music, NetEase Cloud Music and Spotify are trademarks of their respective
owners; this project is not affiliated with or endorsed by them.
