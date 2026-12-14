---
name: Lyric Linux
description: Native lyric reading with large artwork, white window typography and a cover-derived atmosphere.
colors:
  lyric-active: '#f0d68a'
  control-highlight: '#e64d64'
  lyric-inactive: '#b6becb'
  lyric-translation: '#d6dce5'
  window-base: '#19191d'
  artwork-fallback-top: '#17202d'
  artwork-fallback-bottom: '#10151e'
  panel: '#252529'
  control-button: '#39393e'
  control-text: '#eceff4'
  placeholder: '#b2bac7'
  secondary-text: '#b9c4d0'
  settings-help: '#b6c0cf'
  notice: '#edbb82'
  preview: '#19191d'
  panel-border: '#48484f'
  swatch-border: '#a8b3c1'
  lyric-outline: '#10151c'
  shadow: '#000000'
  overlay-boundary: '#a6b4c6'
  overlay-lock-icon: '#f4f6fa'
  overlay-lock: '#25303e'
  overlay-lock-hover: '#344255'
  overlay-lock-pressed: '#45566d'
  toolbar-surface: transparent
  toolbar-hover: rgba(255, 255, 255, 0.094118)
  toolbar-pressed: rgba(255, 255, 255, 0.156863)
  toolbar-disabled-text: '#8793a2'
  toolbar-track-off: '#64646e'
  toolbar-track-disabled: '#39414d'
  window-active: '#ffffff'
  settings-button: '#3b3b42'
  main-input: '#242428'
  toolbar-thumb-on: '#41414a'
  action-surface: rgba(255, 255, 255, 0.031373)
  action-text: '#efeff4'
  action-disabled-text: '#88888f'
  focus: '#f5b7c0'
  tab-track: '#19191d'
  tab-selected: '#494950'
  tab-hover: '#303036'
  tab-text: '#c6c6cf'
  picker-popup: '#29292e'
  picker-highlight: '#505057'
  picker-selected: '#3a3a42'
  settings-indicator: '#b6c0cf'
  basic-pressed: '#505057'
  basic-option-highlight: '#414149'
  basic-option-pressed: '#505057'
  basic-highlighted-text: '#ffffff'
  icon-disabled: '#7f8089'
  icon-active: rgba(255, 255, 255, 0.125490)
typography:
  lyric-default:
    fontSize: 28px
    fontWeight: 600
  translation-default:
    fontSize: 20px
    fontWeight: 600
  window-translation-default:
    fontSize: 24px
    fontWeight: 400
    lineHeight: 1.25
  song-title-wide:
    fontSize: 24px
    fontWeight: 600
  song-title-compact:
    fontSize: 18px
    fontWeight: 600
  panel-title:
    fontSize: 26px
    fontWeight: 600
  section-title:
    fontSize: 18px
    fontWeight: 600
  metadata:
    fontSize: 14px
  status:
    fontSize: 12px
  window-default:
    fontSize: 38px
    fontWeight: 700
    lineHeight: 1.2
  action:
    fontSize: 13px
  toolbar-toggle:
    fontSize: 12px
rounded:
  swatch: 4px
  overlay-chrome: 5px
  toolbar: 6px
  artwork-frame: 12px
  preview: 10px
  dialog: 12px
  artwork-compact: 6px
  action: 8px
  tab: 7px
  tab-track: 9px
spacing:
  row: 8px
  form-column: 16px
  form-row: 16px
  settings-group: 18px
  appearance-group: 20px
  window-wide-horizontal: 48px
  window-compact-horizontal: 16px
  window-preview: 24px
  correction-inset: 28px
  scrollbar-gutter: 12px
