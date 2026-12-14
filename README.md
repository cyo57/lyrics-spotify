# Lyric Linux

Native Qt/QML lyrics companion for KDE Plasma Wayland and other compositors
with Layer Shell, plus a Windows 11 client built from the same sources. It reads
MPRIS metadata/position from a Linux media player or System Media Transport
Controls sessions on Windows, searches
QQ Music and NetEase Cloud Music, and renders one shared line timeline in a
normal scrolling window and a transparent desktop overlay. Clicking a timed
lyric can request the corresponding MPRIS playback position; no Spotify API
is used.

## Build and run

Dependencies: C++20 compiler, CMake 3.24+, Ninja, Qt 6.8+ (Core, Gui, Quick,
QuickControls2, DBus, Network, Sql, Concurrent, Test), LayerShellQt 6.6+,
wayland-client, OpenSSL 3, zlib, and OpenCC with its `t2s.json` conversion data.
The Qt Quick Dialogs QML module is required for the visual color/file dialogs.
Qt Quick Effects is required for desktop lyric shadows (both modules ship in
Arch/CachyOS `qt6-declarative`; no Qt5Compat dependency is used).
The Qt SVG image plugin (`qt6-svg` on Arch/CachyOS) renders the desktop lock icon.
Available `tw2sp.json` and `hk2sp.json` data also improve metadata comparison;
missing optional variants fall back to the original/supported forms.
Tested builds use Qt 6.12.0 and
LayerShellQt 6.7.5; the stated minimum-version combinations remain unverified.

```sh
cmake -S . -B /tmp/lyric-linux-build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build /tmp/lyric-linux-build --parallel 2
QT_QPA_PLATFORM=wayland /tmp/lyric-linux-build/lyric-linux --overlay
```

If CMake/Ninja are missing, install tools in a uv-managed environment:

```sh
UV_CACHE_DIR=/tmp/lyric-linux-uv-cache uv venv /tmp/lyric-linux-tools
UV_CACHE_DIR=/tmp/lyric-linux-uv-cache uv pip install --python /tmp/lyric-linux-tools/bin/python cmake ninja
PATH=/tmp/lyric-linux-tools/bin:$PATH cmake -S . -B /tmp/lyric-linux-build -G Ninja -DBUILD_TESTING=ON
```

Open the gear icon and use **设置 → 通用** to select a player manually, including
while it reconnects. Automatic
mode keeps the selected playing player until a switch is necessary. Pauses,
rate changes, seeks, owner restarts and missing position have separate handling;
unknown progress is shown as synchronization unavailable.

The bottom playback controls send previous, play/pause and next commands to the
selected player. Unsupported actions are disabled; playback state follows the
player's observations. Controls fade out until the pointer approaches their
bottom-center area; keyboard focus also reveals them. Their space stays reserved
so lyrics do not jump on hover. **通用 → 显示播放控制** enables this behavior by
default, remembers the choice and can disable the row entirely. Neither fading
nor disabling it stops playback or lyric synchronization.

The bottom lyric-source/status area always uses one fixed-height line, including
while switching songs. Long messages are elided; hover shows the complete text.

QQ Music and NetEase are both searched automatically. Continuous title, artist,
album, duration and version evidence ranks the candidates. When the player title
does not identify a Live recording, non-Live results take priority even if a
provider lists a Live version first. If only weak/conflicting or Live candidates
remain, the application still chooses a default automatically. A failed/empty
fetch falls through to the next candidate across sources; useful timed lyrics
take priority over plain text. Similar usable results can be compared by parsed
lyric quality. Manual search/source correction remains available, and saved
manual choices/imports take priority.

Automatic matches are disposable cache mappings with a matching-policy version.
Old automatic mappings keep their offline lyrics while the new matcher refreshes
them online; an unsuccessful refresh preserves usable cached content. This does
not convert an automatic default into a saved manual binding.

Traditional Chinese titles and artists are simplified with OpenCC for queries
and metadata comparison. Player metadata, displayed lyrics and durable recording
keys keep their original text. Japanese metadata with kana avoids Chinese
conversion. Arbitrary English/Chinese artist aliases are not inferred.

## Lyrics and settings

Use **导入 LRC** to copy a local lyric into the library for the current song.
Manual source choices, imported content and per-document timing adjustments
persist. A positive advance makes lines appear earlier. Provider translations
align by timestamp; missing translation leaves the original visible. LRC and
line timing from QRC/YRC are supported, with plain lyrics shown without a
synchronization claim.

