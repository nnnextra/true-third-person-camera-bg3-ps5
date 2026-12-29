# TTPC Compact ShellUI Overlay — Specification v1.0

Status: design + reference implementation (`shellui_overlay/`), targeting PS5 fw 14.42 ShellUI environments
(nexHEN 1.50 / OnionHEN `v1.0.0-beta3-fw14.42` fork; Prospero-Menu `menu.json`/overlay-folder model as template).

## 0. Goals & non-goals

**Goals**
- Eyes-on-screen live tuning of the True Third-Person Camera settings while the game keeps rendering.
- Compact, non-obscuring: one active row at a time, bottom-centre, semi-transparent, fades to a tiny hint.
- Controller-only interaction; the game receives no input while the overlay is open and gets the controller back
  immediately on close.
- Data model is plain JSON on `/data/ttpc/`: edits `settings.json` with the PC mod's MCM key names, applies presets
  by copying their fields. No plugin IPC, no callbacks, no game memory access.

**Non-goals**
- No in-game ImGui/AGC renderer, no generic mod-menu SDK.
- No use of game `.text` or game hooks (retail 14.42 is execute-only).
- Not for online play; offline single-player only.

## 1. Host assumptions & safety

| Requirement | Behaviour if missing |
|---|---|
| ShellUI PUI/Mono runtime (`Sce.PlayStation.PUI.dll`, `Sce.Vsh.ShellUI.AppSystem.dll`, Mono symbols) | **Fail closed**: no UI, no input capture, log to `/data/ttpc/overlay.log`, retry attach only while the Game scene exists |
| Game container scene (`LayerManager.FindContainerSceneByPath("Game")`) + `RootWidget` | Stay hidden; attach when the scene appears; detach cleanly when it disappears (game closed / ShellUI rebuild) |
| Pad capture (host HEN pad hook / bridge, e.g. nexHEN/OnionHEN overlay hook, or Prospero-Menu-style pad lease) | **Fail closed**: do not open the overlay; never swallow input without a verified capture lease |
| Controller poll (`scePadReadState` on handle 0 / host bridge) | Same — overlay stays closed |
| ShellUI restart | Process dies with ShellUI or exits; on start verify attach once more; never write to game memory or `/data/ttpc/config.txt` |

Hard rules for the payload thread:
1. Never block the ShellUI UI thread: all work runs on the payload worker thread attached to Mono; per-frame work
   is O(rows) property writes only (no I/O while navigating; file I/O happens only on edit/preset apply, atomic).
2. PUI widget access happens only on the attached worker thread (mono_thread_attach), never from a signal/lock path.
3. Every PUI call is guarded by null checks on classes/methods; a failed attach disables the overlay until the next
   scene change.
4. Writes to `/data/ttpc/settings.json` are atomic: write `settings.json.tmp`, `fsync`, `rename`; then write
   `active_preset.txt` = `default` (label reset); the plugin polls mtimes every 30 frames (~0.5 s) and hot-reloads.
5. Never write `/data/ttpc/config.txt`, `/data/ttpc/state.json`, `/data/ttpc/client_state.json` or the game/profile.

## 2. Visual design

### 2.1 Logical coordinate space
PUI `Game` scene coordinates are 1920×1080 logical units and scale automatically to 4K/HDR. The renderer reads
`RootWidget.Width`/`Height` at attach (fallback 1920×1080) and computes `s = Height / 1080.0f`. Every metric below
is multiplied by `s`. HDR is handled by PUI colour management (SDR sRGB values passed, no manual tonemap).

### 2.2 Open state — compact strip (bottom-centre)
At 1080p (multiply by `s` for other sizes):