components:
  player-picker:
    backgroundColor: '{colors.toolbar-surface}'
    textColor: '{colors.control-text}'
    rounded: '{rounded.toolbar}'
    height: 36px
    typography: '{typography.action}'
  toolbar-toggle:
    backgroundColor: transparent
    textColor: '{colors.control-text}'
    rounded: '{rounded.toolbar}'
    height: 38px
    padding: 8px
    typography: '{typography.toolbar-toggle}'
  input-main:
    backgroundColor: '{colors.main-input}'
    textColor: '{colors.control-text}'
  input-settings:
    backgroundColor: '{colors.window-base}'
    textColor: '{colors.control-text}'
  settings-dialog:
    backgroundColor: '{colors.panel}'
    textColor: '{colors.control-text}'
    rounded: '{rounded.dialog}'
    padding: 24px
  lyric-preview:
    backgroundColor: '{colors.preview}'
    rounded: '{rounded.preview}'
    padding: 24px
  lyric-current:
    textColor: '{colors.lyric-active}'
    typography: '{typography.lyric-default}'
  overlay-lock:
    backgroundColor: '{colors.overlay-lock}'
    textColor: '{colors.overlay-lock-icon}'
    rounded: '{rounded.overlay-chrome}'
    size: 32px
  overlay-lock-hover:
    backgroundColor: '{colors.overlay-lock-hover}'
  overlay-lock-pressed:
    backgroundColor: '{colors.overlay-lock-pressed}'
  color-swatch:
    rounded: '{rounded.swatch}'
    size: 20px
  quiet-button:
    backgroundColor: '{colors.action-surface}'
    textColor: '{colors.action-text}'
    typography: '{typography.action}'
    rounded: '{rounded.action}'
    height: 38px
  quiet-button-hover:
    backgroundColor: '{colors.toolbar-hover}'
  quiet-button-pressed:
    backgroundColor: '{colors.toolbar-pressed}'
  lyric-current-window:
    textColor: '{colors.window-active}'
    typography: '{typography.window-default}'
  settings-tab:
    backgroundColor: '{colors.tab-track}'
    textColor: '{colors.tab-text}'
    rounded: '{rounded.tab}'
    height: 38px
    typography: '{typography.action}'
  settings-tab-selected:
    backgroundColor: '{colors.tab-selected}'
    textColor: '{colors.window-active}'
  basic-field-pressed:
    backgroundColor: '{colors.basic-pressed}'
    textColor: '{colors.control-text}'
  basic-option-highlighted:
    backgroundColor: '{colors.basic-option-highlight}'
    textColor: '{colors.basic-highlighted-text}'
  basic-option-pressed:
    backgroundColor: '{colors.basic-option-pressed}'
    textColor: '{colors.basic-highlighted-text}'
  icon-button:
    backgroundColor: transparent
    textColor: '{colors.action-text}'
    rounded: '{rounded.action}'
    width: 40px
    height: 44px
    padding: 10px
  icon-button-emphasized:
    width: 48px
    height: 44px
  icon-button-active:
    backgroundColor: '{colors.icon-active}'
---

# Design System: Lyric Linux

## Overview

**Creative North Star: "Lyrics in the Cover's Atmosphere"**

Large artwork and left-aligned lyrics sit in a diffuse field drawn from the cover. The current phrase leads in white bold type for new window profiles; translations stay smaller, and surrounding phrases recede. The user-pinned Apple Music reference defines the composition. Player selection lives in General settings, leaving the reading area open; icon actions and optional centered transport occupy the lower edge.

The window and desktop overlay share the song and timeline, with independent appearance preferences. Existing saved sizes, colors and installed-font choices remain authoritative. The explicit immersive preset adopts the reference typography without replacing the selected family or translation visibility. Main, search and settings use scoped Qt Quick Basic controls and shared quiet action treatments; Qt continues to own input and accessibility semantics. Playback commands control the selected external player, with observed state and capability-aware availability.

**Key Characteristics:**

- Large cover and generous lyric column, adapting to a compact song header.
- Artwork supplies the atmosphere; controls use restrained dark surfaces.
- New window profiles use white bold lyrics; saved styles and desktop defaults remain independent.
- Named controls, visible focus and scrolling preserve compact usability.