The Apple Music-inspired main window pairs a large rounded cover with a spacious,
left-aligned lyric column. Desktop visibility/lock, optional playback controls,
search and settings actions sit below it. Current words
lead over smaller translations and dim surrounding lines. Lyrics fade at the
viewport edges; soft background regions take colors from the cover and blend
when it changes, falling back to neutral without artwork. Compact windows retain
a small cover header. The magnifier (**查找歌词**) opens search, import and song correction tools;
the correction panel and settings remain scrollable at the640x400 minimum size.

Settings separate **窗口歌词** and **桌面歌词**. Each remembers its own installed
font family, size, weight, active/inactive/translation colors and translation
visibility, with a synthetic preview and independent **恢复默认**. Missing fonts
fall back to the system font while retaining the requested family. Desktop
lyrics also support shadow color, opacity, blur and horizontal/vertical offsets;
advanced shadow controls are collapsed initially. Color changes persist on
confirmation; cancellation leaves saved colors unchanged. Slider drags preview
locally and save on release.

New profiles use38px, weight700 white window lyrics; desktop defaults remain28px,
weight600 and gold. Existing saved styles are preserved. Under **设置 → 窗口歌词**,
**应用沉浸阅读预设** explicitly adopts the larger white window style while keeping
the selected font family and translation visibility. **恢复默认** resets only
the selected view to its defaults.

The first upgrade copies the old shared size, highlight and translation setting
into each missing new setting. Existing per-view values win. Later edits and
resets stay independent; song bindings, timing and overlay placement are retained.
Legacy keys remain for older binaries but no longer receive appearance edits.
The desktop display modes are **单行歌词**, **双行歌词** (default: current
original + next original), and **双行歌词（原文+翻译）**. The third mode uses
current original + translation when that group has a visible nonblank translation;
otherwise it behaves exactly like the second mode, including its animation.
This also covers partially translated documents and the translation toggle.
Both lines follow the same timeline after a seek. Current/next skips empty lyric
groups. During timed blanks between A and B, it retains A/B: if their original
start times differ by less than8 seconds, A stays highlighted; at8 seconds or
more, A dims once the blank starts. B highlights only at its actual timestamp.
An inactive timing gap clears both rows, and no next row is invented at the end.
Normal progression in current/next mode uses a220 ms upward
handoff: the current row fades out, the next becomes highlighted current, and
the incoming row enters below. Seeks, document/player changes and interrupted
handoffs show the latest shared state without queueing obsolete rows.
Long desktop rows reveal horizontally once during their lyric interval, showing
the head then the tail at the chosen font size. Short rows stay centered, next-line
previews stay at the head, and original/translation share progress. Pause freezes
scrolling and seeking adopts the corresponding position. Brief intervals scroll
faster to prioritize complete text; no ellipsis, wrapping or font shrinking.
Disable click-through to drag the overlay; hovering or dragging shows a thin
boundary and a top-right lock icon. Click the icon to enable pass-through again;
use Main's **锁定桌面歌词** quick toggle or desktop settings to recover mouse
interaction. Main's **桌面歌词** toggle directly shows or hides the overlay;
**设置** remains a separate action. Both toggles stay synchronized with settings.
Hover keeps size fixed.
Placement updates continuously even while playback is paused and is saved when
the drag ends. The position lock has been removed; legacy lock preferences are
discarded.
The settings window scrolls on small logical displays. Dragging the scrolling
lyrics pauses automatic following; **跟随播放** restores it. Clicking a timed
lyric seeks to its normalized timestamp minus the current advance. The player
must advertise CanControl and CanSeek and supply a valid current track ID.
Following resumes only after an acknowledged request and a fresh observed
position, and a later manual scroll remains respected. Paused playback stays
paused. Unsupported players and failed requests show a status without inventing
a local playback position. Overlay height follows the font size, preserving
both physical lines and the hover control clearance.

The main window always provides overlay recovery controls.
Closing the main window's X exits the application and desktop lyrics. Minimize,
closing settings dialogs and changing overlay input do not exit the application.
Overlay enabled preferences are preserved for the next launch.

The overlay uses
LayerOverlay (above ordinary/fullscreen game windows), no keyboard focus, and
no exclusive work area. Click-through changes
remap only the overlay; the main window remains an ordinary xdg surface.
If output scaling/removal makes the normal window too large for its screen,
it requests maximization so the compositor fits its controls and decorations.
System/security surfaces and ordering among other overlays remain compositor
policy. Without Layer Shell,
the normal lyrics window remains usable. GNOME-specific overlays and X11 are
outside the current support scope.

