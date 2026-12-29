# Lyric Linux & Lyric Windows

**English** | [简体中文](README.zh-CN.md)

[![CI](https://github.com/cyo57/lyrics-spotify/actions/workflows/ci.yml/badge.svg)](https://github.com/cyo57/lyrics-spotify/actions/workflows/ci.yml)
[![Latest release](https://img.shields.io/github/v/release/cyo57/lyrics-spotify)](https://github.com/cyo57/lyrics-spotify/releases/latest)
[![License: GPL-3.0-only](https://img.shields.io/badge/license-GPL--3.0--only-blue.svg)](LICENSE)

A native desktop lyrics companion for **Linux (Wayland)** and **Windows 11**.
It follows whatever you are already playing in an external music player, finds
time-synced lyrics from QQ Music and NetEase Cloud Music, and shows them in a
spacious reading window and in an optional transparent desktop overlay. It
never plays audio, requires no account, and uses no Spotify API.

## Features

- **Automatic playback following** — Linux players through MPRIS; on Windows 11
  through System Media Transport Controls (QQ Music, NetEase Cloud Music,
  Spotify, browsers and other apps shown in the Windows media flyout). A manual
  player picker is available when several sessions are active.
- **Synced lyrics search** — QQ Music and NetEase Cloud Music are searched
  automatically and candidates are ranked by title, artist, album, duration and
  version evidence (non-Live recordings are preferred when the player title does
  not say Live). Timed lyrics are preferred over plain text, and translation
  lines from the provider stay aligned by timestamp.
- **Reading window + desktop overlay** — a cover-driven, Apple Music–inspired
  window with a large rounded cover and edge-fading lyric column; a transparent,
  always-on-top desktop overlay that supports single line, current + next line,
  and original + translation display.
- **Interaction** — click a timed lyric to seek the player (when supported),
  previous / play-pause / next controls, import local LRC files, manual lyric
  search and source correction, and per-document timing offsets.
- **Desktop overlay control** — enable or disable desktop lyrics from the main
  window; unlock to drag the overlay anywhere on any monitor and lock it to make
  it click-through. On Windows it stays out of the taskbar and never steals
  focus.
- **Independent appearance** — window lyrics and desktop lyrics each keep their
  own installed-font family, size, weight, active/inactive/translation colors,
  visibility and (for the desktop) shadow, opacity and blur settings.
- **Local and private** — lyrics library (SQLite), settings and caches stay on
  your machine; there is no telemetry.

## Download

Grab the latest files from
[**Releases**](https://github.com/cyo57/lyrics-spotify/releases/latest).
Every release includes `SHA256SUMS.txt` for verification.

| Platform | File | Notes |
| --- | --- | --- |
| Windows 11 x64 | `lyric-windows-<version>-setup.exe` | Installer with Start menu shortcuts and uninstaller |
| Windows 11 x64 | `lyric-windows-<version>-win64.zip` | Portable — extract and run `lyric-windows.exe` |
| Arch / CachyOS | `lyric-linux-<version>-1-x86_64.pkg.tar.zst` | pacman package |
| Arch / CachyOS (debug) | `lyric-linux-debug-<version>-1-x86_64.pkg.tar.zst` | Optional detached debug symbols for the pacman package |
| Debian testing/sid | `lyric-linux_<version>_amd64.deb` | Built for Qt 6.8+ and LayerShellQt 6.6+ |
| Fedora | `lyric-linux-<version>-1.x86_64.rpm` | RPM package |

### Windows 11

Run the installer or unpack the portable zip and start `lyric-windows.exe`.
The installer creates Start menu entries for the main window and for desktop
lyrics; the portable build can be started directly with desktop lyrics via:

```powershell
.\lyric-windows.exe --overlay
```

The Windows packages are not code-signed, so Windows SmartScreen may show a
warning on first launch: choose **More info → Run anyway**.

### Linux

Install the package for your distribution:

```sh
# Arch / CachyOS
sudo pacman -U lyric-linux-0.1.0-1-x86_64.pkg.tar.zst

# Debian / Ubuntu (25.10+ or Debian testing/sid, with Qt >= 6.8 and LayerShellQt >= 6.6)
sudo apt install ./lyric-linux_0.1.0_amd64.deb

# Fedora
sudo dnf install ./lyric-linux-0.1.0-1.x86_64.rpm
```

Start **Lyric Linux 桌面歌词** from the application menu or run:

```sh
lyric-linux --overlay
```

Remove the package with `sudo pacman -Rns lyric-linux` (Arch) or
`sudo apt remove lyric-linux` / `sudo dnf remove lyric-linux`. User settings and
lyrics stay in your home directory.

## Requirements

- **Windows 11 x64.** The player must publish its playback to the Windows media
  controls (SMTC); most current QQ Music, NetEase Cloud Music, Spotify and
  browser versions do.
- **Linux with a Wayland session.** Desktop lyrics need a compositor that
  exposes the `zwlr_layer_shell_v1` Layer Shell protocol (KDE Plasma, labwc,
  wlroots-based compositors). Without it the normal window still works; GNOME
  overlays and X11 are not supported. The player must expose MPRIS.
- Network access to QQ Music and NetEase Cloud Music endpoints is required for
  lyric search. No Spotify Web API is used.

## Usage

- **Start** — launching normally opens the main window. `--overlay` starts with
  desktop lyrics shown.
- **Choose a player** — **Settings → General** (gear icon) lists active players.
  Automatic mode keeps the currently playing player until a switch is needed.
- **Find or fix lyrics** — the magnifier button (**查找歌词** / Search) opens
  manual search, local LRC import and song correction. Search, candidate
  selection and LRC import also work without a player as a transient lyric
  preview. The status line at the bottom of the window shows the lyric source
  and keeps a small detached-player hint while retained lyrics remain visible;
  hover it for the full message.
- **Playback controls** — previous, play/pause and next fade in when the pointer
  approaches the bottom-center controls or when focused by keyboard. They can
  be disabled in **Settings → General**.
- **Desktop lyrics** — use the main window's **桌面歌词** toggle to show or hide
  the overlay and **锁定桌面歌词** to make it click-through. Unlock it to drag the
  overlay; while hovered or dragged it shows a thin outline and a top-right lock
  button that locks it again. **Settings → Desktop lyrics** selects the display
  mode (single line, current + next, original + translation), appearance and
  shadow options.
- **Lyric timing** — **Settings → Lyrics** and the correction panel contain the
  per-song timing offset. Clicking a timed lyric seeks the player when it
  advertises seek support.

## Known limitations and troubleshooting

- **Player does not appear** — the player must publish to MPRIS (Linux) or SMTC
  (Windows); check that the app is actively playing and restart it if needed.
- **VLC reports no title for local audio** — on Linux, when the player omits the
  title, the app uses the audio filename to infer a title and artist for online
  lyrics searches. The search excludes the directory path. If the filename
  doesn't follow the “Artist - Title” pattern, use the magnifier to search manually.
- **Clicking lyrics does nothing** — the player does not advertise seek or
  playback-position control, or the current track has no usable identifier.
  Unsupported actions stay disabled with a tooltip.
- **Lyrics are wrong or missing** — use the magnifier to search manually or pick
  another candidate source. Only QQ Music and NetEase Cloud Music are queried;
  rare tracks may have no usable result.
- **Windows fullscreen games** — the overlay can cover borderless fullscreen
  windows, but not exclusive-fullscreen games. Use borderless windowed mode for
  games if you want lyrics on top.
- **Progress looks out of sync on Windows** — SMTC position precision depends on
  the player. The client reports synchronization unavailable rather than
  inventing progress; players that do not update their timeline can drift.
- **No desktop overlay on GNOME / X11** — these sessions lack Layer Shell
  support for third-party overlays; the main window remains usable.
- **Traditional Chinese text in the player is not simplified on screen** —
  OpenCC conversion is used only for search and metadata comparison; displayed
  metadata and lyrics keep the original text.

## Build from source

See [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md) for Linux and Windows build
instructions, tests, packaging recipes, CI details and the release process.
Windows packages are produced by `scripts/build-windows-package.ps1`; Linux
packages by `scripts/build-arch-package.sh` (Arch), CPack `DEB`/`RPM` (Debian
testing, Fedora). Continuous integration builds and tests both platforms and
publishes release assets automatically when a `v*` tag is pushed.

## License

Original application code is licensed under the **GNU General Public License,
version 3 only** (`GPL-3.0-only`) — see [LICENSE](LICENSE). Adapted QRC
decoding and service adapters from Lyricify-Lyrics-Helper remain under
Apache-2.0; Qt, LayerShellQt, Wayland, OpenSSL, zlib and OpenCC notices are
listed in [THIRD_PARTY.md](THIRD_PARTY.md) and shipped in `licenses/`.

QQ Music, NetEase Cloud Music and Spotify are trademarks of their respective
owners. This project is not affiliated with or endorsed by them.