| Element | Geometry (px @1080p) | Colour / style |
|---|---|---|
| Strip panel | `W=560`, `H=64`, `x=(screenW-560)/2`, `y=screenH-64-64` (64 px inset above bottom) | Background `#000000` alpha 0.55, `BackgroundStyle=1`, `BackgroundVisibility=true`, corner radius 16 (if PUI supports, else square) |
| Active row name label | `x=24`, `y=0`, `w=300`, `h=64`, left-aligned, vertically centred | UIFont 28 px, Bold (style 1, weight 700), colour `#FFFFFF` @ 0.95, text shadow on |
| Value label | `x=320`, `y=0`, `w=150`, `h=64`, centre-aligned | UIFont 28 px, Regular/Bold, colour `#FFFFFF` @ 1.0 |
| Left chevron label `‹` | `x=288`, `y=0`, `w=28`, `h=64`, centre | UIFont 30 px, colour `#4DA3FF` (accent) when adjustable, `#FFFFFF` @ 0.25 when at min/inactive |
| Right chevron label `›` | `x=472`, `y=0`, `w=28`, `h=64`, centre | same |
| Slider progress bar (numeric rows only) | Panel `x=24`, `y=56`, `w=512`, `h=4` background `#FFFFFF` @ 0.18; fill panel same y, `w=512*fraction`, `h=4`, colour `#4DA3FF` @ 0.90 | hidden for toggle/preset rows |
| Hint/sub-line (transient) | Label `x=24`, `y=64+8`, `w=560`, `h=24`, centred, UIFont 18 px | hidden unless a toast is active ("Preset: Hellblade applied", "Saved", "Blocked: pad capture unavailable") |

Row text rules:
- `float`: label = row label; value = `snprintf(format, value)` (e.g. `2.50`, `40.0°`); chevrons bright when the value
  can move in that direction, dim at min/max.
- `int`: integer format.
- `toggle`: value = `ON` / `OFF`; chevrons dim (Left/Right or Cross toggles).
- `preset`: label = `Preset`; value = display name truncated to 22 chars (e.g. `Relysia Default`); Left/Right cycles.

Opacity ladder (panel / text):
- open & active: 0.55 / 0.95.
- idle ≥ `idle_fade_ms` (4000 ms default): cross-fade over `fade_ms` (300 ms) to the hint state.
- hint state: small pill `W=220`, `H=32`, `x=(screenW-220)/2`, `y=screenH-32-48`, background alpha 0.35, one label
  `L3+R3 camera` UIFont 18 px @ 0.70. Any wake input restores the full strip in 120 ms and resets the idle timer.
- closed: all widgets invisible (`Width=0`/`Height=0`/offscreen `-4096`, `Opacity=0`).

### 2.3 Page / list model
One flat, ordered list of rows from `rows.json` (v1 has a single page; grouping is expressed by row order and an
optional `section` string shown for 1.2 s in the hint line when crossing a section boundary, e.g. `CLOSE CAMERA`).
Only the active row is drawn. Up/Down wraps at the ends.

## 3. States, timing, controller map

### 3.1 State machine
```
            hold L3+R3 >= 600 ms (capture lease acquired, latch until release)
 CLOSED  ───────────────────────────────────────────────────────────────►  OPEN_FULL
   ▲                                                                          │  │
   │ Circle at root / hold L3+R3 >= 600 ms / capture lost                     │  │ idle >= 4000 ms
   └──────────────────────────────────────────────────────────────────────────┘  ▼
                                                                           OPEN_HINT
                     any D-pad / Cross / Circle  ──► OPEN_FULL (wake; Circle still closes)
```
- `CLOSED`: widgets hidden; overlay does not read/capture the pad.
- `OPEN_FULL`: strip visible; navigation active; `idle_timer` resets on every accepted press.
- `OPEN_HINT`: hint pill visible; input still captured; a D-pad/Cross press wakes to `OPEN_FULL` and is processed in
  that same frame; the L3+R3 hold-close and Circle-close remain active.
- Latch rule: the L3+R3 combo must be released after opening before other buttons count (and the closing hold must
  start from a released state). While captured, the game receives a neutral pad (buttons 0, sticks 128, triggers 0)
  until the overlay closes; on close, all buttons still held are masked from the game until released.

### 3.2 Timing defaults (`rows.json` → `timing`, milliseconds)

| Key | Default | Meaning |
|---|---|---|
| `combo_hold_ms` | 600 | L3+R3 hold time to open/close |
| `idle_fade_ms` | 4000 | Open-full → hint after this idle time |
| `fade_ms` | 300 | Cross-fade duration (hint) |
| `repeat_delay_ms` | 450 | D-pad repeat delay after first press |
| `repeat_every_ms` | 90 | D-pad repeat interval |
| `close_after_idle_ms` | 0 | 0 = never auto-close; else closes after this much idle time (hint included) |
| `wake_fade_ms` | 120 | Hint → full strip fade |

### 3.3 Controller map (while open; game neutral)