Clearing downloaded cache preserves bindings, imported content and offsets.
A bound provider document evicted from cache is fetched by its exact source ID;
it is never silently replaced with another recording. Storage failure leaves
current in-memory lyrics readable and reports that the operation was not saved.

Persistent paths follow QStandardPaths: the durable SQLite library under
AppDataLocation, disposable downloads under CacheLocation, and presentation
preferences in QSettings. Local imports copy content, so deleting the original
file does not invalidate the binding.

## Verification and synthetic diagnostics

```sh
QT_QPA_PLATFORM=offscreen dbus-run-session -- ctest --test-dir /tmp/lyric-linux-build --output-on-failure
cmake --build /tmp/lyric-linux-build --target all_qmllint
cmake --build /tmp/lyric-linux-build --target format-check
```

Isolate diagnostic preferences/caches under `/tmp`:

```sh
XDG_CONFIG_HOME=/tmp/lyric-linux-diagnostic/config \
XDG_DATA_HOME=/tmp/lyric-linux-diagnostic/data \
XDG_CACHE_HOME=/tmp/lyric-linux-diagnostic/cache \
QT_QPA_PLATFORM=wayland /tmp/lyric-linux-build/lyric-linux \
  --diagnostic --overlay --quit-after 15000
```

Diagnostics use original synthetic text and a local monotonic clock, and
neither observe nor change real players. `--toggle-input-after 4000` exercises
native overlay remapping. `LYRIC_LINUX_DIAGNOSTIC_PAUSED=1` holds diagnostic
lyrics still to test placement updates independently from line changes.
Automated tests use private D-Bus players, delayed
source results and temporary SQLite stores; native pointer/focus/scaling/output
behavior still requires compositor tests.

Native surface/input proofs have run on KDE Plasma/KWin 6.7.5 and a headless
labwc 0.20.2/wlroots 0.20.2 session. Fullscreen stacking was reproduced with
active Party Animals on KWin and verified after switching to LayerOverlay,
including click-through remaps without taking game focus. A native fullscreen
fixture also verifies rendered stacking/focus on labwc; see
[fullscreen validation](.trellis/tasks/10-11-wayland-lyrics-mvp/research/fullscreen-layer-validation.md).
Restart an existing lyrics instance after updating to apply the new surface layer.
Headless output scaling/removal verifies
protocol behavior, not every physical monitor configuration. Real playback
pause/seek accuracy remains dependent on the player's reporting quality;
read-only host inspection does not exercise those user playback actions.

## Windows 11 client

The same source tree builds a Windows 11 x64 client on the Windows System Media
Transport Controls (SMTC) API. QQ Music, NetEase Cloud Music, Spotify, browsers
and any other player that publishes to the Windows media flyout are discovered
automatically; selection, transport commands and lyric seeking use the same
capability and generation checks as the Linux client. SMTC runs on its own
multi-threaded apartment thread so the GUI thread keeps Qt's single-threaded COM
apartment for native dialogs.

Desktop lyrics are an always-on-top, transparent, non-activating tool window
kept out of the taskbar and switched with the same lock/click-through controls.
A top-most window can cover borderless fullscreen applications but not
exclusive-fullscreen games; keep games in borderless windowed mode when the
overlay must stay visible. Clicking through uses `WS_EX_TRANSPARENT`, and the
window never takes focus while locked.

Requirements: Windows 11 x64, Visual Studio 2022 Build Tools with the MSVC v143
toolset and the Windows 11 SDK (C++/WinRT projection headers), Qt 6.8+ for MSVC
2022 x64, vcpkg with `opencc`, `zlib` and `openssl` for the
`x64-windows-static-md` triplet, and CMake 3.24+.

```powershell
# one-time dependencies
git clone https://github.com/microsoft/vcpkg.git D:\vcpkg
D:\vcpkg\bootstrap-vcpkg.bat
D:\vcpkg\vcpkg.exe install opencc:x64-windows-static-md zlib:x64-windows-static-md openssl:x64-windows-static-md
$env:LYRIC_QT_DIR = 'D:\Qt\6.8.3\msvc2022_64'
$env:LYRIC_VCPKG_ROOT = 'D:\vcpkg'

# build and run the tests (offscreen Qt)
cmake --preset windows-debug
cmake --build --preset windows-debug
ctest --preset windows-debug

# portable package
./scripts/build-windows-package.ps1
```