This record is extracted from `qml/Main.qml`, `qml/IconButton.qml`, `qml/QuietButton.qml`,
`qml/PlayerPicker.qml`, `qml/ToolbarToggle.qml`, `qml/WindowLyricRow.qml`,
`qml/ArtworkAtmosphere.qml`, `qml/LyricEdgeFade.qml`, `qml/LyricsSettings.qml`,
`qml/AppearanceSettings.qml`, the desktop row/surface components, and
`src/app/lyricstyle.cpp` / `src/app/artworkpalette.cpp`. Sizes are Qt logical
pixels. Sidecar HTML is a portable specimen of these native controls, not a web
implementation or a substitute for native screenshot verification.

## Colors

### Primary

- **Window active:** new-profile and reset window emphasis, also used by the explicit immersive preset.
- **Lyric active:** the preserved desktop default; each view can choose its own color.
- **Control highlight / focus:** coral native selection and pale rose keyboard borders; neither rewrites lyric colors.

### Neutral

- **Window base / panel / preview:** dark application fallback, search/settings surfaces and preview wells.
- **Main input / control button / settings button:** scoped Basic palette roles.
- **Settings indicator:** shared Main/settings `palette.dark` value for visible Basic combo-box and spin-box indicators on dark buttons.
- **Basic pressed / option highlight / option pressed / highlighted text:** explicit `palette.mid`, `palette.light`, `palette.midlight` and `palette.highlightedText` roles keep native pressed and selected states readable.
- **Control text / secondary text / settings help / placeholder:** foreground hierarchy for labels, metadata and explanations.
- **Icon disabled / active:** subdued unavailable glyphs and the selected search action; icon foreground uses the action-text tone.
- **Action surface / hover / pressed:** restrained white-alpha state fills; frontmatter RGBA translates QML's alpha-first hex values.
- **Tab track / selected / hover:** segmented settings navigation, with white selected text.
- **Picker popup / highlight / selected:** readable player options, distinct keyboard highlight and selection.
- **Lyric inactive / translation:** editable context and translation colors. Opacity supplies reading hierarchy.
- **Notice:** synchronization, missing-font and overlay information requiring attention.
- **Toolbar track off / disabled / thumb on:** display/lock state; enabled checked tracks are white.
- **Lyric outline / shadow / overlay chrome:** preserved desktop separation, boundary and lock-button states.

**The Atmosphere Rule.** Artwork colors change the reading background, not the user's saved lyric colors or the neutral control palette.

The extractor downsamples the cover to at most 48 by 48 pixels and selects a saturation-weighted dominant hue. A sufficiently separated actual cover hue supplies the secondary region when present; otherwise it reuses the dominant hue. The primary uses HSV value 0.23 and saturation clamped to 0.18–0.5; the secondary uses value 0.12 and saturation 0.12–0.5. Null or unusable artwork returns the fixed fallback pair. Sidecar tonal ramps are generated swatch illustrations, not additional application colors.

## Typography

Controls use the application's system font. Lyrics use the selected installed
family, falling back to `QGuiApplication::font().family()` when empty or missing;
the requested missing name remains saved. No proprietary display font is bundled.

New window profiles and window reset use the `window-default` and `window-active`
tokens. Desktop retains `lyric-default` and `lyric-active`. Migration preserves
existing per-view and valid legacy values; opening the window never applies the
preset. The explicit preset changes only window size, weight and colors, keeping
family and translation visibility. Reset restores defaults for only its own view.

Window originals wrap at line height 1.20. Translation uses
`max(12, round(lyricSize * 0.62))`, normal weight and line height 1.25. At the new
38px default this is 24px. Desktop translation remains `max(12, lyricSize - 8)`
with the selected original weight. Supported lyric size is 12–72 and weight 100–900.

Current or manually browsed originals have full opacity; adjacent context uses
0.57 and distant context 0.34. Translation multiplies this by 0.88 for current or
browsed rows and 0.8 for context. Metrics remain stable during emphasis changes.
Untimed lyrics wrap at line height 1.3. Desktop rows retain one physical line,
outline, clipping and horizontal reveal at the selected font size.