| Input | Action |
|---|---|
| Hold **L3+R3** ≥ 600 ms | Open (from closed) / close (from open or hint) |
| **D-pad Up / Down** (Left stick Y optional, deadzone 0.5) | Previous / next row, wraps; hold repeats |
| **D-pad Left** | Numeric: −step (clamp min); toggle: OFF; preset: previous preset & apply; hold repeats |
| **D-pad Right** | Numeric: +step (clamp max); toggle: ON; preset: next preset & apply; hold repeats |
| **Cross** | Toggle rows: flip; Preset row or any row: cycle to next preset and apply immediately (toast `Preset: <name>`) |
| **Circle** | Close overlay (back at root; in v1 no sub-pages) |
| **L3+R3 / PS / rest mode** | Capture lease must be dropped immediately on overlay exit, game close, ShellUI restart; never hold across focus loss |

## 4. Declarative row schema

File: `/data/ttpc/overlay/rows.json` (optional; compiled-in defaults identical). Loaded at start and on mtime change
when the overlay is closed. Validation is fail-closed per row: an invalid row is skipped and logged.

```json
{
  "version": 1,
  "module": "TrueThirdPersonCamera",
  "title": "True Third-Person Camera",
  "settings_path": "/data/ttpc/settings.json",
  "active_preset_path": "/data/ttpc/active_preset.txt",
  "presets_dir": "/data/ttpc/presets",
  "combo": { "hold_ms": 600 },
  "timing": { "idle_fade_ms": 4000, "fade_ms": 300, "repeat_delay_ms": 450, "repeat_every_ms": 90, "close_after_idle_ms": 0, "wake_fade_ms": 120 },
  "layout": { "anchor": "bottom-center", "bottom_inset_px": 64, "strip_width_px": 560, "strip_height_px": 64, "font_px": 28, "hint_font_px": 18, "panel_alpha": 0.55, "hint_alpha": 0.35 },
  "rows": [
    { "id": "close_zoom", "section": "Close camera", "type": "float", "key": "ZoomToggleCloseValue",
      "label": "Close Zoom", "min": 0.5, "max": 10.0, "step": 0.05, "format": "%.2f", "default": 2.5 },
    { "id": "invert_pitch", "section": "Global", "type": "toggle", "key": "InvertPitch",
      "label": "Invert Pitch", "default": false },
    { "id": "preset", "section": "Presets", "type": "preset", "label": "Preset", "default": "relysia_default" }
  ]
}
```

Row fields:

| Field | Types | Meaning |
|---|---|---|
| `id` | all | unique string key for logs/tests |
| `section` | all | optional grouping label flashed in the sub-line when crossing into the row's section |
| `type` | all | `float`, `int`, `toggle`, `preset` |
| `key` | float/int/toggle | exact MCM key written into `settings.json` (see §6) |
| `label` | all | display name (≤ 24 chars) |
| `min`/`max`/`step` | float/int | MCM slider limits (from `MCM_blueprint.json`), value clamped and snapped to `min + k*step` |
| `format` | float/int | printf format for the value label |
| `default` | all | fallback if the key is absent from `settings.json`; for preset, default display name |

Built-in preset row (`type: "preset"`): reads `presets_dir/*.json` (the 8 PC built-in presets shipped in
`/data/ttpc/presets/`, plus any custom ones with the same schema `{ "name": "...", "preset": { 16 MCM keys } }`),
sorted: `relysia_default` first, then case-insensitive display name. The current selection comes from
`active_preset.txt` if it names a known preset, else from the last applied preset saved in `/data/ttpc/overlay_state.json`.

### 4.1 Default row set (29 MCM settings, order)