`build-windows-package.ps1` builds Release, runs `windeployqt`, copies the
OpenCC conversion data and third-party notices, and writes
`dist/lyric-windows-0.1.0-win64.zip`. The static-md triplet keeps the zip free of
third-party DLLs; only Qt libraries and plugins are deployed. Start
`lyric-windows.exe --overlay` for desktop lyrics. Preferences live under
`%APPDATA%\LyricLinux\lyric-windows`, the SQLite lyrics library under
`%LOCALAPPDATA%\LyricLinux\lyric-windows`, and caches under
`%LOCALAPPDATA%\LyricLinux\lyric-windows\cache`.

SMTC timeline precision depends on the player: the client polls the timeline,
extrapolates from the reported `LastUpdatedTime`, and reports synchronization
unavailable instead of inventing progress. Players that do not advertise
position control keep lyric clicking disabled.

## Arch / CachyOS package installation

Install build dependencies once, then build as your normal user from this checkout:

```sh
sudo pacman -S --needed base-devel cmake ninja pkgconf \
  qt6-base qt6-declarative qt6-wayland layer-shell-qt wayland opencc openssl zlib dbus
./scripts/build-arch-package.sh
sudo pacman -U ./dist/lyric-linux-0.1.0-1-$(uname -m).pkg.tar.zst
```

The helper also works via an absolute path from any working directory. It packs
the current source, including local edits, and supplies a SHA-256 checksum to
`packaging/arch/PKGBUILD`. Source snapshots, builds and staging stay under `/tmp`
and are cleaned up on exit; completed packages remain in `dist/`. The package
uses the host's `makepkg.conf` compiler/compression settings; use the exact output
filename if your configuration changes the package suffix. CachyOS may enable
CPU-specific optimizations, so this local build is intended for the current host.
`CMAKE_BUILD_PARALLEL_LEVEL` overrides the default two build jobs.

The seven CTest suites run with offscreen Qt in an isolated D-Bus session during
packaging. `--verifysource` checks the snapshot without compiling; `--allsource`
creates a source package in `dist/`. Additional arguments are passed to `makepkg`:
`./scripts/build-arch-package.sh -si` can install missing dependencies and the
finished package using the usual sudo authentication. Never run the helper as root.

After editing the source without changing its version, rebuild and reinstall with
`./scripts/build-arch-package.sh -fsi`. The `-f` flag replaces an existing package
with the same version; omit `-i` if you only want to build it.

The package installs `/usr/bin/lyric-linux`, the KDE menu entry, icon and existing
third-party notices through CMake. Start **Lyric Linux 桌面歌词** from the menu,
or run `lyric-linux --overlay`. Exit an old instance before launching the update.
Remove the package with `sudo pacman -Rns lyric-linux`; personal lyrics/settings
remain in your user data directories. The project's original application code
has no assigned license; third-party notices do not grant one for the whole app.

## Local installation and attribution

```sh
cmake --install /tmp/lyric-linux-build --prefix /tmp/lyric-linux-install
```

This stages the executable, desktop entry, icon and attribution files. For a
durable installation in your current user account (no sudo), use:

```sh
cmake --install /tmp/lyric-linux-build --prefix "$HOME/.local"
sed -i "s|^Exec=.*|Exec=\"$HOME/.local/bin/lyric-linux\" --overlay|" \
  "$HOME/.local/share/applications/lyric-linux.desktop"
kbuildsycoca6
QT_QPA_PLATFORM=wayland "$HOME/.local/bin/lyric-linux" --overlay
```

If using the temporary build tools above, replace `cmake` with
`/tmp/lyric-linux-tools/bin/cmake`. The absolute Exec path makes the KDE menu
launcher work even when `~/.local/bin` is absent from the desktop session PATH.
The app appears as **Lyric Linux 桌面歌词** in the KDE menu. Exit an old instance
before starting an updated binary.

When running directly from `/tmp`, a warning such as `Could not register app ID:
App info not found for 'lyric-linux'` means the host portal cannot find the
matching desktop entry in its normal application directories. The user install
above installs that entry; the `/tmp` staging share directory is not registered
automatically. This warning is separate from Main/Overlay shutdown; do not
remove the app ID or suppress logging to hide a missing desktop installation.

Runtime
Qt/Wayland/LayerShellQt/OpenCC libraries and OpenCC conversion data must be
installed on the destination system.
QQ/NetEase interface behavior and adapted QRC decoding reference
WXRIW/Lyricify-Lyrics-Helper. See THIRD_PARTY.md and licenses/ for notices.
