# Lyric Linux

<!-- impeccable:product-schema 1 -->

## Platform

Two native desktop clients share one C++20/Qt 6 QML codebase: Linux on Wayland
(MPRIS over D-Bus, Layer Shell desktop lyrics) and Windows 11 (System Media
Transport Controls sessions, top-most transparent Win32 desktop lyrics). KDE
Plasma and other compositors exposing Layer Shell support desktop lyrics; the
ordinary window remains usable without that protocol. This project is neither a
website nor an iOS/Android app.

## Users and Purpose

Listeners play audio in an existing MPRIS-compatible player on Linux or a media
session published to the Windows system media controls, and want synchronized
lyrics in a reading window or above other desktop applications. Lyric Linux
finds and displays lyrics and can send explicit playback commands to the selected
external player. Audio playback and downloading remain outside this application.

## Operating Context

The application discovers players, automatically matches lyrics from QQ Music
and NetEase, and offers manual search/correction, LRC import and per-song timing
adjustments. The window and desktop overlay share one document and playback
timeline. Cached/imported lyrics and durable manual choices work across restarts.

## Capabilities and Constraints

- Native C++20/Qt 6 QML application, without a web server or browser shell.
- Desktop single-line, current-plus-next, and original-plus-translation modes.
- Independent window/desktop appearance and translation preferences are the
  approved F15–F17 revision; installed-font selection and custom desktop shadows
  are included. Font-file import and GUI shadow editing are outside that scope.
- Pointer pass-through and draggable desktop placement remain recoverable from
  Main. Its toolbar directly toggles desktop visibility and “锁定桌面歌词”,
  synchronized with settings. The overlay does not take keyboard focus or reserve
  work area. On Windows it is a top-most, non-activating tool window kept out of
  the taskbar; a top-most window cannot cover exclusive-fullscreen games, while
  borderless fullscreen windows can be covered.
- Previous, play/pause and next control the selected external player when its
  advertised capabilities permit. The main transport row is enabled by default,
  automatically fading out until pointer proximity or keyboard focus reveals it.
  Settings → General remembers its enabled preference and contains player selection.
- Clicking timed lyrics can request an observed player seek; manual browsing
  suspends automatic following. Main's close action exits the application.
- Lyrics, song metadata and candidate text are literal content, including angle
  brackets. Chinese and Latin text must both remain readable.

## Confirmed Product Direction

The user selected lyric reading as Main's primary job and a subdued atmosphere
derived from album artwork. Search, correction and settings open on demand.
Appearance controls are grouped by the view they affect, with preview and
independent reset. This direction was explicitly approved on 2026-10-13.

The subsequent F18–F19 revision adopts Apple Music-inspired lyric hierarchy:
left-aligned original/translation, subdued surrounding lines and soft cover
colors. The immersive typography preset is explicit and window-only. Desktop
current/next skips empty groups, retaining A/B through timed blanks and dimming
A for source-start intervals of8 seconds or more only after entering the blank.
Raw timing, translations and seek targets stay shared and unchanged.

The UI layout revision approved on2026-10-30 brings Main closer to Apple Music's
fullscreen composition: a larger rounded cover, generous lyric column, quiet
grouped actions below. Search/correction and settings
share the dark control treatment. New window profiles use large bold white
lyrics; saved custom styles remain authoritative, with the explicit window
preset available to adopt the new typography. Desktop appearance stays separate.

The subsequent player-controls revision approved on2026-10-30 moves player
selection into General settings and uses magnifier/gear entry icons. Optional
transport controls sit at the bottom; observed player state determines their
icons and capability-aware availability. Saved enablement survives restart.
Transport fades without changing lyric geometry; the source/status area stays
one fixed-height line even during song transitions, with hover text for overflow.

F20–F21 adds one-pass horizontal reveal for long desktop rows, with complete-text
priority, chosen typography and two physical rows preserved. Hovering/dragging
an unlocked overlay reveals its bounds and a lock icon; clicking it enables
native pass-through, recoverable from Main. Playback pause/seek remains shared.

## Evidence on Hand

README.md documents runtime behavior and supported environments. The current
requirements, design, implementation plan and validation records live in
`.trellis/tasks/10-11-wayland-lyrics-mvp/`. Synthetic lyric/cover fixtures used in
validation are labeled as such; they are not a bundled music catalog.

## Product Principles

- Keep lyric reading primary while making correction and recovery discoverable.
- Separate appearance preferences without separating playback truth.
- Preserve saved user choices through migration, reset boundaries and failures.
- Explain missing data and unsupported capabilities without inventing success.