**The Independent Type Rule.** Apply font, weight, colors and translation visibility to the named view; a reset restores only that view's appearance.

## Layout

Main opens at 1120×760, with a 640×400 minimum. Wide mode requires width≥880 and
height≥520. Centered content is bounded to 1120px; horizontal outer insets are 48px
wide or 16px compact. Vertical insets are 20px top/18px bottom wide,8px compact.
The empty player header is removed. The lower dock groups desktop display/lock
at the left and search/settings icons at the right, with transport centered and
status below. At widths≥880, its three transport buttons share a44px dock. Below
880, visible transport occupies a separate centered row above the44px action row,
with8px separation:96px total. Disabling transport in settings removes that
extra52px compact space immediately; automatic fading reserves its geometry.
Wide controls continue to share the existing dock. The source/status footer is
one20px-high, non-wrapping line through song and capability changes. Combine
secondary hints inline, normalize embedded newlines, elide overflow and expose
the complete message on hover.

In wide mode, song-column width is `min(400, readingBody.width * 0.38)`. The cover
square is bounded by both that width and
`max(0, readingBody.height - songMetadata.height - 22)`, preventing long titles
from reaching lower controls at 880×520. Cover and metadata are centered vertically
as one group, separated by 22px. The lyric-column gap is
`max(64, readingBody.width * 0.085)`. Compact mode uses a 60px cover in a 64px song
header and starts full-width lyrics at 76px.

Main timed-row spacing is `max(30, lyricSize * 0.9)`; original/translation spacing
is `max(8, lyricSize * 0.24)`. Following targets 36% of viewport height, adjusted
for tall rows with 56/32px wide/compact edge insets. Top/bottom scroll margins are
36%/55%. Manual browsing suspends following, restores full context opacity and
exposes the follow action. Width/style changes recenter only while following.

Settings are bounded to 620×660 and inset at least 16px from the window edges.
The title, three-tab strip and Close footer surround vertically scrolling content.
Dialog padding is 24px, appearance form row/column gaps are 16px, and a 12px gutter
protects controls from the scrollbar. Scrollbars appear as needed. Window preview
insets are 24px; its inter-row gap remains `max(28, lyricSize * 0.95)`. Desktop
preview keeps actual font/effect dimensions; at dialog height<480 only outer
breathing room decreases. Font or shadow pixels are never scaled to fit.

The nonmodal correction drawer has no dimming, is at most 480px wide and leaves
at least 24px of window width. Its 28px content inset and 12px scrollbar gutter
protect the query controls, wrapping results and synchronization section. Results
have 16px semibold titles,13px artists and 12px album/source/duration metadata.
Search, local import, rematch, offset and binding reset remain reachable by scroll.

The desktop surface starts at 700px wide; height follows row metrics and effect
padding plus `max(0, 36 - effectPadding)` top clearance for the lock control.
That clearance is always reserved, so hover never moves glyphs or resizes it.

## Elevation & Depth

Four broad cover-color regions blend on a 192×144 Canvas enlarged to the window.
The regions lighten the primary by 3.0/2.7 and secondary by 3.8/3.1, with 0.9 center
alpha and a translucent dark wash. Only color changes repaint; no idle movement
or extra artwork download is introduced. Main lyric rows have no desktop shadow.

The accelerated viewport mask fades 48px wide or 24px compact at each vertical
edge, capped at 22% of viewport height. It uses `maskThresholdMin: 0.5`,
`maskSpreadAtMin: 1` and no auto-padding. Software rendering keeps the readable
unfaded source. Controls remain outside the mask.

The shadow defaults to black, opacity 0.65, normalized blur 0.35 and offset (0, 2). Blur uses `blurMax: 32`; normalized blur is not a CSS pixel radius. The supported blur/opacity range is 0–1 and offsets are bounded to ±24. The lyric surface reserves 60 pixels on every side with shadow enabled, 12 otherwise. It clips rows before applying one effect output, avoiding duplicated glyph rendering.

**The Faithful Preview Rule.** Preview the same font pixels, outline and shadow parameters as the affected view; let settings scroll instead of shrinking the sample.