1. Close camera: `ZoomToggleCloseValue` (Normal Zoom, 0.5–10, 0.05, 2.50)
2. `ZoomToggleCloseFOV` (Normal FOV, 20–90, 1.0, 40)
3. `ZoomToggleCloseHorizontalOffset` (Horizontal Offset, 0–2, 0.01, 0.50)
4. `ZoomToggleCloseVerticalOffset` (Vertical Offset, 0–2, 0.01, 0.74)
5. `ZoomToggleCrouchVerticalOffset` (Crouch Vertical Offset, −0.5–0.5, 0.01, −0.20)
6. `ZoomToggleRunningFOVIncrease` (Running FOV, −20–30, 0.5, 5.0)
7. `ZoomToggleRunningZoomIncrease` (Running Zoom, −5–5, 0.05, −0.10)
8. `ZoomToggleRunningHorizontalOffsetIncrease` (Running Horiz Offset, −2–2, 0.01, 0)
9. `ZoomToggleRunningVerticalOffsetIncrease` (Running Vert Offset, −2–2, 0.01, 0)
10. `ZoomToggleCastMinZoom` (Cast Zoom, 1–10, 0.05, 5.0)
11. Combat: `ZoomToggleSelectorCloseValue` (Combat Zoom, 2–10, 0.05, 2.90)
12. `ZoomToggleCombatFOV` (Combat FOV, 20–90, 1.0, 40)
13. `ZoomToggleCombatActionZoom` (Aiming Zoom, 1–10, 0.05, 5.0)
14. `ZoomToggleCombatActionFOV` (Aiming FOV, 20–90, 1.0, 50)
15. Far camera: `ZoomToggleFarValue` (Far Zoom, 5–30, 0.5, 10)
16. `ZoomToggleFarFOV` (Far FOV, 20–90, 1.0, 55)
17. `VanillaFarCamera` (Vanilla Far Camera, toggle, off)
18. `UnlockedPitchLimitClipping` (Prevent Floor Clip, toggle, on; stored only — PS5 floor query pending)
19. General: `InvertPitch` (Invert Pitch, toggle, off)
20. `ZoomToggleImmersiveMode` (Immersive Mode, toggle, on)
21. `ZoomToggleCharacterSwitchTransitionDuration` (Switch Glide, 0–5, 0.1, 0.7)
22. Controller: `ControllerCameraRotationMult` (Look Sensitivity, 0.1–5, 0.1, 2.0)
23. `ControllerPitchMult` (Vertical Sensitivity, 0–2, 0.05, 0.50)
24. `ControllerZoomMult` (Zoom Sensitivity, 0–2, 0.05, 0.50)
25. Presets: `Preset` row (Left/Right cycles & applies, Cross next preset)

PC-only mouse/keyboard rows are omitted on PS5.

## 5. Settings and preset read/write flow

### 5.1 Files
| File | Owner | Purpose |
|---|---|---|
| `/data/ttpc/settings.json` | overlay (writes), plugin (reads, hot reload) | flat MCM-key JSON: `{ "ZoomToggleCloseValue": 2.5, ... }`; unknown keys preserved on write |
| `/data/ttpc/active_preset.txt` | overlay (writes `default` on manual edit; writes preset file name label optional), plugin (reads) | label / last preset; v0.53 plugin uses last-writer-wins mtime against settings.json |
| `/data/ttpc/presets/*.json` | read-only for overlay (shipped/PC presets) | `{ "name": "...", "preset": { 16 MCM keys } }` |
| `/data/ttpc/overlay/rows.json` | optional user override | declarative row list (§4) |
| `/data/ttpc/overlay_state.json` | overlay | last selected preset id, geometry-free prefs |
| `/data/ttpc/overlay.log` | overlay (worker thread) | attach/errors/edit/preset audit lines |

### 5.2 Read flow
1. Attach: load `rows.json` (or built-in rows). Parse `settings.json` into a key→value map (numbers/bools; preserve
   text formatting by re-emitting JSON with all keys). Missing keys → row `default`.
2. Each time the overlay opens: reload settings/presets if their mtimes changed (picks up web-UI or PC-side edits).
3. Values are snapped to `min + round((v-min)/step)*step` and formatted with `format` for display.

### 5.3 Edit flow (value row)
1. Input event adjusts the in-memory value (clamp min/max, snap step).
2. `settings.json` is rewritten atomically: existing JSON object order preserved; changed key updated; temp file +
   `fsync` + `rename`. If the file is missing/corrupt, back it up (`settings.json.bak-<ts>`) and start from defaults.
3. `active_preset.txt` is written as `default` (plain text, no newline) so the label no longer claims a preset.
4. `overlay_state.json` stores `last_preset` = empty. UI updates immediately from the in-memory value.
5. Plugin picks the change up on its next 0.5 s config poll (`config_files_changed` bit 2) and hot-reloads; typical
   latency < 0.6 s, no pause.

### 5.4 Preset apply flow
1. Overlay reads `/data/ttpc/presets/<id>.json` → `preset` object (16 MCM keys: 9 close-camera values, 5 combat/cast
   values, 2 far values).
2. Copies every present key into the `settings.json` map (atomically as §5.3 step 2).
3. Writes `active_preset.txt` = `<id>` (newer mtime → plugin shows the preset name; settings.json content equals the
   preset).
4. Updates `overlay_state.json` (`last_preset`), in-memory values, shows toast `Preset: <display name>`.
5. If the preset file is unreadable/invalid: no write, toast `Preset unreadable`.