Artwork colors blend over 650 milliseconds with OutCubic easing. Main has one 420-millisecond OutCubic follow animation; Qt highlight following is disabled. Context opacity settles over 220 milliseconds without changing row geometry. Adjacent desktop original-line handoffs use 220 milliseconds of OutCubic movement, opacity and color interpolation. Seeks, mode/style changes and interrupted or nonadjacent transitions snap to current state rather than queueing stale animation. Desktop overflow makes one source-time reveal with bounded head and tail holds, prioritizing complete display over a fixed scroll speed. Short rows stay still; pause freezes, seeks adopt the current phase, and retained blank rows hold the tail. Smooth interpolation only approaches the latest shared-clock sample, never advances it; terminal samples snap immediately. Intervals shorter than the 220-millisecond handoff snap rows to preserve reveal time.

## Shapes

Quiet actions use 8px corners, settings tabs 7px inside a 9px track, preview wells 10px
and dialogs 12px. The settings player selector and desktop quick toggles retain 6px corners.
Actual artwork is rounded through a native mask at 12px wide or 6px compact;
software rendering preserves the ordinary square image. The placeholder follows
the frame radius. Swatches retain 4px corners and a contrasting fine border.

Main, search and settings scope Qt Quick Basic controls locally. Custom backgrounds
cover action buttons, player selection, toggles and settings tabs; native text-field,
spin-box, checkbox and combo-box input semantics remain. Overlay boundary and
lock button retain their independent 5px radius and native input behavior.

## Components

### Quiet actions and fields

`QuietButton` supplies the shared search, import, rematch, follow, preset, reset,
settings and Close treatment:38px preferred height,13px text,14px horizontal
padding and minimum 60px width. Hover/press increase the white-alpha fill; focus
has a 2px pale rose border. Disabled text is visibly subdued. Basic fields inherit
the local dark input/selection palette. Main and settings explicitly assign its
indicator, pressed, highlighted and highlighted-text roles. Basic ComboBox pressed
fields and SpinBox pressed arrows use `palette.mid`; highlighted ItemDelegate
rows use `palette.light`, pressed rows use `palette.midlight`, and their selected
labels use `palette.highlightedText`. These state roles avoid inheriting a light
pressed surface behind white text. Color actions add a 20px swatch at x=12
and 42px left padding; dialog drafts commit only on acceptance.

### Icon actions and playback controls

`IconButton` is a native Basic Button with bundled SVG assets,40×44px default
size,10px padding and20px icons. The central play/pause action is48px wide with
a26px icon. Buttons retain Chinese accessible names,650ms hover hints, keyboard
activation, hover/pressed fills and a2px focus border. Search shows an active
fill while its correction drawer is open; the settings gear opens General.

Previous, play/pause and next stay centered. The middle icon reflects observed
Playing state, never a click or method acknowledgement. Each action requires the
selected player's corresponding advertised capability and CanControl. Pending
commands disable duplicates; missing/unsupported players show disabled controls
with explanatory descriptions/hints. Failures appear in the status area. The
General “显示播放控制” preference defaults on and persists. Enabled transport
automatically fades out when idle and appears as the pointer approaches the
bottom-center controls. A centered proximity region is at most360px wide and
144px high, starting72px above the buttons; opacity uses180ms OutCubic easing.
Keyboard focus and pressing a button keep it revealed;
invisible buttons remain keyboard-reachable. Pointer proximity only changes
opacity, preserving lyric geometry, and does not intercept lyric gestures.
Disabling the preference removes the controls entirely. Neither operation
changes playback or lyric synchronization.

### Player selector and desktop quick toggles

The player selector fills the General settings content width with36px height
and13px text. A12×8 stroked Canvas chevron identifies the popup. It opens4px
below the control, with4px padding and40px rows. Height is capped to
`max(80, settingsHeight - 180)`, preserving a bounded scrollable list in compact
settings. Keyboard highlighting scrolls immediately; long player
names elide visually while accessible names preserve the full literal value.