### 5.5 Concurrency / corruption
- Single writer (overlay) + plugin reader with mtime polling; atomic rename means the plugin never observes a
  half-written file. If `settings.json` is corrupt, both sides back it up and continue with defaults.
- Overlay never touches `config.txt` (close_view, lock, triggers etc.) — those remain the plugin/web-UI channel.

## 6. Plugin-side contract (TTPC-PS5 v0.53+)
- Reads `settings.json` with MCM key names via `apply_mcm_json` (existing); new keys `ZoomToggleImmersiveMode` and
  `InvertPitch` etc. already supported.
- v0.53 `reload_all`: defaults ← `config.txt` ← `settings.json`, then active preset only if its file mtime is newer
  than `settings.json` (last-writer-wins). Overlay edits therefore always win immediately after a manual edit; a fallback-menu
  menu preset selection (writes `active_preset.txt`/preset mtime) wins until the next overlay edit.
- Reload latency: config/state poll every 30 UpdateCamera calls (~0.5 s @60 fps); overlay capture-lease poll every 8 calls (~133 ms).

## 7. Reference implementation layout (`ttpc-ps5/shellui_overlay/`)

| File | Role |
|---|---|
| `rows.json` | default declarative row set (§4.1); also consumed by the web UI MCM channel (`scripts/ttpc_settings_ui.py`) |
| `overlay_model.h/.cpp` | platform-neutral: row schema, settings/preset store (atomic JSON writes, file mtimes), navigation state machine, repeat/idle timing, formatting — host-testable |
| `pui_overlay.h/.cpp` | PUI/Mono widget layer: resolves PUI classes/properties, creates strip/hint widgets on the Game scene `RootWidget`, pushes text/opacity/visibility from the model each frame, scales from `RootWidget.Width/Height` |
| `main.cpp` | ShellUI payload worker thread: Mono attach, assembly discovery, attach/detach loop, pad polling + capture lease check, model tick, watchdog/fail-closed unload marker `/system_tmp/ttpc_overlay_ready` |
| `host_glue.h`, `host_glue_ps5.cpp` | PS5 host glue: libmonosgen-2.0 resolver (`kernel_dynlib_handle/dlsym`, 14 symbols, `mono_thread_attach`), libScePad pad read, file-based capture lease with the game plugin |
| `Makefile` | ps5-payload-sdk build (`bin/ttpc_overlay_payload.elf`) following the ps5-new-overlay / OnionHEN payload pattern |

Capture lease handshake (v0.60+): overlay creates `/data/ttpc/overlay_capture.txt` and waits up to 1000 ms for
`/data/ttpc/overlay_capture_ack.txt`; the game plugin (polling every 8 UpdateCamera calls (~133 ms)) neutralises the game pad
(`scePadReadState`/`scePadRead` hooks + internal input) while the request exists and creates the ack; overlay
deletes both on close. No ack within 1 s → fail closed. The plugin also masks still-held inputs after release until the pad is neutral (spec §3.1).

Reference implementation status: model host tests pass; the PUI/Mono payload now builds with the full strong host
glue (`bin/ttpc_overlay_payload.elf`, 689688 bytes, entry `_start` 0x1260, `ttpcov_host_*` + `kernel_dynlib_*`
symbols resolved) and is ready for a ShellUI host injector. It has not been injected on the console in this
session (ShellUI is a shared system process; test plan in §8).

## 8. Test plan on console (when a suitable ShellUI host is available)
1. Attach test over the home screen and over BG3 gameplay; verify widgets visible, bottom-centre at 1080p and 4K,
   not present in captures (expected: ShellUI layer is outside the game framebuffer).
2. Open/close via L3+R3 hold; verify game does not see the inputs while open (character does not move, camera does
   not turn, R2 wheel does not open), and input resumes immediately after close.
3. Edit Close Zoom / Horizontal Offset while the game runs: confirm the camera changes within ~0.6 s, no pause.
4. Apply each of the 8 presets; confirm `settings.json` fields, `active_preset.txt`, and camera framing match.
5. Idle 4 s → hint pill; wake with D-pad; Circle close; L3+R3 close; hold-repeat on D-pad; clamp at min/max.
6. Failure drills: kill ShellUI host overlay hook → overlay fails closed (no capture); corrupt `settings.json` →
   backup + defaults; game exit → widgets removed; ShellUI restart → process gone, no ghost widgets.
7. Long session (30+ min) with periodic open/edit/close: ShellUI stability, no log spam, no file handle leaks.
```