Desktop display and lock buttons have 38px preferred height and 12px labels beside
a 30×18 track and 12px thumb. Checked tracks are white; thumb positions update
immediately. Their 2px focus border, delayed tooltips and accessible descriptions
report state or capability. Both bind directly to the same saved properties as
settings. Main can unlock even while desktop lyrics are hidden.

### Settings navigation and previews

The three Basic tabs identify window, desktop and general scope. General starts
with automatic/manual player selection and the playback-control visibility
switch, followed by existing storage controls. Tabs are 38px
high, use 13px labels and semibold selection; backgrounds distinguish selected,
hovered and keyboard-focused states. Close remains outside the scrolling content.
The explicit immersive preset is labelled “应用沉浸阅读预设”. Preview and reset
apply only to the selected view.

Window preview uses `WindowLyricRow` with the real selected font, wrapping and
subordinate translation. Desktop preview uses `LyricSurface` and `DesktopLyricRow`
with outline/shadow and reveal fixed at the head. Shadow sliders show local drafts
and persist on commit; rejecting a color leaves saved values unchanged.

### Desktop lyric surface

Single-line, current-plus-next and original-plus-translation modes share the timeline. Current-plus-next uses equal row heights with an 8-pixel gap; translation can use its smaller metrics. When translation is unavailable or hidden, the original-plus-translation mode falls back to original rows. Transparent effect padding protects shadow bounds. `DesktopLyricRow` clips before the shared shadow effect, keeps a one-pixel horizontal outline inset, and maps reveal progress to its own measured overflow distance. Current and translation share a reveal phase; next-original previews remain at the head until they become current. Overflow neither shrinks the selected font nor adds physical rows.

The unlocked overlay shows its thin boundary and top-right vector lock only on hover or during drag. The lock has a 32-pixel target, an 18-pixel icon, a 2-pixel top inset and a 4-pixel right inset; its normal, hover and pressed colors use the scoped tokens. Its accessible name and delayed tooltip identify “锁定桌面歌词”. Clicking requests native pointer pass-through and hides the editing controls; the overlay takes no keyboard focus. Main remains the recovery path for unlocking and positioning.

Original pairs skip empty groups. During a timed blank between nonempty originals A and B, both remain visible; A changes to the desktop inactive color only after entering the blank when B's source start minus A's source start is at least 8 seconds. B remains inactive until its actual start. Retention requires both neighbors and preserves their source identity through consecutive blank groups. Raw timing, translations and seek targets remain unchanged.

### Correction drawer and empty states

A query row leads to rematch/import, status and selectable results; a divider
separates the synchronization/binding section. Results wrap literal title, artist,
album and source and retain duration at the trailing edge. Hover and keyboard
focus share a restrained surface; focus also gets a visible border. Accessible
names include all candidate metadata.

The empty window invites playback when no song exists. When a song exists but
lyrics are absent, “暂无歌词” accompanies the real backend status and search
action; loading, instrumental and errors are not promised future lyrics. Missing
artwork has a labelled neutral fallback. Routine successful source status stays
quiet; synchronization and seek errors remain visible.

## Do's and Don'ts

### Do:

- **Do** derive atmosphere from artwork while retaining the dark fallback.
- **Do** keep window and desktop appearance, previews and resets independent.
- **Do** preserve saved appearance and offer the immersive preset explicitly to existing profiles.
- **Do** preserve native keyboard, accessible names, checked bindings and input semantics.
- **Do** use real lyric font and shadow pixels in compact previews and allow scrolling.
- **Do** render lyric and song content as plain text and preserve Chinese and Latin readability.

### Don't:

- **Don't** apply desktop shadows to Main's lyric rows.
- **Don't** replace user-selected lyric colors with artwork-derived colors.
- **Don't** hide desktop recovery or the settings Close action below scrolling content.
- **Don't** enable unadvertised playback actions, invent observed player state, or bundle Apple fonts and reference artwork.
- **Don't** treat synthesized tonal ramps or browser specimens as shipped Qt tokens.
