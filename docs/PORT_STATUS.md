# TTPC-PS5 port status

Upstream: True Third-Person Camera v2.0 (`upstream-src`, commit 2e7e7c1, GPL-3.0-or-later, Relysia;
based on Native Camera Tweaks by Ershin). PS5 plugin: `ps5/ttpc/main.cpp` -> `dist/ttpc.elf`.

## v0.1 (implemented + verified live on P5A14002 v01.800.905, 2026-12-28 ~14:26)

Native ELF plugin `ttpc.elf` hooks:
- `0x38b22d0` UpdateCamera via C wrapper (pre -> trampoline(original) -> post)
- `0x38e1210` GetDefaultPitch via register-preserving asm stub + position-independent trampoline (spy)

Implemented from upstream:
- **Close-view framing** (`CloseViewFraming.cpp`): baseline capture/restore of exploration/combat/alt/b3
  CameraDefinitions (fovClose 0x84, fovFar 0x88, fovCloseAlt 0x8C, fovFarAlt 0x90, tacticalFov 0xD0,
  horiz 0x64, vert 0x68, min/max zooms, pitch-adjust speeds). While close view is ON: fovClose =
  close_fov (40) / combat_fov (35) when cameraModeFlags&1, horiz = close_horiz (0.50), vert = close_vert (0.74).
- **Zoom toggle**: OFF->ON sets desiredZoom/currentZoom_160 = close_zoom (2.5); ON->OFF sets far_zoom (10.0);
  re-applies close zoom when the game swaps camera object; sanity fallback if zoom outside ±500.
- **Position lock** (`CameraUpdateHook.cpp`): post-UpdateCamera One-Euro filter on desiredCameraRootPos
  (min cutoff 2.0, beta 0.4, d cutoff 1.0) written to cameraRootPos (+0x18), unkCameraRootPosA (+0x3C),
  unkCameraRootPosB (+0x48); horizontal/vertical pan deltas zeroed (+0x94/+0x98).
- **Settings** `/data/ttpc/config.txt` (key=value, reloaded ~1s):
  close_view, close_zoom, far_zoom, close_fov, combat_fov, close_horiz, close_vert, position_lock,
  one_euro_min_cutoff, one_euro_beta, one_euro_d_cutoff, log_period.
- **Logs** `/data/ttpc/ttpc.log` (+ klog `[ttpc]`): baseline, transitions, status every log_period calls.
- Crash diagnostics (raw ucontext hex dump -> `/data/ttpc/crash.log`).
- Core math shared with host tests via `core/camera_math.h` (now C-header-only compatible: no std:: headers).

### Live test evidence (`scripts/run_mod_test.py`, log `logs/mod_test2.out`)

```
baseline captured: exp fovClose=55.00 h=0.000 v=0.800 | combat fovClose=55.00 | alt fovClose=55.00 h=0.400 v=0.850
status #1800 close_view=0 active=0 lock=1 cam=0x21e9c2f40 flags=0x67303408 dz=10.00 z160=10.00 pitch164=31.72
config reloaded: close_view=1 ...
close-view ON (cam=0x21e9c2f40): zoom -> 2.50, fov 40.0/35.0, horiz=0.50 vert=0.74, lock=1 -> fovClose=40.00 h=0.50 v=0.74
status #2400 close_view=1 active=1 lock=1 cam=0x21e9c2f40 flags=0x67303408 dz=3.50 z160=2.50 pitch164=19.06 root=(42.11,18.49,-421.28)
close-view OFF ... restored fovClose=55.00 h=0.00 v=0.80, zoom -> 10.00
status #3000 close_view=0 active=0 ... dz=10.00 z160=10.00 pitch164=31.72
```
Screenshots (fetched+deleted, gallery back at 90 photos): `screenshots/mod_base.jpg` (vanilla far camera),
`mod_close.jpg` (over-the-shoulder close view: character large, lower pitch 19.06, FOV 40),
`mod_off.jpg` (restored vanilla framing). Game stayed alive throughout (PID 2461).

### Notes / known simplifications
- desiredZoom is clamped by the game to 3.50 (min zoom) while currentZoom_160=2.50 takes effect.
- No in-game button toggle yet: close_view is toggled via config file (virtual pad is player-4 guest,
  BG3 ignores it for gameplay camera/movement; Create->Cross->Circle screenshots used for visual checks).
- Not yet ported: input hooks (HandleCameraInput, HandleToggleInputMode, SetDefaultZoom, SDL mouse),
  pitch unlock/override (PitchControl.cpp / CameraPitchHook.cpp), zoom remap, Ctrl held, combat selector,
  crouch/height curve, wild shape/planar offsets, split-screen, presets/settings UI (MCM-equivalent).

## Next steps
1. In-game toggle + pitch override: extend 0x38e1210 stub to return an override pitch when enabled;
   add input hooks (HandleCameraInput/AfterUpdateCameraZoom) to toggle close view with a button combo (L3+? or R3).
2. Zoom remap + pitch unlock from PitchControl.cpp / CameraZoomHook.cpp.
3. Crouch/height curve from CloseViewFraming.cpp (needs CharacterStateProbes equivalents).
4. Settings/presets UI: web panel / JSON schema compatible with upstream MCM settings.

## v0.2 / v0.3 (2026-12-28 ~14:31-14:41): direct controller input via libScePad + button toggles

### libScePad from inside the injected plugin (no PSN, works in-game)
From the plugin we can call the game's own loaded `libScePad.sprx`:
```
uint32_t h; kernel_dynlib_handle(pid, "libScePad.sprx", &h) -> 0x81
kernel_dynlib_dlsym(pid, h, "scePadInit" / "scePadGetHandle" / "scePadReadState" / "scePadOpen" / "scePadClose")
scePadInit() -> 0
scePadGetHandle(user=0x1A5B96D7 foreground, type=0, idx=0) -> 56821504
scePadReadState(h, &ScePadData{buttons@0, lx,ly,rx,ry,l2,r2}) -> 0
```
Live button masks observed (ScePadData.buttons): Cross 0x4000, Square 0x8000, Triangle 0x1000, Circle 0x2000,
L1 0x400, L3 0x2, (0x80000000 seen from take_shot helper presses = ignore). Virtual pad (ps5upload) presses show up in
scePadReadState immediately, so the automation can drive the real input path.
(ELF loader note: nexHEN can only map ONE ELF plugin per process — a second plugin fails with
`pt_mmap: Device busy`; so test helpers must live inside ttpc.elf or a fresh process.)

### Button toggles (upstream HoldToggleInput.cpp: X/Square hold 0.25 s, Y/Triangle flip)
- pre_update polls pad_poll() every 2 UpdateCamera calls; hold timer via clock_gettime(CLOCK_MONOTONIC).
- `toggle_button` default 0x8000 (Square), hold `toggle_hold_ms` 250 -> toggles close_view (once per press,
  fire-once latch fixed after first test showed 5 toggles per 420 ms press).
- `flip_button` default 0x1000 (Triangle) -> toggles `g_flip_horiz`; close_horiz gets negated in
  apply_close_view_defs (upstream pd.horizontalOffsetFlipped).
- config reload now mtime-based (`stat` every 30 calls) so button toggles persist in memory until the file changes.

### Live test evidence (`scripts/run_mod_test.py`, log `logs/mod_test6.out`, PID 3054)
```
status #1500 close_view=0 ... dz=10.00 z160=10.00 pitch164=31.72 root=(41.77,18.61,-421.40)
press square -> button toggle: close_view -> 1 (buttons=0x8000)
   close-view ON (cam=0x20d65d440): zoom -> 2.50, fov 40.0/35.0, horiz=0.50 vert=0.74 -> fovClose=40.00 h=0.50 v=0.74
press triangle -> button flip: horizontal_offset_flipped -> 1 (buttons=0x1000)
press square -> button toggle: close_view -> 0 (buttons=0x8000)
   close-view OFF: restored fovClose=55.00 h=0.00 v=0.80, zoom -> 10.00
alive: True; photos in gallery: 90
```
Screenshots (clean, popups dismissed): `mod_base.jpg` vanilla -> `mod_close_btn.jpg` close over-the-shoulder
-> `mod_flip_btn.jpg` mirrored horizontal offset (character on the right, X:-41) -> `mod_off_btn.jpg` vanilla again.

### Popup automation note
Jupiter reload always shows "tampering" warning + 3 Adjustable Party Limit popups; script now waits 32 s after
Continue then presses Cross x6 with 2.4 s gaps (extra Cross in gameplay is harmless).

## v0.4 (2026-12-28 ~14:48): pitch control (upstream PitchControl.cpp)

- `38e1210` hook converted from asm spy stub to a **C wrapper** (`hook_pitch`): calls the vanilla function via
  the 36-byte position-independent trampoline, then applies upstream `CalculateCameraPitch` logic and returns
  the resulting pitch (UpdateCamera at 0x38b3c66 stores xmm0 into cameraObject->currentPitch_164).
- Exploration (flags & (kCombat|kTactical) == 0) is unlocked: player pitch in [-85, 85] (config pitch_min/max),
  initial 25 deg, right-stick Y -> controllerPitchDelta (deadzone 0.15, ControllerCameraRotationMult 2.0,
  * dt * cameraObject->rotationSpeed(+0xC0, live 90.0) * ControllerPitchMult 0.5), InterpTo transitions to
  close-view center pitch 8 deg (ON) / far-view overhead pitch 40 deg (OFF), speed 4.0, clamp blend back at 5.0.
  Combat/tactical: blends player pitch back to vanilla and returns vanilla.
- New config keys: pitch_unlock=1, invert_pitch=0, controller_cam_rot_mult=2.0, controller_pitch_mult=0.5,
  pitch_min_deg=-85, pitch_max_deg=85, pitch_center_deg=8, pitch_far_deg=40, pitch_transition_speed=4,
  pitch_deadzone=0.15.

### Live test (logs/mod_test7.out, PID 3172)
```
pitch #3600 vanilla=31.72 out=25.00 valid=1 target=0.0(has=0) ry=128 dt=0.0167 flags=0x67303408 mode13c=1
press square -> button toggle: close_view -> 1 (buttons=0x8000)
   close-view ON ... pitch -> 8.0 (from 25.00)
right stick down (y=0.9, 700 ms) -> pitch moved down to -84.79 (clamped at pitch_min_deg=-85; full stick is fast
   because rotationSpeed=90 -> ~78 deg/s at ControllerPitchMult 0.5; tune via controller_pitch_mult)
press triangle -> button flip: horizontal_offset_flipped -> 1 (buttons=0x1000)
press square -> button toggle: close_view -> 0 (buttons=0x8000)
pitch #8400 vanilla=31.75 out=39.24 valid=1 target=40.0(has=1)
alive: True; photos in gallery: 90
```
Screenshots: mod_base.jpg (vanilla far), mod_close_btn.jpg (close view + pitch 8 deg: over-the-shoulder, lower
horizontal look), mod_pitch_stick.jpg (pitch driven to -85 by right stick), mod_flip_btn.jpg (mirrored),
mod_off_btn.jpg (far view, pitch -> 40).

## 1:1 gap assessment (v0.4)
Done: close-view framing overrides + baseline restore; zoom toggle + far/close values; position lock One-Euro;
Square/Triangle hold toggles via libScePad; pitch unlock/control with right-stick input; config + logs.
Still missing for upstream v2.0 parity:
1. Input hooks we drive ourselves instead (libScePad makes this feasible): zoom in/out remap, L3 zoom gesture,
   controller zoom multiplier, swap zoom & pitch, SetDefaultZoom (keep zoom on zone change), toggle-input-mode skip.
2. Crouch/sneak vertical offset and character height ratio curve (needs character probes: GetCharacter/height).
3. Combat/tactical/action-mode logic: selector mode & action phase, FTB, ActionModeSuspend, combat FOV/zoom rules,
   selector pitch 40 / action pitch 8 transitions, cooldowns.
4. Character-switch glide (0.7 s), close-view transition timer 2 s, running speed ramp FOV/zoom/offset increases,
   spell-cast zoom.
5. Wild shape/beast push, elemental/planar offsets, unstable bounds.
6. Split-screen / second-player camera snapshots.
7. Settings/presets UI (MCM-compatible JSON/presets, persisted close-view state across sessions).

## v0.5 (2026-12-28 ~14:53): zoom lock + L2/R2 triggers -> pitch

- `zoom_lock=1`: while close view is ON, post-UpdateCamera re-asserts desiredZoom/currentZoom_160 at
  close_zoom (+ running zoom offset) every frame -> vanilla zoom input cannot move it (upstream zoom suppression).
- `trigger_pitch=1`: analog L2/R2 values from ScePadData (l2/r2 bytes) feed the same controllerPitchDelta
  path as the right stick: L2 -> +pitch, R2 -> -pitch (upstream HandleCameraInput: zoom-in -> -1, zoom-out -> +1),
  deadzone 0.05, combined controller pitch clamped to [-1,1].
- pitch log now fires whenever pitch changes by >= 1 deg (was every 1200 calls = 10 s).
- Live (logs/mod_test8.out): R2 500 ms -> pitch 8.0 -> -17.5 ... (down); L2 700 ms -> +1.5 deg/frame up to 26.0;
  right stick 0.35 -> 21 -> 6.3; status while close: dz=2.50 z160=2.50 always.

## v0.6 (2026-12-28 ~14:58): running speed ramp (CloseViewFraming.cpp)

- post_update measures speed of desiredCameraRootPos (dist / smoothed dt); rawRamp = RunningRampForSpeed(speed)
  (>2.6 m/s -> (speed-2.6)*10); targets FOV +5 / zoom -0.1 / horiz 0 / vert 0, InterpTo at speed 4.
- pre_update applies g_run_fov/g_run_zoom/g_run_horiz/g_run_vert to the close-view defs and zoom lock target.
- diagnostics: `debug_speed_mps` overrides measured speed to exercise the ramp while standing still.
- Live (logs/mod_test9.out): debug_speed_mps=10 -> status dz=2.40 z160=2.40 run=(fov 5.00 zoom -0.10);
  back to 0 -> dz=2.50 z160=2.50 run=0; screenshot mod_run.jpg (wider FOV while "running").

## v0.7 (2026-12-28 ~15:02): upstream MCM-schema settings.json + presets

- Loader chain: built-in defaults <- /data/ttpc/config.txt <- (active preset | /data/ttpc/settings.json).
  active preset: /data/ttpc/active_preset.txt contains a name -> /data/ttpc/presets/<name>.json
  ("default" or missing -> settings.json).
- apply_mcm_json parses upstream MCM keys: InvertPitch, ControllerCameraRotationMult, ControllerPitchMult,
  ZoomToggleCloseValue, ZoomToggleCloseFOV, ZoomToggleCloseHorizontalOffset, ZoomToggleCloseVerticalOffset,
  ZoomToggleCrouchVerticalOffset, ZoomToggleRunningFOVIncrease/Zoom/Horizontal/Vertical, ZoomToggleCombatFOV,
  ZoomToggleFarValue, ZoomToggleFarFOV, ZoomToggleSelectorCloseValue, ZoomToggleCastMinZoom,
  ZoomToggleCombatActionFOV/Zoom, ZoomToggleImmersiveMode, UnlockedPitchLimitClipping,
  ZoomToggleCharacterSwitchTransitionDuration (+ PitchUnlock extension).
- Reload watches mtimes of config.txt, settings.json, active_preset.txt and the active preset file (bitmask).
  config.txt changes apply close_view; preset/settings.json switches keep the runtime close_view state.
- Live (logs/mod_test11.out): preset wide_angle (zoom 4.2, fov 52, horiz 0.25, vert 0.55) ->
  `settings reloaded (preset wide_angle): close_view=1 close_zoom=4.20 fov=52.0 horiz=0.25 vert=0.55`, mod_preset_wide.jpg;
  preset default -> close_zoom=2.50 fov=40.0, mod_preset_default.jpg; game alive, gallery 90.

## v0.8 (2026-12-28 ~15:55): character probes work - height curve + crouch pipeline

Root cause of the earlier v0.8 crashes:
- probing during loading/menu (a1 map not the player map) -> crash at addr=0 -> gated to exploration gameplay
  (`g_active && mode13c==1 && n>120`, i.e. close view active in gameplay).
- the status vtable call used `vtbl[1](obj)`; PS5 status vtable is `[0]=?, [1]=void method, [2]=status-id getter`
  (`mov eax, imm; ret`), so calling vtbl[1] with one arg crashed at addr=0x31b. Fixed to `vtbl[2](obj)`.
- probe is opt-in: `char_probe=0` off (default), `1` = dry lookup log only, `2` = resolve + height, `3` = + sneak.
  Staged `charprobe:` log lines with per-category caps.

PS5 character lookup (verified live, PID 220, `logs/ttpc9.log`):
```
charprobe: a1=0x201411040 player=0x21ed22f00 pid=1 mgr=0x2013c5240 count=3 buckets=0x20115ca60 idx=1
           entry=0x2047d5570 key=1 handle=0x180000100000aad slot=0x201029420 reg=0x201533d00
charprobe: resolved ch=0x226777100 ch[0xB8]=0x22682b5a0 ch[0xD0]=0x230dae640
charprobe: cloth=0x230dae640 scaleY=1.0000 minY=-0.0853 maxY=1.9537 height=2.039
charprobe: sneak arr0 cap=4 sz=2 -> status arr0[0] vtbl=0xb4db2e0 fn2=0x5f02d30 id=5 (x2)
charprobe: sneak arr1 sz=0 ; arr2 buf=0x1a00000010 cap=0 sz=0
status #3300 close_view=1 active=1 ... dz=2.50 z160=2.50 pitch164=8.00 char=0x226777100 sneak=0
           rawH=2.04 trackH=2.04 ratio=0.992 crouch=0.00
```
= GetCharacter via player map + 0x1218ab0, clothVisual height 2.039 m -> RawHeightToRatio -> ApplyHeightRatioCurve
(0.992) -> closeVert = (close_vert + running + crouch) * height_ratio ; sneak status scan works without crash
(id 8 = SNEAKING per upstream; virtual pad R3 cannot toggle sneak in gameplay as guest pad is ignored).

Remaining from the character items: beast/wild-shape push + elemental/planar offsets (need flags from settings/tasks),
character-switch glide 0.7 s (needs controlled-character change detection).

## PS5Upload offline sign-in (np-fake-signin) fixed - 2026-12-28 ~15:40-15:50

The catalog np-fake-signin v1.4 ELF crashed on our 14.42 (payload.elf + coredump.elf). Rebuilt from upstream source
with our ps5-payload-sdk + logging: `ps5/npfake/` -> `dist/npfake.elf`. It runs clean:
- backup: `POST /api/profile/np/backup {slot:1}` -> created:true (undo: `/api/profile/np/restore`)
- writes /system_data/priv/home/1a5b96d7/np/auth.dat (1200) and /system_data/priv/home/1a5b96d7/config.dat (8192;
  note upstream path has NO `/np/` for config.dat on PS5!), sets registry keys
- after reboot: np/state dob 1983-04-12 (template), online_id Julien, login_flag 0x1006 -> 0x6, age 38; profile/info
  flags 4102 -> 6, activated true; readiness signed_in_slot=1, login_count=1, login_rc=0.
Gotcha: our earlier fswprobe test left garbage files in .../np/ (config.dat of 'A's, auth2.dat, testfile, test2.dat,
zzz_probe.dat) and the FTPSRV/helper listing seemed cached; the real config.dat lives at home/<uid>/config.dat, np/
only has auth.dat.
Remote Play session start still returns 403 80108b12 (rp_off) after reboot + enable(service,user) + power/pair;
registry diff around enable shows 0 changes (flags were already 1). Next thing to try: enable Remote Play from the
PS5 Settings UI now that the user shows signed in (or one more reboot after enabling).

## Remote Play live view + input (2026-12-28 ~15:53) - huge iteration speedup

- After the user enabled Settings -> System -> Remote Play on the console (now that offline sign-in makes the
  user show as signed in), `POST /api/ps5/rp/start {"host":...}` -> ok, session id, playing true (previously
  403 80108b12 rp_off). So the remaining step after np-fake-signin + reboot was enabling Remote Play in the
  console's own Settings UI.
- Installed the engine's ffmpeg (`POST /api/stream/tools/ffmpeg/install`) so `/api/ps5/rp/frame` decodes frames
  without an app page: up to 5 fps, NO gallery writes. Helpers in `scripts/ps5ctl.py`:
  `rp_session()`, `rp_frame(name)` -> screenshots/rp/<name>.jpeg, `rp_input(buttons, duration_ms, left/right/l2/r2)`
  -> POST /api/ps5/rp/input, `rp_release()`; CLI `ps5ctl.py rp-frame <name>`, `rp-input ...`, `rp-session`.
- RP input reaches BOTH the game (Jupiter moved forward with left stick, screenshots/rp/live4_moved.jpeg) and our
  plugin's `scePadReadState` poll: holding Square via RP input toggled close view in ttpc.log
  (`button toggle: close_view -> 0/1 (buttons=0x8000)`), L2/R2 via RP input pitch the camera through our
  trigger->pitch path (pitch logs l2=255 / r2=255).
- Real movement test: after moving with left stick, status showed root moving (42.11,18.48,-421.28) ->
  (40.49,19.07,-416.23) and the running ramp engaging live: `run=(fov 0.85 zoom -0.02)` (v0.6 verified with
  genuine motion, not just debug_speed_mps).
- Note: game 96/PID 220 sessions now have v0.8e (char_probe=3) working: char=0x226777100, sneak scan via vtbl[2]
  returns id=5 for the 2 present statuses, no crash; R3/L3/D-pad tests just opened the examine/cursor/radial UI
  (guest controller was ignored before; RP input drives the real controller).

## v0.9 (2026-12-28 ~16:05): persisted close-view state + L3-gated far-view zoom + combat/tactical gating

- Persisted state (`persist_close_view=1` default): on every close-view ON/OFF transition (button or config) writes
  `/data/ttpc/camera_state.txt` (`close_view=0|1`); at startup main() loads it over config.txt and logs
  `camera_state loaded: close_view=N`. Live test: toggled ON via RP Square -> file `close_view=1`; relaunched BG3
  (PID 457) with config.txt `close_view=0`; log shows `camera_state loaded: close_view=1` and first gameplay
  status `close_view=1 active=1 ... dz=2.50 z160=2.50 pitch164=8.00` without any Square press.
- L3-gated trigger zoom (upstream HandleCameraInput): triggers adjust pitch only while L3 is NOT held
  (`g_pad_buttons & 0x2`); with L3 held in far view, L2/R2 zoom directly:
  `desired/currentZoom += (l2-r2)/255 * far_zoom_rate(8.0) * controller_zoom_mult(0.5) * dt`, clamped to the
  current CameraDefinition [minZoom 0x2c, maxZoom 0x28] (via current_def_for: cameraBool 0x13d2 -> alt 0xcf0,
  flags&1 -> combat 0x9c8, else exploration 0x834). Live: R2 with L3 -> dz/z160 10.00 -> 6.72 (range 3.5..12.0),
  L2 with L3 -> back up 8.46; logs `far zoom (L3+L2/R2): trig=-1.00 -> desiredZoom=...`.
- Combat/tactical suspension (upstream IsCombatOrTurnBasedOrTacticalMode / ShouldApplyCloseViewFraming):
  `view_applied = active && !(tactical || ftb || (!immersive_mode && (combat || unk2)))`.
  On suspend: restore baselines, zoom -> far_zoom, pitch target far (40); on resume: close framing/zoom 2.5/pitch
  target 8. Pitch unlock now follows GetCurrentCameraMode/CanAdjustPitch: locked only for combat+tactical, or
  combat without immersive mode (immersive combat & exploration/tactical-only remain unlocked). Raw combat flag
  keeps using combat FOV 35 in apply_close_view_defs. (Normal exploration flags 0x67303408 unaffected - verified.)
- Remote Play session note: an RP session started during loading can end up not delivering input (frames still
  update); `POST /api/ps5/rp/stop` then `rp/start` after >7 s gives a fresh working session (session 16/17 worked).

## v0.10 (2026-12-28 ~16:07): character-switch glide (0.7 s smoothstep)

- `char_switch_duration` (upstream ZoomToggleCharacterSwitchTransitionDuration = 0.7): when the resolved
  controlled character pointer changes (not on first acquisition), the position-lock block records the current
  cameraRootPos (root + unkA/unkB) and blends to the desired/filtered target with smoothstep(t^2*(3-2t)) while
  resetting the One-Euro filters (upstream CameraUpdateHook.cpp kZoomToggleLockCameraToCharacter).
- `char_probe` default now 1 (resolve/height/sneak/glide, no verbose logs); 2 = verbose probes.
- Host test `host_tests/test_glide.cpp` (start / midpoint=0.5 / target / clamp / ease-in/out / monotonic) ALL PASS.
- Live: `debug_glide_interval=1.5` forced switches -> `char-switch glide START: start=(...) target=(...) dur=0.70`
  and `char-switch glide END after 0.701s -> root=(42.11,18.48,-421.28)`, game alive, frame v10_move. Real
  character switch still needs a save with 2+ party members (Nautiloid start has only Jupiter).

## v0.11 (2026-12-28 ~16:15-16:30): action mode / selector camera, external state parity, form offsets

### Action mode + selector camera (upstream ActionModeSuspend.cpp / CloseViewFraming.cpp lines 449-559)
- Character input controller: `char + 0xA0` is a valid PS5 `inputController` pointer (verified live:
  `actionprobe: ic=0x230217d80 +00=0x3360ae98 ... +20=0 +24=0`), offsets match Windows (`+0x20` selector bool,
  `+0x50` running task, `+0x58` preview task; task info type `+0x4C`, task type `+0x80`; observed running task
  `t50=... 80=2` while walking). All reads validated (8-byte aligned, range-checked).
- `update_action_mode`: tactical flag OR inputController selector bool OR targeting task (types 4/5/6; exploration
  needs client_state selectMode) OR combat/FTB has-task OR cameraBool (singleton+0x13d2) OR L3 selector toggle.
  L3 tap toggles `l3SelectorActive`; L3 held with L2/R2 is a zoom gesture (`l3HoldUsedForZoom`) so it does NOT
  toggle; Circle cancels. 0.15 s selectorCooldown / suspendCooldown, 0.5 s genuinelyTargetingCooldown.
- `SetActionModeSuspend`: in non-immersive mode sets desiredZoom 7.0 on suspend / closeZoom on resume when not in
  native combat/TB; immutable in immersive mode (default).
- `ShouldApplyCloseViewFraming` / `ShouldReleasePositionLock` / `IsCombatOrTurnBasedOrTacticalMode` match upstream
  exactly: tactical suspends framing always; combat/unk2/FTB only when immersive mode is OFF; FTB sets raw
  "combat or TB" (combat FOV, selector zoom 4.0, release position lock, cast blend) even in immersive mode.
- Exploration selector: after the 2.0 s `closeViewTransitionTimer` (set on every close-view toggle, decays per
  frame) an active selector switches pitch target 40 deg / speed 4 and zoom -> CastMinZoom 5.0; ending it restores
  pitch target 8 / zoom closeZoom+run+pushes. Position lock is skipped while `ShouldReleasePositionLock`.
- Cast blend: `castBlend = InterpTo(blend, targeting ? 1 : 0, dt, combat ? 30 : 6)`; while > 0.001 interpolates
  curCam fovClose -> CastFOV (40 exploration / CombatActionFOV 50 combat), vert -> 0.7*heightRatio + crouch, zoom
  -> CastMinZoom 5.0 / CombatActionZoom 5.0 (weighted by blend); combat action camera clamps zoom to
  max(SelectorCloseValue, CombatActionZoom). Immersive combat: delayedTargeting 0.4 s, pitch target 40 / 8 at
  speed 6.
- Character probe cache: `g_char` is kept while the game swaps to the L3 cursor-mode camera object (mode13c != 1),
  so selector suspend keeps working while the game's own toggle-input-mode camera is active.

Live evidence (logs/v11c_tests.out, PID 932, frames screenshots/rp/v11c_*.jpeg):
```
# L3 tap -> selector; exploration selector=1 -> pitch target 40.0 (transitionTimer=0.00 actionSuspend=1 selectorActive=1)
status #7800 close_view=1 ... dz=5.00 z160=5.00 pitch164=35.52 ... sel=1 sus=1 ... effR=0.992 defE=(40.00,0.50,0.73)
# after 2 s: pitch164=40.00; Circle -> actionModeSuspend -> 0, selector=0 -> pitch target 8.0
status #8040 ... dz=2.50 z160=2.50 pitch164=8.00 ... sel=0 sus=0
# transition gate (previous build PID 813): L3 inside 2 s -> actionModeSuspend->1 but selector stays 0, dz=2.50;
# after timer=0.00 -> exploration selector=1 -> pitch target 40.0; dz -> 5.00
```

### External state parity (`/data/ttpc/state.json`, `/data/ttpc/client_state.json`) + config fallbacks
- Reads the upstream ScriptExtender companion files (same schema/keys) with mtime reload + logs:
  `state.json reloaded: loaded=1 ftb=.. beast=.. elemental=.. unstable=.. bz=.. bv=.. planar=.. pz=.. pv=.. ph=.. elevate=..`
  `client_state.json reloaded: cam0(valid uid select input enemy) ... native_pid=1`
- config.txt fallbacks when state.json is absent: `beast_form`, `elemental_form`, `unstable_bounds`,
  `beast_zoom_push`, `beast_vert_push`, `planar_active`, `planar_zoom_push`, `planar_vert_push`,
  `planar_horiz_push`, `planar_elevate_on_fly`, `action_probe`, `close_transition_s`, `debug_close_transition_s`.
- Framing formula now matches upstream: fov = (rawCombatOrTB ? combat_fov : close_fov) + runFov;
  horiz = (close_horiz + runHoriz + planarHorizPush) * flip;
  vert = (close_vert + crouch + runVert) * effHeightRatio + beastVertPush + elementalIdle + planarVertPush;
  closeZoomValue = close_zoom + runZoom + beastZoomPush + planarZoomPush.
  Beast push = max(0, ratio - 0.85) * scale (4.4 zoom / 0.88 vert) unless override >= 0.
  Elemental/flying ally idle offset 0.05 interp 4 when speed >= 0.3 m/s.
  Height resample respects unstable bounds (skip, tracked stays 2.09-equivalent) + resamples on beast/elemental
  flag change; enemy turn (client snapshot) forces height ratio 1.0.
- Live evidence (logs/v11c_tests.out):
  - beast: `dz=3.13 ... defE=(40.00,0.50,0.86)` = 2.5+(0.992-0.85)*4.4 and 0.74*0.992+0.125.
  - planar ally (pz 2.0, pv -0.18, ph -0.1): `dz=4.50 ... defE=(40.01,0.40,0.55)`.
  - FTB true: `immersive combat pitch target=8.0 ... -> 40.0 (delayedTargeting=1, speed 6)`;
    `sel=1 sus=0 gen=1 cast=1.00 dz=5.00 z160=5.00 pitch164=40.00 ... defE=(50.00,0.50,0.69)` (combat action FOV 50,
    cast zoom 5.0, vert 0.7*0.992); FTB off -> `dz=2.50 ... defE=(40.00,0.50,0.73)`.
  - client_state EnemyTurnActive=1: `effR=1.000 defE=(40.00,0.50,0.74)`.
- Status log format now ends with: `sel=%d sus=%d gen=%d cast=%.2f idle=%.2f effR=%.3f defE=(fov,h,v)`.
- Test state files deleted from console afterwards; config neutral; persisted camera_state close_view=1; gallery 90.

### Remote Play input quirks + helpers (scripts/rp_ready.py, scripts/relaunch_helper.py)
- RP session started while loading/popup can stream frames without delivering input -> restart session (stop, wait
  > 7 s, start). A "good" session can still have the console ignoring the RP pad (frames fine, PS button opens the
  control centre) -> tap PS twice (open + close control centre) re-attaches the controller to the game.
- `scripts/rp_ready.py`: ensure_input() verifies with Observable effect (Square hold -> `button toggle` in log),
  restart_rp(), ps_toggle(), close_view_is_on(), set_close_view(want), wait_log(), current_run_log().
- Tutorial popups from other mods ("Adjustable Party Limit 1/3..3/3") reappear on each launch; virtual pad crosses
  (ps5ctl.pad) clear them; RP input may not work until they are dismissed + PS toggle if needed.
- Gallery check: screenshots/list returned 91 items once due to an orphan thumbnail from an old screenshot test;
  removed with delete_remote -> 90 items again.

## Remaining for 1:1 after v0.11

1. Real controlled-character switch glide (needs a save/party with 2+ members; code path only debug-forced so far).
2. Combat/tactical flags in real combat (FTB/selector path verified via state.json FTB simulation; real combat and
   tactical camera flags not yet exercised live; turn-based/tactical suspend branch code-complete but untested).
3. Crouch/sneak vertical offset live verification (sneak status scan works, id 8 = SNEAKING not yet observed).
4. Split-screen / per-player state (upstream PlayerData[2] + per-player One-Euro/dt/glide/anchors): still single
   global state on PS5 (single player + second slot mapping not ported).
5. Hooks not ported: HandleCameraInput (we emulate its zoom/pitch/L3 behavior via libScePad), HandleToggleInputMode
   (skip-toggle-input-mode when L3+trigger zoom: game still flips cursor mode on L3+triggers), SetDefaultZoom
   (keep zoom across zone changes), AfterUpdateCameraZoom (zoom-anchor easing + floor clip easing), SDL mouse,
   UpdateCameraPitch (pitch adjust speed bypass), floor-level clipping AdjustCameraZoomForPitch (GetFloorLevel
   offset not located on PS5).
6. Auto-detection of FTB / beast / elemental / planar / unstable bounds without ScriptExtender: currently read
   from /data/ttpc/state.json (upstream schema) or config.txt; detecting races/wildshape statuses/IsInFTB from
   PS5 memory is future work.
7. Settings/presets UI (MCM not available on PS5): config.txt + settings.json/presets/*.json + active_preset.txt
   are live-reloaded; no in-game menu.

## v0.12 (2026-12-28 ~16:40-17:05): split-screen per-player state, camera_state.json parity, VanillaFarCamera

### Per-player state (upstream CameraController::PlayerData[2] + PerPlayerUpdateState[2])
- All per-player variables now live in `SlotState g_slots[2]` (active/view_applied, pitch/target/speed/dt, One-Euro
  filters + dt history/smoothing, running ramp, character/height/crouch state, glide, selector/action-suspend flags,
  cooldowns, flip flag, hold timers, transition timer, per-slot pad snapshot, last camera pointer, native player id).
  The ported upstream bodies keep their original g_* names via macros resolving to `g_cur->field`.
- Slot assignment uses `core/player_slots.h` (`ttpc::PlayerSlotMap`, same semantics as upstream
  `GetOrAssignPlayerSlot`: 2 slots keyed by native `playerId_38` from `cameraContext->currentPlayer`; a third player
  gets no slot -> vanilla camera untouched like upstream playerId 0). Host test `host_tests/test_slots.cpp`
  (assign / reuse / full / reject pid<=0 / reset) ALL PASS.
  Live log: `player slot 1 assigned: native_player_id=1 close_view=1`.
- Each slot reads its own pad (slot 1 -> pad index 0, slot 2 -> pad 1; upstream GetPadIndexForPlayer default
  playerId-1, falls back to pad 0 when only one pad is present); pads are polled into `g_pads[4]`.
- Pitch hook matches the camera object back to its player slot (`slot_for_cam`, upstream
  GetPlayerIdFromCameraObject) and restores `g_cur` afterwards; status/pitch logs now end with `slot=N native=ID`.
- New slot initialization uses the persisted close view state (upstream `PersistedCloseViewMode`), while slot 1
  keeps the startup state. `config.txt` still works as the PS5 control channel: a *changed* `close_view` value
  applies to all assigned slots; editing other keys keeps each player's runtime toggle state.
- Test hook `debug_native_player_id` (config.txt, default 0): pretend `playerId_38` is N so the second slot can
  be exercised on a single-player save. Live proof (logs/ttpc_final / log excerpt below):
```
settings reloaded ... close_view=1 (debug_native_player_id=2)
player slot 2 assigned: native_player_id=2 close_view=1
status #7920 ... close_view=1 active=1 dz=2.50 z160=2.50 pitch164=8.00 ... slot=2 native=2
button toggle: close_view -> 0 (slot=2 native=2 buttons=0x8000)   [Square toggles only slot 2]
status #8520 ... close_view=0 active=0 dz=10.00 z160=10.00 ... defE=(55.00,0.00,0.80) slot=2 native=2
debug_native_player_id=1 -> status #9000 ... close_view=1 active=1 dz=2.50 ... slot=1 native=1   [slot 1 untouched]
debug_native_player_id=2 -> status ... close_view=0 active=0 ... slot=2 native=2                 [slot 2 still off]
config close_view=0 -> close-view OFF -> status ... close_view=0 active=0 ... slot=1 native=1
Square -> button toggle: close_view -> 1 (slot=1 native=1) -> status ... close_view=1 active=1 dz=2.50 slot=1 native=1
```
- Selector regression on v0.12: `actionModeSuspend -> 1`, `exploration selector=1 -> pitch target 40.0`,
  `status ... dz=5.00 z160=5.00 pitch164=40.00 ... sel=1 sus=1 ... slot=1 native=1`; Circle -> `sel=0 sus=0 dz=2.50`.
  (Real 2-controller split-screen still needs a second controller + local co-op to test end-to-end; the slot
  override exercises the per-slot state paths with one player.)

### camera_state.json parity (upstream SaveCameraState)
- Saved on every close-view toggle as `/data/ttpc/camera_state.json` with the upstream schema/keys
  (`CloseViewMode`, `CombatFocusTrackingEnabled`, `CombatActionPhase`) and still writes `camera_state.txt`
  (`close_view=0|1`) for scripts. Loader prefers camera_state.txt, falls back to camera_state.json.
- Live: launched with only camera_state.json (`CloseViewMode: true`) -> `camera_state loaded: close_view=1`
  (from JSON) -> `player slot 1 assigned ... close_view=1` -> close-view ON auto. Toggle OFF/ON wrote
  `{"CloseViewMode": false/true, ...}` + `close_view=0/1` accordingly.

### VanillaFarCamera (upstream IsVanillaFarCameraActive)
- `vanilla_far_camera=1` (+ MCM key `VanillaFarCamera`): when close view is OFF the pitch hook returns vanilla
  (`valid=0 out==vanilla`) and the far-view L3+L2/R2 zoom override is skipped. Live:
  `pitch #20025 vanilla=28.48 out=28.48 valid=0 ...` -> `vanilla=31.72 out=31.72`; L2 held 700 ms left
  `pitch164=31.72` unchanged. With `vanilla_far_camera=0`: L2 held -> `pitch #20798 vanilla=31.72 out=81.99
  valid=1 ... l2=230`, close-view ON log `pitch -> 8.0 (from 76.01)`.

### Notes / fixes during v0.12
- `get_current_character` no longer overwrites the slot's native id while `debug_native_player_id` is active
  (it was clobbering the simulated pid 2 back to 1); real runs are unchanged (pid always matches the slot).
- Console left: PID 1169 alive, close view ON persisted (`camera_state.json`/`.txt`), neutral config
  (close_view=0, debug_native_player_id=0, vanilla_far_camera=0), no state.json/client_state.json, crash.log 1 byte,
  gallery 90.

## Remaining for 1:1 after v0.12

1. Real controlled-character switch glide (needs 2+ party members; code path debug-forced only).
2. Real combat / tactical camera flags live test (FTB/selector path verified via state.json FTB simulation only).
3. Crouch / sneak offset live verification (status scan works; SNEAKING id 8 not yet observed).
4. Real 2-controller split-screen live test (per-player state implemented + slot override tested; needs local co-op).
5. Unported upstream hooks: HandleCameraInput (emulated via libScePad), HandleToggleInputMode (skip-toggle-input-mode
   on L3+trigger zoom), SetDefaultZoom (keep zoom on zone change), AfterUpdateCameraZoom (zoom-anchor
   easing/floor clip), UpdateCameraPitch (pitch adjust speed bypass), GetFloorLevel clipping.
6. Auto-detection of FTB / beast / elemental / planar / unstable bounds from PS5 memory (currently state.json or
   config.txt) - upstream uses a ScriptExtender Lua companion that does not exist on PS5.
7. Settings/presets UI (MCM unavailable on PS5; config.txt/settings.json/presets live-reload is the working
   equivalent).

## v0.12 live verification: real character-switch glide + real combat flags (2026-12-28 ~17:45)

The user loaded a different save (Gauntlet of Shar, 4-member Lv 6-11 party: Hera 38/38, Karlach 65/65,
two 45/45 companions), first in a turn-based Nautiloid helm fight (Jupiter + Lae'zel) and then in exploration.

### Party switch UI on PS5 (found by live test)
- Hold **L2** -> party selector list on the left (portraits + HP); **D-pad down/up** highlights a member;
  **Cross** switches the controlled character; Circle backs out. (D-pad left in combat cycles targets, L1 opens the
  action radial, R1 opens the actions radial.)
- Character pointer in ttpc.log changes on switch: e.g. Hera 0x20f852c40 -> Karlach 0x20f853060,
  Jupiter 0x23217dda0 -> Lae'zel 0x21bd268c0.

### Real character-switch glide (out of combat, exploration flags 0x67303408)
Controlled switch at the Gauntlet of Shar (RP session 52; frames screenshots/rp/glide2_t0/glide2_end.jpeg,
glide3_*.jpeg):
```
status #85160 close_view=1 ... char=0x20f852c40            (Hera controlled, root=(-847.73,9.96,-784.98))
char-switch glide START: start=(-844.16,10.21,-784.82) target=(-844.88,10.01,-784.92) dur=0.70
status #85180 ... char=0x20f853060                         (Karlach controlled)
char-switch glide END after 0.705s -> root=(-844.16,10.21,-784.82)
```
- A switch the user performed on load also logged the same path:
  `char-switch glide START: start=(-847.70,9.98,-784.84) target=(-847.70,9.95,-784.84) dur=0.70`
  `char-switch glide END after 0.709s -> root=(-847.73,9.96,-784.98)`.
- Frames during/after the switch show the controlled portrait/name change (bottom-left Hera -> Karlach) and the
  camera moving to Karlach (Hera with Moon shield visible in the background). Pitch was reset afterwards by
  toggling close view OFF/ON (pitch target 8 deg).
- Note: the 0.7 s glide code only runs while the position lock is active (exploration); in real turn-based combat
  ShouldReleasePositionLock() is true (immersive mode), so no glide is started there - matching upstream. In the
  observed switch the game's camera root had already moved to the new character's spot by the time post_update ran,
  so start==end was small (0.7-0.8 m offsets); the timing/START/END logging is verified.

### Real combat flags (turn-based fight in the Lae'zel save)
- With flags `0x67303409` (combat bit 0 set) and immersive mode ON the plugin applied the combat branch live:
  `defE=(35.00,0.50,0.73)` (combat FOV 35 kept in close view), `sel=1 gen=1 cast=1.00`
  (reliable selector + delayed targeting + cast blend), `dz=5.00 z160=5.00 pitch164=40.00` (combat action camera
  zoom 5.0 / pitch 40), position lock released (root == droot), no crash. When combat ended / exploration flags
  `0x67303408` returned, framing went back to `defE=(40.00,0.50,0.73)` and zoom 2.50 (pitch -> 8 via toggle).
- Per-character height curve also showed across saves: Karlach height ratio `effR=1.153` -> `defE v=0.85`
  (0.74 * 1.153), vs Jupiter `effR=0.992` -> v=0.73.

## Remaining for 1:1 after v0.12 verification

1. Crouch / sneak offset live verification (status scan works; SNEAKING id 8 not yet observed live; Hide lives in
   the R1 action radial on PS5).
2. Real 2-controller split-screen live test (per-player state implemented + slot override tested; needs local co-op).
3. Unported upstream hooks: HandleCameraInput (emulated via libScePad), HandleToggleInputMode (skip-toggle-input-mode
   on L3+trigger zoom), SetDefaultZoom (keep zoom on zone change), AfterUpdateCameraZoom (zoom-anchor
   easing/floor clip), UpdateCameraPitch (pitch adjust speed bypass), GetFloorLevel clipping.
4. Auto-detection of FTB / beast / elemental / planar / unstable bounds from PS5 memory (currently state.json or
   config.txt) - upstream uses a ScriptExtender Lua companion that does not exist on PS5.
5. Settings/presets UI (MCM unavailable on PS5; config.txt/settings.json/presets live-reload is the working
   equivalent).

## v0.13 (2026-12-28 ~17:15-17:40): local settings UI, upstream presets, far-view trigger remap

### TV source / HDMI-CEC (user request: PS5 must not steal the TV input)
- PS5 Settings -> System -> HDMI: **Enable HDMI Device Link turned OFF** (was ON; One-Touch Play and Power Off Link
  greyed out, HDCP left ON) via Remote Play UI navigation (`screenshots/rp/tv13.jpeg` ON, `tv14.jpeg` OFF, game
  resumed `tv16.jpeg`). This stops the PS5 from CEC-switching the TV input when it turns on/wakes or powering the TV
  off via device link.
- Scripts hardened so tooling can never wake the console and trigger that: `ps5ctl.console_power()` reads
  `/api/ps5/power/ddp-status` (no wake); `ps5ctl.rp_session()` and `rp_ready.restart_rp()` now refuse to start
  Remote Play unless DDP code == 200 (awake). Engine self-setting `POST /api/join/self/settings {"start": false}`
  also set. Still never call `/api/ps5/power/wake*`.

### Local settings UI (PS5 practical replacement for BG3MCM, which needs Script Extender)
- `scripts/ttpc_settings_ui.py` (stdlib `http.server`): web panel on `http://127.0.0.1:8791` (left running via
  nohup; port 8765 was already in use on this Mac). Groups: Close camera, Far/selector/combat, Controls/feel
  (controller_cam_rot_mult, controller_pitch_mult, pitch_deadzone, pitch_transition_speed, pitch targets,
  trigger_pitch, invert_pitch, pitch_unlock, toggle_hold_ms, One-Euro params, position_lock, zoom_lock,
  controller_zoom_mult, far_zoom_rate), Character/extras, Diagnostics. Writes `/data/ttpc/config.txt` through
  `ps5.sh put`; preset dropdown writes `/data/ttpc/active_preset.txt`. Plugin hot-reloads within ~1 s (log line
  returned to the page).
- Live test: `POST /api/save {"controller_pitch_mult":"0.35","close_fov":"42"}` ->
  `settings reloaded ... fov=42.0/35.0` and status `defE=(42.00,0.50,0.85)` immediately; restored afterwards.
- Built-in upstream presets (from BootstrapServer.lua CLOSE_PRESETS + PRESET_DEFAULT_EXTRAS) written to
  `presets/*.json` and uploaded to `/data/ttpc/presets/`: relysia_default, hellblade, witcher3, rdr2, elden_ring,
  arkham_knight, avatar, split_screen (+ existing wide_angle). Live preset switch via UI to `elden_ring`:
  `settings reloaded (preset elden_ring): close_view=0 close_zoom=3.50 far_zoom=10.00 fov=52.0/40.0 horiz=0.00
  vert=0.80 ...` and status `dz=3.50 z160=3.50 ... defE=(52.00,0.00,0.92)` (Karlach height ratio 1.153);
  back to `default` -> `dz=2.50 defE=(40.00,0.50,0.85)`. Runtime close view stayed ON through preset switches.

### Far-view trigger→pitch remap (clunky controller fix, part 1)
- New helper `ttpc::IsPitchUnlockedForMode` + `ttpc::ShouldCancelNativeTriggerZoom` in `core/camera_math.h`
  (host test `host_tests/test_input_remap.cpp`: ALL PASS, 15 cases: exploration/combat/immersive/tactical unlock
  matrix + trigger-zoom cancel matrix incl. deadzone, L3 held, close view, vanilla far, trigger_pitch=0).
- `pitch_control` now uses the shared unlock helper; `pre_update` snapshots desired/current zoom in far view and
  `post_update` restores them when L2/R2 are acting as pitch (pitch unlocked, L3 not held, trigger beyond 0.05),
  cancelling the game's native trigger zoom - emulating upstream `HandleCameraInput` without hooking input events.
- v0.13 ELF built (`dist/ttpc.elf`) and deployed to `/data/nexHEN/plugins/ttpc.elf`; live verification in progress
  (relaunch + inject via Remote Play).

## Remaining for 1:1 after v0.13

1. Crouch / sneak offset live verification (SNEAKING id 8 not yet observed live; Hide is in the R1 radial).
2. Real 2-controller split-screen live test (per-player state + slot override verified).
3. True input hooks: HandleCameraInput (yaw deadzone/multiplier remap, full zoom-vs-pitch gating),
   HandleToggleInputMode (skip cursor-mode toggle when L3 is a modifier), SetDefaultZoom, AfterUpdateCameraZoom
   (zoom-anchor easing/floor clip), UpdateCameraPitch, GetFloorLevel clipping.
4. Native auto-detection of FTB / beast / elemental / planar / unstable bounds (state.json/config.txt fallbacks
   exist; upstream uses a ScriptExtender Lua companion that does not exist on PS5).
5. In-game Mod Manager entry / BG3MCM-style UI inside the game (Larian mod manager cannot host TTPC settings;
   local web UI is the current equivalent).

### v0.13 live verification (PID 1673, RP session 65; logs/v13_trigger_test.out)
```
far baseline: status flags=0x67303408 dz=10.00 z160=10.00 pitch164=40.00
hold R2 700ms  -> status ... dz=10.00 z160=10.00 pitch164=17.41
                  pitch #5594 vanilla=31.72 out=-20.94 valid=1 target=40.0(has=0) ry=128 l2=0 r2=255 ...
hold L3+R2 900ms -> status ... dz=7.27 z160=7.27 pitch164=-20.94
                  far zoom (L3+L2/R2): trig=-1.00 -> desiredZoom=7.93 currentZoom=7.93 (range 3.5..12.0)
restore close view ON -> dz=2.50 z160=2.50 pitch164=8.00
```
In far view R2 now adjusts pitch (40 -> 17.4 -> -20.9) WITHOUT moving the native zoom (dz/z160 stay 10.00), while
L3+R2 still zooms (dz 10.00 -> 7.27). Confirms `ttpc::ShouldCancelNativeTriggerZoom` works live.

### Mod Verification dialog after the in-game Mod Manager
- The user's in-game Mod Manager (working on this FPKG) had rewritten the profile modsettings to only `GustavX` +
  `ImpUI` (17:13), so after relaunch "Continue" showed Mod Verification with 16 mods "Missing or Disabled" and
  `Start Game` disabled. Uploading the known-good 17-mod `modsettings_console.lsx` into temp0/download/sdimg_Profile
  did NOT stick: the game rewrites the sandbox modsettings from its own in-game mod-manager state on launch.
- Fix that actually worked: in the Mod Verification dialog select each listed row (D-pad down) and press Cross
  "Enable" (15 rows); once all show green checks the "Unresolved mod issues" warning disappears and Triangle
  "Start Game" becomes active; the save loads normally (Nautiloid start, X:42 Y:-421). Keep this in mind: the
  in-game Mod Manager is now the source of truth for enabled mods.
- Note: the "tampering or corruption" warning on loading patched saves needs one Cross ("Accept") to proceed.

## 2026-12-28 ~18:15: Hera save (Gauntlet of Shar) + input hook RE notes

- The game had exited/crashed and been relaunched (PID 1900); re-injected v0.13 into PID 1900 via nexHEN
  (`ps5ctl.py inject`). The user's Hera save (Gauntlet of Shar, 4-member Lv 6-11 party) loaded fine with v0.13:
  status shows `char=0x2353f6b80`, exploration flags `0x67303408`, `defE=(40.00,0.50,0.74)`, `effR=0.994`.
- RE for the remaining input hooks (static, `/private/tmp/bg3_eboot.bin` via `tools/va_disasm.py`):
  - Camera input action IDs confirmed registered at 0x34206be+ (`movl $0x68` + string 0x814764e "CameraZoomIn",
    action map global 0x8bf00a8+0xc600).
  - Found the PS5 input-action/controller dispatch region around **0x392bbf0** (`tools/va_disasm.py`):
    reads `inputEvent->inputId` at `[rsi]`, boolean flags at `[rsi+0x1c]`, resolves the native player id
    `[ctx+0x168]`, uses player manager 0x8bbdca8 (count+0x134, buckets+0x138) and entity registry 0x8a6f0d0 /
    0xf1a5b0, and branches on input ids **0xC1 (0x392bcd9)** and **0xC0 (0x392bce6, toggle input mode)** calling
    0x342c560 / 0x342cb70. This is the closest match so far for the HandleToggleInputMode / input dispatch area
    (not yet Hook-confirmed). Other 0x392b2xx sites read player+0x168 in camera/player helper code.
  - HandleCameraInput not yet identified: simple immediate-cluster scans for 0x68..0x6e/0xC0 finds only false
    positives (vtable thunks 0xb2d7xx, rodata 0x6e4cexx, string compares 0x6b12d8c); likely compiled to a jump
    table or inlined. Next: trace callers of the 0x392bbf0 dispatcher and camera-context consumers of the 6
    camera input IDs (104,105,107,108,109,110).
- Remaining gaps unchanged: true HandleCameraInput yaw deadzone/multiplier + skip-toggle-input-mode; crouch/sneak
  live (Hide radial still not selected via RP; R1 radial opens but selection method on controller not yet found);
  native FTB/form auto-detection; in-game settings menu (user wants one; MCM/ScriptExtender is unavailable on
  PS5 - needs a custom UI approach).

## 2026-12-28 ~17:55-18:05: v0.14 live verification + v0.15 pitch feel fixes

### v0.14 verified live (PID 2180, user-controlled session, log lines 14526+)
- **Selector mode / L3 tap** worked end-to-end: `L3 tap: l3SelectorActive -> 1` -> `actionModeSuspend -> 1` ->
  `exploration selector=1 -> pitch target 40.0`, then L3 again -> `exploration selector=0 -> pitch target 8.0`.
- **AfterUpdateCameraZoom anchor easing (`anc=1`)** logged during selector: status #7800-#7860 `sel=1 sus=1 anc=1`,
  `clipZ` easing 4.15 -> 4.95 -> 5.00, then on exit 3.10 -> 2.54 -> 2.50 (desiredZoom 5.00 -> 2.50).
- **Floor-clip eased zoom** during walking: `clipZ` tracked `dz` (2.50 -> 2.41 -> 2.50) with tau 0.12 s smoothing.
- **Crouch/sneak live verification DONE**: user pressed Hide -> 245 status lines with `sneak=1`, `crouch` eased
  -0.04 -> -0.07 -> -0.11 -> -0.14 -> -0.17 -> -0.19 -> -0.20, root y 8.97 -> 8.57, `rawH=2.04 trackH=2.05 ratio=0.994`.
- Player feedback on v0.14 feel: right stick Y inverted ("up moves camera down"), very fast/swingy pitch, input lag,
  camera kept moving after stick release, felt like it snapped to points (L3 selector pitch target 40 <-> 8 transition
  eased over ~1 s and the transition was applied twice per frame).

### v0.15 (built 18:01, uploaded to /data/nexHEN/plugins/ttpc.elf, injected PID 2340 at menu 18:02)
- `pitch_control`: **frame guard** — PS5 calls CalculateCameraPitch twice per UpdateCamera; v0.14 integrated the stick
  delta and the target transition on BOTH calls (raw dt < 0.0005 ms reset to 1/60 s), doubling pitch speed and
  transition speed and adding jitter. Now the first call integrates with real elapsed dt (clamped 2 ms..50 ms) and
  the duplicate call returns the stored pitch untouched.
- Right stick Y sign flipped: input = (ry - 128)/128 (stick up -> smaller pitch -> view tilts up). Triggers unchanged
  (R2 zoom-in -> -pitch, L2 zoom-out -> +pitch, matching upstream sign).
- `pad_poll` runs every frame (was every 2nd UpdateCamera call) to remove half-rate input lag.
- Pitch log now includes `rs=%.2f` (cameraObject->rotationSpeed at 0xC0) to validate the upstream pitch rate formula
  `delta = input*ControllerCameraRotationMult * dt * rotationSpeed * ControllerPitchMult`.
- Version bumped to v0.15 (main.cpp + rp_ready.py MARK).

## 2026-12-28 ~18:05-18:10: v0.15 feedback + v0.16 (real camera input dispatch hook, filter/ramp fixes)

### v0.15 live results (PID 2340, user session)
- Sign fix confirmed ("up is up now"), pitch target easing single-applied per frame and smooth (30.1 -> 8.0 at speed 4);
  camera no longer drifts after stick release. Log showed `rs=90.00` (cameraObject->rotationSpeed at 0xC0 confirmed 90).
- Remaining complaints on v0.15: camera "fights" the right stick (lots of resistance), "zoom pulsing" bouncing,
  character rubberbanding/glitching.

### Log diagnosis
- `new camera object` events: the game swaps the current camera object (ctx+0x30) very frequently: 31 distinct
  addresses / 56 swaps in ~8 min, sometimes alternating every frame (0x24cb24180 <-> 0x23680f9c0). Our pre_update
  called reset_filters() on every swap -> One-Euro position filter snapped between lagged and exact root -> the
  rubberband/glitch feel.
- Running speed ramp pulsed: measured speed (desiredRoot delta / dt) flickered across the 2.6 m/s threshold, so
  runfov oscillated 0 <-> 5 and runzoom 0 <-> -0.10 (dz 2.50 <-> 2.40) => the "zoom pulsing".
- Camera "resistance": vanilla yaw has a 0.65 deadzone (handler 0x38bd9d2/0x38bda72: `vucomiss 0.65; jbe zero`,
  then `(x-0.65)*2.857`); the mod (upstream HandleCameraInput) remaps it to a 0.15 deadzone * ControllerCameraRotationMult.
- Also: in close view the native ZoomIn/ZoomOut handlers (0x38bd946 / 0x38bda0a) were still consuming right-stick Y /
  trigger input and changing native zoom state inside UpdateCamera before our post_update overwrote zoom fields.

### Breakthrough: camera input dispatch is INLINED in UpdateCamera on PS5
- UpdateCamera 0x38b22d0 has an input-event loop: at 0x38bd38a it reads the event pointer from -0xd0(%rbp),
  filters by native player id (event+0x06 padIndex -> player map 0x8bbdca8 count 0x74/buckets 0x78 -> pid; match
  current player at -0xc8(%rbp)+0x38), then loads inputId at [event], valueB at event+0x14 (xmm2), valueA at
  event+0x18 (xmm1), bIsPressed at event+0x1c (al) at 0x38bd39f..0x38bd3bc.
- Dispatch jump tables: 0x833d638 for ids 0x63..0x66, 0x833d648 for ids 0x61..0x6e (14 entries, relative to table base):
  - 0x68 ZoomIn -> 0x38bd946   (zoomDelta 0xa4; computes from xmm1, deadzone compare 0.65 at 0x8026db0)
  - 0x69 ZoomOut -> 0x38bda0a  (zoomDelta 0xa4)
  - 0x6b RotateLeft -> 0x38bd9d2  (currentAngleDelta 0x9c = ((x-0.65)*2.857) * table[al] * (flag?xmm2/xmm1:1))
  - 0x6c RotateRight -> 0x38bda72 (same)
  - 0x6d MouseRotateLeft -> 0x38bd912 (mouseRotDelta 0xa0 = -xmm2)
  - 0x6e MouseRotateRight -> 0x38bd8ff (mouseRotDelta 0xa0 = xmm2)
  - constants: 0x8026db0 = 0.65 (VANILLA_DEADZONE), 0x8026e44 = 2.857143 (1/0.35), 0x829b010 = {25.0, 100.0},
    global flag 0x8bf0128 (0), input singleton 0x8bf0fd0, GetInputValue 0x6db50f0 (used for polled ids 0x64-0x66).
- v0.16 hooks the event-load site 0x38bd3ae (14 bytes: `vmovss 0x14(%rax),%xmm2; vmovss 0x18(%rax),%xmm1;
  movzbl 0x1c(%rax),%eax`) with `jmp qword [rip+0]` to our assembly cave `ttpc_input_cave` (at plugin base+0):
  re-runs the loads, then:
  - ids 0x6b/0x6c with controller active (pad used in last 600 calls): xmm1 = AdjustInputValueForDeadzone(x, dz,
    ControllerCameraRotationMult): out = ((x-0.15)/0.85*mult)*0.35+0.65 (0 if x<=0.15) — exact upstream yaw remap.
  - ids 0x68/0x69 with controller active and g_zero_zoom_on (close view OR pitch unlocked in exploration): xmm1 = 0
    -> native zoomDelta = 0 (removes native zoom fighting; our pitch_control/post_update own pitch/zoom input).
  - returns via `jmp *g_cave_back(%rip)` (0x38bd3bc), clobbers only eax/ecx/xmm0/xmm1/xmm2 as the original path does.
- v0.16 also: removed reset_filters() on camera object change (persistent One-Euro per slot; log throttled), and
  low-passed the running speed (tau 0.25 s, spikes > 12 m/s ignored) before RunningRampForSpeed.
- Built 18:08, uploaded, relaunched + injected PID 2498 (log: "camera input remap hook: site=0x6068d3ae
  cave=0x2007c4000 back=0x6068d3bc prot 7->7", v0.16 installed). Awaiting user test.

### v0.16 redeploy + live verification (PID 2577, crash.log 0 bytes)
- First v0.16 launch (PID 2498) produced 5 SIGABRT entries in crash.log; cause found by inspection: the cave used
  ECX as scratch, but ECX is a live argument for the polled-input handlers (ids 0x63..0x66 jump to 0x38bd402
  `mov %ecx,%edx` before GetInputValue 0x6db50f0) -> bad player index. Cave switched to R11D (verified R11 is
  never referenced anywhere in UpdateCamera 0x38bd240..0x38bddc6, incl. handlers and tail to ret 0x38bddc6).
- Redeployed (uploaded 18:11, kill+launch+inject PID 2577): log shows `camera input remap hook: site=0x31a013ae
  cave=0x4f9318000 back=0x31a013bc prot 7->7`, v0.16 installed, user loaded into gameplay, **crash.log 0 bytes**,
  status + pitch lines stream normally while the user moves the stick (pitch sign correct: ry=200 -> out rises,
  ry=42 -> out falls; ry=80 -> out 5.14 -> 3.92 -> 2.46), running ramp transitions smooth (0->5 over ~1.2 s,
  no flicker), root-droot lag ~0.09 m, camera object swaps continue (21 distinct) without filter resets.
  Cave execution is only indirect evidence so far (no crash + pitch lines) - v0.17 adds hit counters (yh/zh).

### v0.17 (built 18:13, NOT YET DEPLOYED - waiting for user feedback on v0.16 before relaunch)
- Upstream UpdateCameraPitch hook parity: while pitch unlocked (or g_pitch_valid) and not vanilla-far, raise
  camera definition pitchAdjustSpeedA_48 / B_F0 / C_F4 to 100000 during UpdateCamera and restore originals in
  post_update. Confirmed from UpdateCamera asm at 0x38b926d..0x38b933d: target = CalculateCameraPitch return,
  delta = target - currentPitch164, `delta clamped to dt*def->pitchAdjustSpeed` (0x48/0xF0/0xF4 by mode flags
  0x14c/0x1e4) then `current += clamped` -> vanilla smoothing was still limiting our pitch follow.
- Cave hit counters: `incl g_cave_yaw_hits` (ids 0x6b/0x6c remap) and `incl g_cave_zoomzero_hits`
  (ids 0x68/0x69 zeroed), appended to status line as `yh=%u zh=%u` to prove live execution.
- Version bumped to v0.17 (main.cpp + rp_ready.py MARK). dist/ttpc.elf rebuilt; /data/nexHEN/plugins still v0.16.

## 2026-12-28 ~18:25-18:45: v0.17-v0.20 (RP-assisted diagnosis of zoom vibration, yaw remap live counters)

### RP-assisted findings (user gave RP permission; v0.17-v0.20 tested with log_period=1, per-call status)
- v0.17 (PID 2735): pitch-speed override + cave hit counters worked (`yh=8 zh=8` live). Yaw remap live: full right stick
  yin=1.008 -> yout=1.356 (~126 deg/s), diagonal 0.707 yin=0.717 -> 1.117 (~90 deg/s); pitch pure-up 0.707 and
  diagonal equal (~66 deg/s) after the [-1,1] clamp removal in v0.18 (old clamp capped pd at 1.0 = 45 deg/s for both
  full and diagonal stick). Release ramp stops cleanly (yin 0.26 -> 0).
- BUG found in v0.16-0.18 activity detection: it checked pad_lx and pad_ry only, so pure right-stick-x / left-stick-y
  input let g_yaw_remap_on expire after 600 calls -> yaw remap silently off (vanilla 0.65 deadzone). Fixed v0.19:
  all axes + buttons + triggers. Also confirmed: the game emits Rotate events only when raw stick > vanilla 0.65
  deadzone (stick 0.45 gives no yaw events at all; yh stays 0), so the cave can scale/boost existing yaw events but
  cannot lower the vanilla deadzone below 0.65 without a separate input-path hook.
- Zoom vibration ("camera vibrating very quickly back and forth, like zooming in and out"): native UpdateCamera zoom
  spring (0x38ba7e1..0x38ba958) owns currentZoomA (0x54), currentZoomB (0x58), and a secondary pair 0x64/0x68
  (observed noisy 5.6-7.3 with our pre-sync; 50.0 constant when we leave them alone), and uses them for the frame's
  camera transform. Our v0.14 AfterUpdateCameraZoom emulation overwrote 0x54/0x58 AFTER UpdateCamera with
  floor_clip_eased_zoom (2.50), fighting native collision/zoom every frame (native clipZ settled at 3.50 when left
  alone). v0.20 removes those writes (keeps desiredZoom 0x5C + currentZoom_160 0x160 locked to close zoom, native
  drives 0x54/0x58; status clipZ now shows native value 3.50, constant; z64/z68 50.0 constant) and removes the
  v0.19 pre-sync of 0x64/0x68 (which caused z68 noise). v0.20 PID 3152: walk+turn test shows smooth yaw (yin 0.512
  -> 0.948), smooth run ramp (fov 0->3.9, dz 2.50->2.42), no per-call oscillation in any logged field, crash.log 0.
- RP stopped after testing at 18:43; controller handed back to user.

## 2026-12-28 ~18:50-18:55: user confirms zoom bounce fixed in v0.20; MoveFaster disabled test; v0.21 in-game menu

- User confirmed: "i don't see any more camera bouncing :) nicely done" on v0.20 => removing the post-UpdateCamera
  currentZoomA/B overwrite fixed the zoom vibration. Remaining user note: character movement "still a little janky",
  suspected the MoveFaster mod (base run speed 3.75 -> 7.5 m/s + acceleration tweak).
- Disabled MoveFaster (uuid 681a3e27-15c3-eb9f-84e1-72449d937682) in the user's mod-menu profile (16 mods):
  the mod_menu.py web apply failed twice with ftplib "No route to host" while waiting for main menu, so the same
  steps were done with curl FTP: wrote modsettings.lsx (16 modules, no MoveFaster) to download0 Mods/<PROFILE_ID>
  and temp0 PlayerProfiles/442210007, hard-killed BG3, updated sdimg_Profile modsettings + patched recent saves
  sdimg_Save0052/Save0053 via save_patcher.patch_lsv_bytes (backups in BG3_Mods/save_backups), updated local
  modsettings_console.lsx, relaunched BG3 (PID 3431) and injected v0.20. Verified 0 MoveFaster entries in profile.
- User loaded in and tested (per-call status): droot step mean 0.039 / max 0.174 per call (~normal 3-5 m/s, no longer
  7.5 m/s), root step spikes 0, root-droot One-Euro lag mean 0.05 / p95 0.157 / max 0.194 m, 29 camera-object swaps.
- v0.21 built locally (dist/ttpc.elf, NOT uploaded): first in-game settings menu + PS5 toast feedback:
  * toast channel: libSceNotification sceNotificationSend via kernel_dynlib_dlsym/resolve ("c8+NhsJglWs"),
    InteractiveToastTemplateB JSON; one-shot probe when /data/ttpc/toast_test.txt exists; logs "toast:" lines.
  * menu: hold R3 0.45 s open/close (D-pad up/down select, left/right adjust, Circle close); 17 items: close view,
    close zoom, far zoom, close FOV, combat FOV, horiz/vert offset, position lock, zoom lock, pitch unlock, invert
    pitch, horiz flip, pitch center/far, pitch sensitivity (controller_pitch_mult), yaw sensitivity
    (controller_cam_rot_mult), preset (cycles default/relysia_default/hellblade/witcher3/rdr2/elden_ring/
    arkham_knight/avatar/split_screen/wide_angle -> writes /data/ttpc/active_preset.txt). On menu close writes current
    values to /data/ttpc/config.txt (persist + keeps local web UI in sync). Feedback via send_toast().
  * Not yet deployed/tested: waiting for movement-jankiness result, then deploy + verify toasts/menu via RP.

## 2026-12-28 ~18:56-19:10: v0.22-v0.26 (R3 menu live, async logging fixes stutter, web mirror of R3 menu)

- v0.22/v0.23: 18-item R3-hold menu (added "Preset" cycle item 17 + "FPS overlay" item 18); frame pacing telemetry:
  per-second fps/mean/max/histogram + wrapper cost (pre/upd/post us) -> /data/ttpc/fps.txt, frames.csv per-frame CSV;
  local web UI :8791 FPS panel (/api/fps). PS5 toast probe: libSceNotification handle=0 in game process; fallback
  `sceKernelSendNotificationRequest` added in v0.25 -> returns rc=0 but PS5 system notifications DO NOT display
  in-game (confirmed: user's R3 menu session opened/navigated/closed in ttpc.log while nothing showed on screen).
- v0.23 frames.csv root cause of movement stutter: synchronous tlog()/fps.txt writes on the game thread inside
  UpdateCamera cost ~20 ms every 20-call status line (post_us ~20000) and 12-20 ms every second (pre_us) while
  average fps stayed 60 -> periodic hitches every ~0.33 s. v0.24 moved all logging/fps.txt/frames.csv to a
  background pthread (spinlock ring buffers, 8 ms flush); game thread only formats/enqueues.
  Verified 2488 frames: 60.0 fps, mean 16.66 ms, p99 17.49; wrapper cost median pre 28 / upd 56 / post 5 us.
- v0.25: kernel notification fallback (rc=0 but invisible in-game; FPS 2 s toasts removed again in v0.26).
  User's own session on PID 3977 (110 s, 5576 frames): 60 fps, 5506/5576 frames 14-19 ms, 21 frames >19.5 ms;
  user: "stuttering seems better". R3 menu verified from the user's controller in the log: menu: open -> items
  1..3 -> Close view OFF -> ON -> settings saved -> closed; second open scrolled to item 18 -> item 1.
  => R3 menu input/logic works; only the on-screen feedback channel is missing.
- v0.26 (built + uploaded to /data/nexHEN/plugins/ttpc.elf, takes effect on next launch): writes
  /data/ttpc/menu.txt from the async I/O thread on every menu open/close/selection/adjust
  (active, sel, count, item, value, items=name=value|...); removes periodic FPS kernel toasts; "FPS overlay"
  menu item renamed "FPS panel" and now gates /data/ttpc/fps.txt writes; fps_overlay default 1.
- Local web UI :8791 now mirrors the R3 menu live: /api/menu (prefers menu.txt for v0.26, else reconstructs state
  from ttpc.log `menu: open/close` + `toast[kernel] ... TTPC menu N/18` lines for v0.25) and an "R3 MENU" panel
  polling every 500 ms (OPEN/closed, selected item + value, 18-item list with highlight). Works with PID 3977 now.
- Still open: true in-game overlay rendering (none found yet: system notifications dead in-game; ls.DebugOverlay /
  DebugDrawSystem strings exist in eboot but appear to be UI binding names, not a callable text overlay);
  HandleToggleInputMode skip-toggle (static RE: action 0xC0 "ToggleInputMode" registered at 0x3423e9d; dispatcher
  0x392bbf0 called only from 0xf2e4b1, returns bool; pressed 0xC0 falls through to vtable+0x70 handler - consumer
  not yet isolated), SetDefaultZoom (emulated), native FTB/beast/elemental detection (state.json only).

## 2026-12-28 ~19:10-19:15: v0.27 (ToggleInputMode skip-toggle hook) + v0.28 (3120-byte kernel toast retry)

- v0.26 staged in /data/nexHEN/plugins/ttpc.elf (19:09): /data/ttpc/menu.txt mirror + no periodic FPS toasts; web UI
  /api/menu prefers menu.txt (synthetic test passed: active=1 sel=2 count=18 Far zoom=10.00). Log-based mirror for v0.25
  validated against a real cut of the user's session log (ended at "Close zoom: 2.45 -> TTPC menu 2/18":
  active=True sel=1 item=Close zoom value=2.45 count=18).
- v0.27 (built 19:11, uploaded): upstream HandleToggleInputMode skip-toggle parity:
  * input cave (0x38bd3ae) arms g_skip_toggle_on when a ZoomIn/ZoomOut event (0x68/0x69) arrives while g_zero_zoom_on,
    L3 held (g_cave_l3_down, pad button 0x2) and raw valueA > 0.65 (VANILLA_DEADZONE) - i.e. L3+trigger = zoom gesture.
  * new entry hook at 0xf2e430 (14-byte prologue 55 48 89 e5 41 56 53 48 8b 05 2a 02 b4 07 verified in eboot):
    abs-jmp to cave ttpc_toggle_cave; cave records every event id (g_toggle_calls/last_id), counts 0xC0 events
    (ToggleInputMode, registered at 0x3423e9d with name string 0x80c342c) + pressed flag, and while the skip flag is
    armed swallows the next 0xC0 event (return 1 = consumed, clear flag); otherwise replays the 14-byte prologue with
    absolute slot load (g_toggle_slot_ptr = base+0x8a6e668, back = entry+14 = 0xf2e43e). Cave disassembly verified
    with objdump (mov (%rsi),%eax / cmp $0xc0 / push rbp.. / mov (%rax),%rax / jmp *g_toggle_back).
  * status line new fields: tc=<dispatcher calls> tid=<last event id> c0=<0xC0 events> c0p=<pressed> th=<skipped>
    ta=<armed>.
- v0.28 (built 19:12, uploaded): kernel toast struct corrected to the documented PS5 ABI 45+3075 = 3120 bytes
  (v0.25-v0.27 used 45+1024 = 1069; kernel returned rc=0 but nothing appeared). Boot toast "TTPC v0.28 loaded -
  hold R3 0.5s for menu" at install to check in-game visibility; if visible, menu feedback via kernel toast works.
- Game still running v0.25 PID 3977 (user playing, RP never started); v0.28 awaits a relaunch (kill+launch+inject).

## 2026-12-28 ~19:13: v0.29 (toggle skip returns 0x101; replaces staged v0.28)

- v0.29 built + uploaded (/data/nexHEN/plugins/ttpc.elf, 185616 bytes): toggle-input-mode cave now returns 0x101
  (the exact value 0x392bbf0 returns on its handled/pressed path, al=1) instead of 1 when swallowing a 0xC0 event;
  boot toast text "v0.29 loaded". Everything else identical to v0.28 (3120-byte kernel toast struct + hook 0xf2e430).
- Still awaiting relaunch: game runs v0.25 PID 3977 (user actively playing at 60 fps, no RP).

## 2026-12-28 ~19:14: static research while awaiting relaunch (v0.29 staged)

- TV-visible overlay research: PS5 jailbreak overlays that draw text over a running game without touching the game
  process exist as separate payloads that inject a module into SceShellUI and render with PS5 PUI (Mono) UI widgets
  (e.g. smoxa/ps5-new-overlay, 0xZ3n0x/orangehud, rawalakshay/fps-monitor-panel; they publish a state record under
  /system_tmp and a ShellUI module reads it). That is the realistic path to a TV-visible TTPC menu if kernel toasts
  stay invisible in-game, but it is a separate ShellUI payload project (risk: system UI crash) - documented as
  future work; interim = :8791 web mirror of /data/ttpc/menu.txt.
- GetFloorLevel / AdjustCameraZoomForPitch: upstream x64 pattern "E8 ?? ?? ?? ?? EB 11 33 C9" has 0 hits in the PS5
  eboot (also 0 for the loose "call within 20 bytes of EB 11 33 C9"); upstream only calls it in far view with
  UnlockedPitchLimitClipping when not close view/selector, so this remains unported (native collision handles far view).
- Native form detection: BEAST_RACE_GUID (27a5799e-...), ELEMENTAL_RACE_GUID (24dfab7b-...) and the WILDSHAPE_*/
  COL_RESONANCESTONE status names/strings do not exist in the eboot (text/binary forms all 0 hits); PS5 status IDs
  are runtime integers obtained via the status vtable getter (8 = SNEAKING), so mapping wildshape/unstable-bounds
  statuses needs live observation with a druid/status source (still blocked on user test).
- Web UI background server kept alive as a persistent job (http://127.0.0.1:8791, /api/menu + /api/fps verified 200).

## 2026-12-28 ~19:16-19:39: v0.29-v0.32 live (kernel toast TV feedback -> visible menu; L3 cursor-mode glitch fixed)

- v0.29 (PID 4134): user confirmed boot kernel toast VISIBLE on TV ("1. yes"): PS5 renders sceKernelSendNotificationRequest
  notifications as stacked top-left "Debug:" boxes (45+3075=3120-byte struct required). Dispatcher hook 0xf2e430 installed
  fine (toggle-input-mode hook: entry=... cave=... back=... slot=...), c0 events seen for L3 taps; status vararg bug found
  (fmax had no arg -> tc/tid/c0/c0p/th/ta shifted by one) fixed in v0.30.
- v0.30: (1) immersive_mode added to config.txt parser + save (it was JSON/preset-only; web checkbox was ignored);
  (2) status format fixed (fmax=(double)g_fps_max_ms added); (3) R3 menu now TV-visible: menu open sends ONE multi-line
  kernel notification with the full 18-item list + "> n." marker + values; each D-pad change sends a short one-liner;
  (4) first cursor-mode attempt used g_native_selector (inputController+0x20) which is ALWAYS 0 on PS5 retail
  (actionprobe: +20=0 in normal AND cursor mode) -> did not trigger.
- RP tests on v0.29/v0.30 proved the "glitchy L3" cause: L3 tap toggles native cursor mode ("Move To" cursor);
  with close view ON our selector logic forced desiredZoom=5.0/pitch 40/close FOV+offsets + anchor writes on the native
  cursor camera -> camera inside character then black screen; Circle closed cursor mode but plugin's own l3SelectorActive
  could desync if Circle closed another UI. Vanilla cursor mode (vanilla_far_camera=1, close_view=0) showed the proper
  result: default defs (55/0/0.8), dz=10, pitch 31.72, pulled-back view. Also discovered PS5 retail inputController+0x20
  is always 0, so cursor detection needs another signal.
- v0.31/v0.32 fix: cursor detection = g_l3_selector_active OR inputController+0x20 OR cam+0xC4/C8/CC == 0 for >=4 frames
  (cpos=(0,0,0) while native cursor mode is active, nonzero in close view; verified across v0.31 log transitions).
  While cursor mode active in exploration: close-view framing SUSPENDED (restore baselines 55/0/0.8, desired/current
  zoom -> far_zoom 10, pitch passthrough vanilla 31.72, no zoom/position lock, no anchor writes, native zoom events not
  zeroed); resumes close view on exit (RESUMED). Grep markers: "close-view framing SUSPENDED (cursor/selector mode",
  "close-view framing RESUMED".
  RP-verified v0.32 (PID 4531): L3 tap -> dz 10 / z160 10 / pitch 31.72 / defE (55,0,0.80) / cpos 0, clean cursor view
  (v32_l3_cursor.jpeg); Circle -> dz 2.50 / defE (40,.50,.73) / cpos nonzero, close view restored (v32_l3_exit.jpeg);
  no black screen, crash.log 0 bytes, 60 fps. Note: holding L3 ~1s (+R2) opens the game's native radial wheel
  (Character Sheet/Spells/Items...): observed v32_l3r2.jpeg; that is a native L3-hold feature and conflicts with using
  L3+trigger as far-zoom modifier in far view (upstream's binding) - undecided whether to remap the far-zoom modifier.
- TV-visible R3 menu verified live with RP on v0.31/v0.32: R3 hold 0.7s -> full 18-item "Debug:" box top-left
  (v32_menu.jpeg, marker moves to "> 2. Close zoom = 2.50" after D-pad down; every change re-sends the full list so the
  top box is always current); Circle closes (toast "TTPC Menu closed"); /data/ttpc/menu.txt + web mirror :8791
  /api/menu track the live selection (active=true sel=1 Close zoom 2.50, then active=false after close).
  Config restored (close_view=1 close_zoom=2.50 far_zoom=10 immersive=1 vanilla_far=0 log_period=20 pad_verbose=0);
  RP stopped after tests (controller handed back).
- Skip-toggle hook (0xf2e430 + cave arming on ZoomIn/Out event with L3 held & raw > 0.65): cave arming counters ta=0
  in RP tests because RP r2=1.0 triggers apparently do not reach the game's ZoomIn/ZoomOut camera action events
  (zh/yh unchanged; real user controller sessions do generate them: user v0.29 session zh=1372). Also observed the
  native game usually does not emit a 0xC0 action event when L3 is pressed while R2 is held. Skip hook remains untested
  with a real controller (tc/tid/c0/c0p/th/ta now print correctly in status, e.g. c0=2 for two L3 taps).

## 2026-12-28 ~19:40-19:57: v0.33-v0.35 modal menu input isolation (game pad polling neutralized while R3 menu open)

- User: menu visible on TV now, but D-pad/Circle navigation also controlled the game (v0.32 screenshot v32_rep_dpads:
  game entered Jump/target mode + Jupiter banner while menu open).
- v0.33: swallowed ALL input events at dispatcher cave (0xf2e430 returns 0x101 while g_menu_block_asm) + zeroed
  xmm1/xmm2 in the UpdateCamera input cave + status mb= blocked count. RP test: mb incremented (11 events blocked) but
  game STILL reacted to D-pad (tc=0 on dispatcher = the D-pad actions do not go through 0xf2e430 at all; they are
  driven by the game's own pad polling).
- v0.34: found the game's pad read path: eboot GOT slot at offset 0x88b7928 holds libScePad scePadReadState
  (0x...f1a0); scePadRead not referenced. Patch that GOT slot to wrapper hook_pad_readstate: calls original and, while
  g_menu_block_asm, neutralizes the returned pad_state (buttons=0, sticks 128, l2/r2=0). Our own pad_poll calls the
  original function pointer directly (unaffected). v0.34 crashed (sig=11 addr=base+0x8bf8000): GOT scan range ran into
  the last ELF load (0x8bf5480+, dynstr/rela, unmapped/PROT_NONE after relocation). Fixed v0.35: scan only
  [0x85ec000, 0x8bf5000) -> readState match=1 patched=1, crash.log 0 bytes.
- v0.35 live test (PID 5085, RP):
  * normal: left stick 0.8s moves char root (42.11,18.48,-421.28 -> 41.52,18.48,-419.58).
  * R3 hold open menu -> D-pad down x2 / right / left / up + left stick 1.0s while menu open: root stays exactly
    (41.34,18.48,-419.13), no Jump/target HUD, character does not move (pad neutralized), menu selection updates
    (v35c_menu_nav.jpeg top box "> 2. Close zoom = 2.50"), /api/menu active=true sel=1, mb=1, pg=1.
  * Circle closes menu -> no game side effect (v35c_menu_closed.jpeg "TTPC Menu closed" + close view intact);
    left stick 0.8s afterwards moves char again (40.71,18.77,-417.30). Frame pacing 60 fps, crash 0.
- Incidence: while testing v0.35, PS5 showed the in-game Mod Verification dialog at the main menu (triggered after the
  v0.34 crash / blind cross presses) and blind cross presses reduced modsettings.lsx to GustavX+ImpUI. Restored exact
  active profile from /tmp/modsettings_new.lsx (17 entries = GustavX + 16 mods, no MoveFaster) and finally used the
  dialog itself (D-pad down + Cross "Enable" on each of the 15 listed mods, then Triangle "Start Game") to re-enable all
  mods in-game. Verified both modsettings.lsx (download0/Mods/253256a0-.../ and temp0/PlayerProfiles/442210007/) now
  have 17 entries; loaded save cleanly; synced local BG3_Mods/modsettings_console.lsx to the correct 16-mod file.
  Lesson: never blind-press Cross on the PS5 main menu / mod dialogs; capture a frame first.
- Config restored (close_view=1 close_zoom=2.50 far_zoom=10 immersive=1 vanilla_far=0 log_period=20 pad_verbose=0);
  RP stopped; controller handed back. v0.35 running.

## 2026-12-28 ~20:00-20:08: v0.36 (menu keep-alive on TV + floor-safe up-look pitch limit)

- User feedback on v0.35: menu input isolation works ("seems better"); two issues: (1) the TV "Debug:" menu box disappears
  a few seconds after the last input; (2) camera clips through the floor when looking up. Also asked about a regular
  in-game mod menu / integration with the main-menu Mod Manager.
- Root cause floor clip: upstream pitch range is [-85, 85]; with the close-view camera low behind the character
  (cam_y ~= root.y - vert*H + zoom*sin(pitch), vert 0.74, zoom 2.5, root at head height) looking up below ~-12 deg
  puts the camera under the floor; at -49 deg the frame was fully black (v35_pitch0.jpeg), at -20 deg floor cut the
  legs (v35_down3.jpeg). Upstream only runs AdjustCameraZoomForPitch (GetFloorLevel) in far view (not close) and the
  PS5 GetFloorLevel is not located.
- v0.36 fix: dynamic floor-safe up-look limit in pitch_control (close view only):
  sin(pmin_eff) >= (0.25 - (1 - vert)*H) / zoom, vert = close_vert + crouch + runVert, H = g_char_raw_height,
  zoom = close_zoom + run_zoom; H default 1.9 if unavailable. Defaults: rhs = (0.25 - 0.26*2.04)/2.5 = -0.112 ->
  pmin_eff ~= -6.4 deg (pitch stops around -5.2 with interp). RP-verified: R2 held 0.6s/0.9s repeatedly -> pitch stops
  at -5.19 and never goes lower; frame v36_chk2.jpeg = clean low-angle view at the clamp (character fully visible,
  no floor cut); previously -20/-49 clipped/black. Higher vert offsets / smaller zoom automatically allow more up-look.
- v0.36 menu keep-alive: while g_menu_active and no input for 1.8 s, menu_feedback_open() re-sends the full 18-item
  list so the newest "Debug:" box at top never expires; each re-send archives an older box below (they expire on
  their own). RP-verified: menu box still on screen after 6.8 s / 10 s idle (v36_keepalive_clean.jpeg, v36_keepalive2.jpeg).
- Note from RP tests: holding R2 via Remote Play >~0.7 s opens the game's native radial wheel (Character Sheet / Spells /
  Items / Quicksave...), likely the native trigger-hold wheel; Circle closes it. Not reproduced as a mod bug; watch for
  it with the real controller (if holding R2 to look up opens the wheel, remap/block it).
- Mod Manager question: PS5 BG3's main-menu Mod Manager only manages mod paks/load order; MCM-style settings menus
  require BG3 Script Extender (PC only). True integration would need hooking Larian's UI or a separate SceShellUI
  PUI overlay module. Interim: R3 notification-box menu (now persistent) + web UI :8791.
- State: PID 5218 running v0.36 (GOT hook readState match=1 patched=1), config restored (close_view=1 close_zoom 2.50
  far_zoom 10 immersive 1 vanilla_far 0 log_period 20 pad_verbose 0), 60 fps, crash.log 0 bytes, RP stopped
  (session 113). Mod profile stays at 17 entries (16 mods + GustavX).

## 2026-12-28 ~20:09-20:13: v0.37 (full look-up restored; floor avoidance by camera-root lift instead of pitch clamp)

- User rejected v0.36 pitch clamp ("you have stopped me from being able to look up"): up-look must stay free, floor
  clipping has to be avoided by moving the camera, not limiting pitch.
- v0.37: pitch range back to full [-85..85] (pmin_eff clamp removed). Floor avoidance in post_update position-lock:
  camera height model cam_y ~= root.y - vert*H + zoom*sin(pitch), floor ~= root.y - H; when looking up would put the
  camera below floor+0.30 m, lift the camera root (outv[1] += floor_lift, written into CAM_ROOT/UNK_ROOT_A/B) by
  need = 0.30 - (1-vert)*H - zoom*sin(pitch) (clamped 0..6, smoothed 12/s, reset on close-view OFF). The camera stays
  ~0.3 m above the floor and keeps tilting up to -85 deg. New status field fl=<floor_lift>.
- RP-verified v0.37 (PID 5336): pitch 8 -> -30.8 (fl 0.91, root y 18.48->19.39) -> -65.3 (fl 2.03) -> -84.85
  (fl 2.26, root y 20.74). Frames: v37_up_mid1.jpeg (pitch -23.6, fl 1.02) clean upward view of character/ceiling, no
  floor cut; v37_up_max.jpeg (pitch -84.85, fl 2.26) clean straight-up view of the Nautiloid ceiling with character arm
  in foreground - no black screen, no floor clip. Pitch back to ~0/21 with right stick down: fl returns to 0, root y
  18.48. crash.log 0, 60 fps, config sane (close_view=1 close_zoom 2.50 far_zoom 10 log_period 20), RP stopped
  (session 114), mod profile still 17 entries.
- Note: during RP trigger tests holding R2 >~0.5-0.9 s repeatedly popped the game's native radial wheel (Quicksave/
  Quickload/Character Sheet...), even though pitch kept moving; likely an RP-specific/long-press native wheel. Using
  right stick up/down for the look-up test avoided it. Watch on the real controller.

## 2026-12-28 ~20:13-20:19: v0.38 (look-up vibration fixed via min horizontal camera distance; R2 hold radial suppressed)

- User on v0.37: look-up works (no floor clip) but "my character vibrates" when looking up; also confirmed "holding R2 opens
  the radial menu" on the real controller.
- Vibration cause: floor lift keeps camera at floor+0.3 m while the horizontal orbit offset zoom*cos(pitch) shrinks
  toward 0 as pitch -> -85 deg, so the camera ends up inside/at the character's lower body (v37_up_max/v37r0: arm/hand
  filling the frame at pitch -84.8; near-vertical gimbal too). Logged fields were completely stable (pitch -84.8, fl 2.26,
  clipZ 3.5, rot constant) -> not a plugin oscillation, it is mesh near-plane/gimbal jitter.
- v0.38: pitch_control dynamic lower bound in close view: keep horizontal camera offset >= 1.0 m ->
  pitch >= -acos(1.0/zoom); at zoom 2.5 => -66.4 deg (pitch_min_deg stays -85 in config; floor lift still active).
  RP-verified: R2 hold -> pitch stops at -65.9 (fl 2.05, root y 20.53); frame v38_clean2.jpeg = clean steep upward view
  of the Nautiloid ceiling, character no longer in/against the camera; v38_moved.jpeg similar after walking.
- R2 hold radial wheel: game's native hold-R2 wheel is triggered by the game's own pad polling, not 0xf2e430 (tc stayed
  16 during R2). v0.38 extends the GOT pad wrapper: when our trigger remap owns L2/R2 in gameplay
  (trigger_pitch && !cursor_mode && (close view active || (pitch unlocked && !vanilla_far))), the pad state returned to
  the game has L2/R2 analog = 0 and button bits 0x100|0x200 cleared (our own pad_poll still reads the real original
  function pointer, so pitch/far-zoom still work). Timestamped g_block_triggers_ts: auto-releases after 0.5 s without
  UpdateCamera (pause/UI menus). New status field bt=1 when active.
  RP-verified v0.38 (PID 5454): R2 held 1.6 s -> pitch climbs to -65.7, NO radial wheel opens (v38_moved.jpeg), left
  stick still walks (root 42.11,18.48,-421.28 -> 41.82,20.53? xy moved, z -420.42), R3 menu still opens with input
  block + keep-alive + values (v38_menu.jpeg), 60 fps, crash.log 0.
- Config restored (close_view=1 close_zoom 2.50 far_zoom 10 log_period 20 pad_verbose 0 immersive 1); RP stopped
  (session 116); mod profile intact (17 entries).

## 2026-12-28 ~20:14-20:54: v0.42-v0.45 (triggers native again; up-look floor lift margin 0.30->0.85 m; jitter investigation)

- User feedback: right stick already pitches -> triggers (L2/R2) should not be remapped to pitch; holding R2 opens native radial
  wheel and its suppression removed access to radial/character menu; look-up floor lift still jitters (only visible on the
  character, from ~mid pitch upwards i.e. whenever floor_lift > 0), turning Position Lock off removes jitter but floor
  clip returns.
- v0.42: trigger_pitch default -> 0 (config trigger_pitch=0); triggers pass natively again (bt=0), so R2 hold opens the
  native radial/character wheel (v42_r2.jpeg, v45_r2.jpeg) and right stick pitches. Also tried floor avoidance via
  dynamic DEF_VERT_MULT reduction and pitch limit at vert=0 (~-44 deg): native camera does NOT honour the vert change as
  hoped (camera went dark/under floor at -26..-44 deg, root y dropped to ~17.0); reverted.
- v0.43: back to v0.38 root lift + native diagnostic line (nat #...) logging cam fields before our post writes while
  log_period<=1. Found apply_close_view_defs still reset g_cur->floor_lift=0 each pre_update (leftover from v0.42), so
  the smoothing only produced ~18% of the lift (fl 0.20 instead of 1.10) - fixed in v0.44. At that reduced lift native
  zA (currentZoomA 0x54) alternated 2.975/2.982 every frame; with full lift (v0.44/45) zA/zB/dz/z160/rot/p164 are all
  constant at steady up-look, so the visible jitter is not a plugin-visible oscillation.
- v0.44/45 hypothesis: with margin 0.30 m (v0.37-41) the lifted camera sat only ~0.3 m above the organic Nautiloid
  floor and grazed floor geometry / feet colliders while looking up -> visible jitter on the character. v0.44 raised the
  margin to 1.0 m (clean upward views: v44_mid_clean -2.7 deg, v44_max_clean -65.6 deg, fl 2.73); v0.45 set margin 0.85 m
  = zero lift at default pitch 8 framing (baseline clearance ~0.89 m) -> normal close view unchanged (fl 0.00 at pitch 8,
  defE 40/0.50/0.73). RP-verified v0.45 (PID 6375): pitch 8 -> -65.2 via right stick (fl 2.55, root y 21.03), clean
  steep upward ceiling view (v45_up.jpeg); R2 hold 1.0 s opens native radial wheel (v45_r2.jpeg), bt=0; 60 fps, crash 0.
- Incident: after the failed relaunch at 20:39 the Mod Verification dialog appeared again at 20:41 (all mods except ImpUI
  listed as disabled even though modsettings.lsx had 17 entries). Re-enabled all 15 mods via the dialog (dpad_down+cross
  x15, triangle Start Game) and loaded fine; both modsettings.lsx remain 17 entries.
- Config: close_view=1 close_zoom 2.50 far_zoom 10 log_period 20 trigger_pitch=0 position_lock=1 immersive=1
  vanilla_far=0; RP stopped (session 124). v0.45 running; awaiting user jitter check.

## 2026-12-28 ~20:55-21:04: v0.46 (look-up zoom pull-in coupled to floor lift; jitter fix confirmed by user)

- User confirmed v0.45 jitter fix ("jitter seems fixed") but: when looking up the camera pulls away from the character
  model (immersion loss) -> wants camera to pull in closer while keeping the 0.85 m floor clearance.
- v0.46: coupled lift + zoom pull-in: effective zoom = base_zoom - k*lift, k = 0.5 (clamped >= 1.0), solved together
  with the floor lift: lift = (C - base*sin p) / (1 - k*sin p), C = 0.85 - (1-vert)*H. The camera stays 0.85 m above
  the floor while its orbit distance shrinks toward the character as pitch goes up; zoom_lock targetZoom subtracts
  0.5*floor_lift (written to desiredZoom/currentZoom_160 each frame).
- RP-verified v0.46 (PID 6493/6494): pitch 8: fl=0 dz=2.50 (unchanged). Pitch -22.04: fl=1.05 dz=1.98 (v46_a.jpeg:
  character close at bottom center, clean view up, no floor cut). Pitch -51.92: fl=1.63 dz=1.68 (v46_b: character shoulder
  + sword at bottom, ceiling/room clean). Pitch -65.45: fl=1.77 dz=1.61 (v46_c: close over-shoulder view up, character
  visible at bottom, clean ceiling, no clip/black). 60 fps, crash.log 0, bt=0; R2 hold opens native radial wheel
  (verified v45_r2). Config: close_view=1 close_zoom 2.50 close_fov 40.00 far_zoom 10 log_period 20
  trigger_pitch=0 position_lock=1 immersive=1 vanilla_far=0; RP stopped (session 125); mod profile 17 entries.

## 2026-12-28 ~21:05-21:10: v0.47 (closer look-up framing without dynamic zoom; jitter stays fixed)

- User on v0.46: wants camera to pull in even closer so more of the character model stays in frame while looking up;
  jitter is back.
- Diagnostic v0.46: at steady up-look all native/plugin fields constant (zA/zB 3.5, dz status 1.64, fl 1.71); the jitter
  returned because v0.46 changed desiredZoom/currentZoom_160 dynamically with floor_lift (coupled zoom pull-in), unlike
  jitter-free v0.45 which kept zoom 2.5 constant. So: keep zoom constant again and do the pull-in by shifting the
  camera root HORIZONTALLY toward the character instead.
- v0.47: lift formula back to v0.45 (margin 0.85, base zoom 2.5 -> zero lift at pitch 8, clearance 0.85 m while looking
  up = no floor graze/jitter). Remove zoom_lock pull-in (dz stays 2.50). In the position lock block, while lift > 0:
  rot_h = normalized (rot.x, rot.z) from cam+0x70/0x78; s = 1.2*lift clamped so horizontal distance d0 - s >= 0.70 m
  (d0 = 2.5*|rot_h|); write root/unkRoots shifted by -s*rot_h (root moves forward past the character, camera comes
  closer horizontally; camera height/clearance unchanged).
- RP-verified v0.47 (PID 6611): pitch 8: fl=0 dz=2.50 root=droot (unchanged). pitch -21.96: fl=1.24 dz=2.50
  root=(41.60,19.72,-419.88) vs droot=(42.11,18.48,-421.28) (shift ~1.5 m toward camera direction) -> v47_a.jpeg:
  character large bottom-center (head/shoulders/sword fill bottom third), room visible above, clean. pitch -51.87:
  fl=2.27 dz=2.50 -> v47_b.jpeg character head/shoulders/sword bottom-left, ceiling clean. pitch -65.30: fl=2.58
  dz=2.50 -> v47_c.jpeg. No floor clip/black, 60 fps, crash 0, bt=0. Config restored (close_view=1 close_zoom 2.50
  close_fov 40 far_zoom 10 log_period 20 trigger_pitch=0 position_lock=1 immersive=1 vanilla_far=0); RP stopped
  (session 127); mod profile 17 entries.

## 2026-12-28 ~21:12-21:18: v0.48/v0.49 (jitter root-caused to v0.46 dynamic zoom & v0.47 horizontal root shift; pure vertical lift + lower clearance + up-look cap)

- User on v0.47: jitter still there; does not want pull-in anymore; wants camera a little lower so character stays in frame
  when looking all the way up (currently almost fully out of frame).
- Jitter attribution from the version history + user reports: v0.45 (pure vertical root lift, constant zoom 2.5, margin
  0.85) = jitter fixed; v0.46 (coupled dynamic zoom pull-in, desiredZoom/z160 changing with lift) = jitter back;
  v0.47 (constant zoom + horizontal root shift for pull-in) = jitter still there. Both extra mechanisms removed in v0.48.
  Steady-state logs could not show the jitter (all fields constant), so the causation is from these A/B user results.
- v0.48: pure vertical root lift (v0.45 code) with zoom constant 2.50; margin lowered 0.85 -> 0.55 m so the camera sits
  0.55 m above the floor while looking up (zero lift at pitch 8: fl=0, defs 40/0.50/0.73). RP-verified frames at -20.6
  (character upper body bottom centre), -50 and -65 (character almost out of frame at bottom edge) -> pure lower
  clearance alone cannot keep the character in frame at steep up-look (geometry: head angle vs vertical FOV ~23 deg).
- v0.49: to keep the character in frame at max up-look without pull-in/dynamic zoom, cap the close-view up-look at
  -26 deg (pitch_control lim_char; reached -24.9 with interp; still 33 deg of up-tilt from the 8 deg centre).
  RP-verified v0.49 (PID 6847): hold stick up 1.1 s -> pitch stops at -24.9, fl=1.06, dz=2.50, root lifted 1.06 m;
  v49_maxup.jpeg = character head/shoulders/back/sword clearly in lower centre, room/ceiling above, clean, no floor
  clip. 60 fps, crash 0, bt=0. Config unchanged (close_view=1 close_zoom 2.50 close_fov 40 far_zoom 10 log_period 20
  trigger_pitch=0 position_lock=1 immersive=1 vanilla_far=0); RP stopped (session 129); mod profile 17 entries.

## 2026-12-28 ~21:28-21:50: v0.52 (upstream-faithful close zoom + mid-UpdateCamera AfterUpdateCameraZoom; root lift/pull-in/pitch caps removed)

- User directive after v0.50/51 experiments: stop guessing parameters; analyse the upstream PC source and the matching PS5 code path.
- Upstream analysis (src/Camera/PitchControl.cpp, Camera/CameraSettingsApply.cpp, Camera/CloseViewFraming.cpp, Hooks/CameraZoomHook.cpp, Hooks/CameraUpdateHook.cpp, RE/Camera.h + PS5 UpdateCamera disasm 0x38ba4b1..0x38babc2):
  * Upstream close-view look-up does NOT lift the root, pull in, or cap pitch: pitch -85..85 around the One-Euro filtered root at constant closeZoom.
  * Root cause of our "camera too far / character small / lift needed": upstream CameraSettingsApply.cpp overrides camera def zoom limits (exploration/alt minZoom 0.5, maxZoom 20, tact 10..50, alt 10..40; combat 1..15 with immersive). PS5 exploration minZoom is 3.50, so native UpdateCamera (0x38ba76d: max(desiredZoom, minZoom)) silently clamped close_zoom 2.50 -> 3.50. Our camera had been at 3.50 m, 1 m farther than PC (nat log dz=3.500 zA=3.500).
  * Upstream Hook_AfterUpdateCameraZoom runs INSIDE UpdateCamera after the zoom update (PS5 inlined: 0x38ba767..0x38ba952) and before camera position is computed (position = unkRootB(0x48) + rot(0x70..78) * currentZoomA(0x54), code at 0x38baa72/0x38baba3). In close view/selector it sets currentZoomA/B(0x54/0x58) = eased desiredZoom (tau 0.12 s). PS5 native zoom code: 0x54 = (min(0x64,0x68) <= desiredZoom) ? 0x68 : 0x58 (collision-limited vs smoothed desired). Our v0.14 emulation wrote 0x54/0x58 in post_update (after the frame transform) which fought the spring -> v0.20 dropped the writes; v0.52 moves them to the correct mid-function site.
- v0.52 changes:
  * new hook 4 at 0x38ba9c1 (19-byte site: mov rcx,[rsp+0x10]; mov eax,[rcx+0x2c]; mov [rcx+0x20],eax; mov rax,[rcx+0x24]; mov [rcx+0x18],rax) -> abs jmp to ttpc_after_zoom_cave: saves flags/GPRs/xmm0-7, calls ttpc_after_zoom_update(cam), replays the 19 bytes, jumps back 0x38ba9d4.
  * ttpc_after_zoom_update: upstream CameraZoomHook floor-clip half: if close view mode (g_active && !action_suspend && !combat/TB/tactical) or selector active with view applied: ease floor_clip_eased_zoom toward cam+0x5C desiredZoom (tau 0.12, dt=g_pre_dt clamp 0..0.1), write 0x54 and 0x58; else track floor_clip_eased_zoom = 0x54; reset -1 on vanilla far. Post-update block keeps selector anchor easing only.
  * apply_close_view_defs: apply upstream zoom limits (exp/alt/b3 0.5..20, tact 10..50, alt 10..40; combat 1..15 when immersive) - restored from baselines via restore_baselines().
  * post_update position lock: removed floor_lift + horizontal pull-in (fl always 0, root/unkRootA/B = One-Euro filtered desiredRoot only).
  * pitch_control: removed -45 lim_char and 1.0 m horizontal-distance clamp (pmin_eff = pitch_min_deg = -85).
  * status/version bumped to v0.52; scripts/rp_ready.py MARK updated.
- Deployed + injected PID 7162 (hook log: after-zoom hook site=0x75a7a9c1 cave=0x4f93cc162 back=0x75a7a9d4 prot 7->7). After launch Mod Verification dialog showed 16 rows (ImpUI + 15, one more than before): enabled rows 2..16 via dpad_down+cross, then scrolled to top and enabled ImpUI (16/16 green checks, Start Game enabled), loaded save (accepted tamper warning), dismissed "(1/3) Adjustable Party Limit successfully installed" popup (cross x3).
- Live verification (RP session 131, stopped after test): status clipZ=2.50, zA/zB 2.50, dz=2.50, root=droot unlifted (42.11,18.48,-421.28), pitch 8 -> -15.1 -> -24.1 -> -33.2 via right stick up, sharp & stable (60 fps, crash.log 0 bytes). Frames: v52_base_clean.jpeg (pitch 7.5), v52_up15_clean.jpeg (-15.1), v52_up25_clean.jpeg (-24.1), v52_up33_clean.jpeg (-33.2): character large & low in frame, back/head/sword prominent, environment visible above, camera sitting near the floor - matches the PC reference framing. At -65.6 (v52_up_e.jpeg) the frame is black: with root 1.47 m above floor and zoom 2.50 the camera drops below the floor past ~-36 deg (same geometry as upstream close view, which overrides collision zoom); PS5 has no GetFloorLevel/AdjustCameraZoomForPitch. Pitch left at -33.2 (clean up-look) at handoff; RP stopped (session 131), controller handed back.
- Fresh-eyes review of full upstream tree (BootstrapServer.lua, BootstrapClient.lua, Settings.cpp, HoldToggleInput.cpp, ControllerInput.cpp, CharacterStateProbes.cpp, ActionModeSuspend.cpp, CloseViewToggle.cpp, CameraInputHook.cpp, CameraPitchHook.cpp, CameraUpdateHook.cpp, CameraZoomHook.cpp, CameraSettingsApply.cpp, CameraModeQuery.cpp, PitchControl.cpp, CloseViewFraming.cpp, Utils.cpp, camera_math.h) - discrepancies still open for 1:1:
  1. BootstrapClient.lua runtime behaviour has no PS5 equivalent: GameCameraBehavior recenter after select-mode exit (500 ms window, target = trigger + 0.75 m, drift > 0.3 m) and after combat action phase/input lock (0.5-3 s windows); combat focus tracking (populate behavior.Targets[1] = Target or Trigger while SelectMode or CombatFocusTrackingEnabled); live client_state.json bridge (SelectMode/InputControllerActive/EnemyTurnActive); preset picker/MCM.
  2. BootstrapServer.lua auto-detection: FTB via IsInFTB/IsInTurnBasedMode components on a ClientControl entity (700 ms clear debounce, 2 s resync); beast/elemental race GUIDs; WILDSHAPE_* per-form zoom/vert push table; planar ally template push table (Cambion/Deva/Djinni); COL_RESONANCESTONE_BUFF unstable bounds. Port only reads manual state.json flags.
  3. Far-view floor clipping (AdjustCameraZoomForPitch + GetFloorLevel, UnlockedPitchLimitClipping) still unported (PS5 GetFloorLevel not located).
  4. CloseViewFraming.cpp cast blend (lines 519-559) applies whenever character && camera && immersive mode, NOT gated on close view: in far view aiming should blend zoom 10 -> cast zoom 5.0, FOV 55 -> 40 (exploration) / 50 (combat action) and vert offset 0.7*ratio+crouch, then blend back. Port gates this block on g_active (close view only) -> far-view aim cast blend missing.
  5. Zoom limits: upstream SetCameraSettings applies them at settings load/change and they persist in far view too (restored only while VanillaFarCamera active); port v0.52 applies only while close view framing active and restore_baselines() reverts to vanilla 3.5/12 when close view off -> far view L3+trigger range differs (port 3.5..12 vs upstream 0.5..20).
  6. far_fov (ZoomToggleFarFOV 55) loaded but never applied: upstream writes fovFar_88 = far_fov on exp/combat/current defs in far view; port restores captured vanilla fovFar.
  7. CloseViewFraming.cpp lines 219-234: on nativeCombatOrTB transitions while close view on, upstream resets desiredZoom/currentZoom_160 to farZoom (entering) or closeZoom (leaving) and SetActionModeSuspend(false); port has no prevNativeCombatOrTB transition block.
  8. ToggleCloseView: upstream refuses close-view ON while combat/TB/tactical (`!closeViewMode && IsCombatOrTurnBasedOrTacticalMode`); port hold-toggle toggles unconditionally.
  9. SetDefaultZoom hook (upstream preserves desiredZoom/currentZoom_160 across zone changes, kResetZoomOnZoneChange=false) not implemented on PS5 (close view re-locks each frame; far view manual zoom may reset on zone change).
  10. CameraUpdateHook dt smoothing: upstream uses median of last 5 frame dts then smoothedDt += (median - smoothedDt)*0.05; port only exponential smoothing of raw wall-clock dt.
  11. Far view controller zoom: upstream native trigger zoomDelta * ControllerZoomMult (0.5) with L3 held; port manual far_zoom_rate*controller_zoom_mult (8*0.5 units/s) because cave zeroes zoom events when pitch unlocked; rate/range not verified identical.
  12. Split-screen pad routing: upstream pad index from input events / playerId-1; port slot1->pad0 slot2->pad1 (untested with 2 pads).
  13. Real-controller checks pending: L3+trigger skip-toggle, far-view L3+trigger zoom, close-view toggle guard, combat flow (delayed targeting, action suspend, selector/anchor ease, combat action clamp), cursor mode.
  14. UI: PC MCM + IMGUI preset picker vs PS5 R3 kernel-toast menu + web UI; camera settings superset present, custom preset import not implemented on PS5 (built-in 8 presets present, plus port extras default/wide_angle).

## 2026-12-28 ~21:45-22:00: v0.53 (upstream parity batch) + ShellUI compact overlay spec/PUI reference

- v0.53 plugin changes (all mapped to upstream source lines):
  * CloseViewFraming.cpp 519-559 cast blend: removed g_active gate - runs whenever character && camera && immersive
    && !cursor_selector_mode && !vanilla_far; combatActionCamera still requires close view. Character probe now runs
    in every view (char_probe>0) so g_char/g_crouch/height ratio are available in far view.
  * CameraSettingsApply zoom limits extracted to apply_zoom_limits() and kept active outside close view too
    (0.5..20 exp/alt/b3, 1..15 combat in immersive; combat def baseline when not immersive); far view now applies
    apply_far_view_defs() every frame (CloseViewFraming.cpp 420-447): exploration fovClose 55/combat combat_fov,
    fovFar_88 = ZoomToggleFarFOV (was loaded but never written), horiz/vert defaults from baselines + zoom limits.
  * ApplyZoomToggleCameraOverrides 219-234 nativeCombatOrTB transition: entering native combat/TB/tactical while
    close view on -> desiredZoom/currentZoom_160 = far_zoom + set_action_suspend(false); leaving -> close_zoom;
    per-slot prev_native_combat_or_tb/prev_native_cb_init.
  * ToggleCloseView guard: hold-toggle refuses to enter close view while is_combat_tb_tactical (logs blocked).
  * CameraUpdateHook position lock dt: median of last 5 frame dts (per-slot dt_hist[5]) then smoothedDt +=
    (median - smoothedDt)*0.05 (was exponential on raw dt).
  * reload_all last-writer-wins: defaults <- config.txt <- settings.json, then active preset file only if its mtime
    is newer than settings.json (overlay edits to settings.json now always take effect; R3/web preset selections
    still win until the next settings.json edit). Active preset name is only registered when it is actually applied.
- Built + deployed PID 7296, hooks all installed incl after-zoom 0x38ba9c1. No Mod Verification dialog this launch
  (profile persisted enabled); tamper warning accepted; "(1/3) Adjustable Party Limit" popup dismissed (cross x3).
- RP verification (session 132, stopped after test; crash.log 0 bytes; RP handed back):
  * close view ON: dz/z160/clipZ 2.50, pitch 8, defE (40.00, 0.50, 0.73) - unchanged v0.52 framing.
  * Square hold 450 ms -> close_view OFF: status cv=0 dz=10.00 z160=10.00 clipZ=10.00 pitch 39.81,
    defE (55.00, 0.00, 0.80) (far FOV 55 + exploration defaults applied), frame v53_far.jpeg normal overhead far cam.
  * far view L3+R2 (r2=1.0) 1.7 s: log "far zoom (L3+L2/R2): ... range 0.5..20.0", dz 10.00 -> 5.19, zA 5.79
    (zoom limits active in far view; previously range 3.5..12.0); frame v53_farzoom2.jpeg.
  * Square hold -> close view ON again: cv=1 dz=2.50 z160=2.50 clipZ=2.50 defE (40.00, 0.50, 0.73) (v53_back.jpeg).
  * Overlay data contract live test: FTP-write /data/ttpc/settings.json {"ZoomToggleCloseValue": 2.75} -> within 2 s
    status dz=2.75 z160=2.75 (hot reload via settings.json even with active_preset.txt present); deleting settings.json
    restored dz=2.50 from config.txt. Live pitch left at 8, close view ON, RP stopped.
- UI track (per user concept proposal): wrote docs/SHELLUI_OVERLAY_SPEC.md (compact bottom-centre one-row PUI strip,
  layout/opacity 1080p+4K scale, states CLOSED/OPEN_FULL/OPEN_HINT, L3+R3 600 ms open/close + input capture lease,
  D-pad nav, Cross preset cycle, Circle close, idle fade 4 s -> hint pill, declarative rows.json schema with 25 rows
  covering the 28 MCM camera settings + preset row, settings/preset atomic read-write flow, fail-closed host rules,
  console test plan) and reference implementation shellui_overlay/ (rows.json, overlay_model.h/.cpp with JSON
  parser + atomic store + state machine, pui_overlay.h/.cpp PUI/Mono Game-scene RootWidget widget layer,
  main.cpp ShellUI worker loop with weak host seam ttpcov_host_resolve_mono / pad_read / pad_capture_acquire,
  Makefile, README). Host model tests pass (`make -C shellui_overlay host-test`: 25 rows, presets, clamps, idle
  hint/wake, atomic writes). PUI payload not injected on console in this session (ShellUI safety, fail-closed defaults).

## 2026-12-28 ~22:00-22:15: v0.54 (active_preset marker mtime rule) + overlay payload build + web UI MCM channel

- v0.54: fixed reload_all last-writer-wins to compare the **active_preset.txt marker mtime** against settings.json
  (v0.53 compared the static preset file mtime, which would ignore an R3/web preset pick whenever settings.json had
  been written later). Rule: settings.json loaded first; if active_preset.txt names a valid preset (!= "default") and
  the marker mtime >= settings.json mtime -> preset applied over it; manual edits write settings.json + marker
  "default" so settings always win afterwards.
- Deployed PID 7414, all hooks installed (after-zoom 0x38ba9c1 etc.), no Mod Verification dialog.
- Live verification (RP session 133 stopped afterwards, handed back; crash.log 0 bytes, 60 fps):
  settings 2.75 -> dz 2.75; marker hellblade (newer) -> dz 2.20 defE (38.00,0.56,0.72); settings 3.10 (newer) ->
  dz 3.10 defE (40.00,0.50,0.73); marker "default" -> stays 3.10; delete settings -> config 2.50.
  Log shows 4 "settings reloaded" lines (settings, preset hellblade, settings, settings).
- ShellUI overlay reference now actually compiles: `scripts/overlay-build.sh` runs inside the SDK container with the
  ps5-payload-sdk v0.43 release zip (has libc++): output shellui_overlay/bin/ttpc_overlay_payload.elf (628864 bytes,
  ELF PIE, entry 0x1260 = _start; main.cpp defines _start -> ttpc_overlay_payload_main; Makefile note: pinned Docker
  SDK has C headers only and cannot build STL, needs libc++ SDK). Host model tests still pass (`make host-test`).
- Web UI (:8791, restarted PID 54970) gained the MCM settings.json channel mirroring the overlay rows:
  GET /api/mcm_state, POST /api/mcm_save {values} (writes settings.json preserving unknown keys, legalizes/clamps per
  row min/max/step, resets active_preset.txt to "default"), POST /api/mcm_preset {name} (copies preset 16 fields into
  settings.json + marker). Live verified: save CloseZoom 2.65/FOV 41 -> dz 2.65 defE (41.00,0.50,0.73);
  preset hellblade -> dz 2.20 defE (38.00,0.56,0.72); cleanup delete settings + marker default -> dz 2.50.
  This is the phone/PC editing fallback matching the ShellUI overlay data model.
- Remaining open (unchanged): far-view GetFloorLevel/AdjustCameraZoomForPitch floor clip, SetDefaultZoom hook
  (zone change zoom preservation), Lua-side GameCameraBehavior recenter/focus tracking + live client state, native
  FTB/wildshape/planar detection, real-controller checks (L3+trigger skip, far L3+trigger, combat flow), split-screen
  pad routing, ShellUI payload injection on console (needs host glue + pad capture lease).

## 2026-12-28 ~22:02-22:40: v0.55/v0.56 (PS5 SetDefaultZoom located + hooked; input-id telemetry; live zone-transition verification blocked)

- Located the PS5 `SetDefaultZoom` equivalent by scanning the eboot for paired stores to cam+0x5C/currentZoomA and
  cam+0x160/currentZoom_160: function `0x387d5c0` picks the default zoom from the camera definition and writes it to
  cam+0x5C and cam+0x160 at `0x387d7b7/0x387d7bc`. Its only call site is `0x38bd5a4` inside UpdateCamera (call
  `0x387d5c0`; `0x38bd5ac` call `0x387d7d0`; `0x38bd5b1` jmp `0x38bdd2b`) matching the upstream call-site pattern
  `call SetDefaultZoom; call X; jmp`. The handler is reached for input id 0x61, registered as input action
  `CameraCenter` (action registration at 0x3420180, string at 0x81107a4 "CameraCenter"; PC default bindings are
  Home/Middle Mouse, BG3 controller default `"CameraCenter": []` -> no controller binding; the game fires it
  internally on area/character changes).
- v0.55: hook 5 at callee entry `0x387d5c0` (14-byte prologue 55 48 89 e5 41 57 41 56 53 50 48 8b 47 28 -> trampoline
  copy + abs jmp back to 0x387d5ce) wrapping with `hook_set_default_zoom(ctx)`: cameraObject = *(ctx+0x20), save
  desiredZoom (cam+0x5C), call original via trampoline, then restore desiredZoom + currentZoom_160 = saved unless
  VanillaFarCamera is active (upstream Hook_SetDefaultZoom, kResetZoomOnZoneChange=false). Logs
  "SetDefaultZoom preserve: zoom %.2f (native reset would be %.2f) ...".
- v0.56: camera input-id telemetry in the input cave (g_cave_last_id/g_cave_event_count -> status cid=/cev=) used to
  prove real camera event ids: right stick Y -> 104 (0x68 ZoomIn), dpad -> 116/117/118/119, L1 -> 152, Square -> 134;
  R3/L3 produce no camera-loop events (L3 increments dispatcher c0/ToggleInputMode); L3+R3 combo opens BG3 photo mode
  (noticed and exited by relaunch).
- Live status: v0.56 PID 7887 running close view ON, dz 2.50, pitch 8.26; RP stopped; crash.log 0 bytes. Hook install
  verified in log (`SetDefaultZoom hook: entry=base+0x387d5c0 tramp=... wrapper=... prot 7->7`).
- Live zone-transition check of the preservation (far-view manual zoom 4.73 -> area transition) NOT completed: the
  only available save is the Nautiloid start (solo level-1 character, no character switch; fast travel disabled;
  R2 camp wheel selection via RP could not be driven with one InputReq because r2+right in the same call does not
  open the wheel; overlapping rp_input calls replace the held R2; quickload of the same-area save did not invoke
  SetDefaultZoom). Needs either a user-run zone transition (e.g. R2 wheel -> Go To Camp) or reaching the Nautiloid
  helm/another area via controller; the debug telemetry cid/cev is in v0.56 status for that check.

## 2026-12-28 ~22:40-23:00: v0.56 far-view input investigation (zoom leak not reproduced; SetDefaultZoom live check still user-assisted)

- Per-frame status (log_period=1 via web UI /api/save, restored to 20 afterwards) on PID 7886/7887 v0.56:
  * close view ON, right stick up 150 ms: pitch 8.00 -> -13.07, dz/z160 stay 2.50, camera input counters unchanged.
  * far view (Square toggle, cv=0, dz=10.00, flags=0x67303408): right stick up 150 ms -> pitch 39.85 -> 24.82,
    dz/z160 stay 10.00 (no native zoom leak), right stick down/left/right 150 ms each -> dz stays 10.00, pitch
    24.82 -> 38.22 (plugin pitch control handles the stick; no native zoom events leaked). Earlier v0.56 session's
    dz 10.00 -> 6.21 reading was not reproduced on a fresh session with per-frame logging; camera input event
    counters (cid/cev/zh/yh) stayed constant during these stick tests (the plugin reads the pad directly for pitch).
  * triggers r2=0.7 / l2=0.7 for 250 ms in far view: no change (wheel threshold / short press); L3+R2 800 ms: dz
    10.00 -> 6.99 (manual far zoom rate 8 * 0.5 = 4/s, range 0.5..20.0), z160 follows, pitch unchanged.
  * Square toggle back: close-view ON, dz 2.50, pitch 8.06, defE back to close values; RP session 142 stopped,
    log_period restored to 20, crash.log 0 bytes, PID 7887 (game process 7886) in gameplay close view ON.
- SetDefaultZoom live zone-transition verification remains open: only save available is the solo Nautiloid start;
  quickload / Load Game reload and menu transitions did not invoke 0x387d5c0 (no preserve log); the R2 radial wheel
  cannot be driven through the RP input API in one call (r2 + right stick together does not open it; overlapping
  rp_input calls replace the held R2). Needs a user zone/area transition (R2 wheel -> Go To Camp or Nautiloid helm)
  with far-view manual zoom set; watch /data/ttpc/ttpc.log for "SetDefaultZoom preserve: zoom X (native reset Y)".
- Ruled out as triggers via live input-id telemetry (v0.56): CameraCenter (0x61) has no default controller binding
  ("CameraCenter": []), L3 emits only ToggleInputMode via dispatcher (no camera-loop id), R3 emits nothing (World
  Info), L3+R3 = photo mode.

## 2026-12-28 ~22:50: v0.57 far-view floor clip (AdjustCameraZoomForPitch) + user zone-transition test result

- v0.57 (PID 8045): far_floor_clip_update() called from ttpc_after_zoom_update for every frame that is NOT close
  view/selector (the close-view branch owns 0x54/0x58) when unlocked_pitch_clipping is on: upstream
  CameraController::AdjustCameraZoomForPitch logic (desiredCameraRootPos + cameraRotation*zoom, 0.01 steps down to
  min 0.5 until camera y >= floor + 0.1) using the camera object's ground pivot cam+0xC4..CC (y at 0xC8; zeroed in
  cursor mode) as the floor height source until PS5 GetFloorLevel is located. Logs "far floor clip: zoom X -> Y
  (floor pivot y=... root y=... rot.y=...)"; status clipZ shows the limited zoom. Built + deployed PID 8045
  (hooks incl SetDefaultZoom 0x387d5c0 installed). (Deploy relaunched the game while the user was mid-test - avoid
  game kills/relaunches while the user is at the console.)
- User zone-transition test (v0.57, log read only): user set far-view manual zoom with L3+R2 -> dz reached 0.50 then
  settled at 1.32, played on Nautiloid, then went to camp. Status root jumped at n=7820 from (-198.75,2.01,-1331.25)
  to (-845.41,9.56,-782.25) (Nautiloid -> camp) with dz=1.32 before and after (z160/clipZ 1.32) -> far-view manual
  zoom SURVIVED the area transition. However SetDefaultZoom preserve count = 0: this transition did not call
  0x387d5c0 (so the carry-over came from the game's own state, not from the hook). The hook remains installed for
  CameraCenter (no controller binding; PC Home/middle-mouse / internal events) and is untriggered by camp travel.
  Far floor clip log count also 0 (pitch stayed 13..19 deg, not steep enough to clip).
- L3+R2 while holding R2 opens the native radial wheel (trigger_pitch=0 keeps R2 native, by user request); manual far
  zoom still runs during L3+R2. Short L3+R2 pulses avoid the wheel; blocking R2 wheel while L3 is held would be a
  possible tweak if desired.

## 2026-12-28 ~22:55: v0.57 far-view floor clip refactor + host test; user confirmation caveat

- User: "nice, yeah no floor clipping either." Log check of v0.57 run: far floor clip log count = 0 and manual far
  zoom during the test was 1.32 (after holding L3+R2 down to 0.50 and back): with a 1.32 m orbit around a root
  1.5 m above the floor the camera stays above the floor even at -85 deg (1.5 - 1.32*0.996 = 0.19 m), so the new
  clip path was NOT exercised by that test - no clipping occurred simply because of the short zoom. Live exercise
  needs far zoom ~10 with pitch up (right stick up in far view at default zoom): clipZ should drop from 10 toward
  ~1.5 and log "far floor clip: zoom 10.00 -> ...".
- Refactor: far-floor-clip stepping moved to core/camera_math.h `ttpc::FarFloorClipZoom(desiredZoom, currentZoomB,
  rootY, rotY, floorY, &changed, minZoom=0.5, floorOffset=0.1, step=0.01)` (upstream PitchControl.cpp 160-202);
  plugin far_floor_clip_update() validates ground pivot (cam+0xC4..CC nonzero, fy/rooty plausible) and calls it,
  writing currentZoomA/B (0x54/0x58) when changed. No behavior change vs deployed v0.57 (same code, same version);
  dist/ttpc.elf rebuilt (186904 bytes).
- New host test host_tests/test_floor_clip.cpp: PASSED - pitch -45 deg zoom 10.00 -> 1.93 (camera y 17.115 >=
  floor+0.1 17.110, one more 0.01 step would clip); looking down untouched; root 0.5 m above floor clamps to 0.5;
  currentZoomB <= 0.5 early-return untouched; far pitch +40 untouched; skip-step grid with currentZoomB 9.375 matches.
- Still open: live exercise of far floor clip at zoom ~10/pitch up; PS5 GetFloorLevel still not located (ground
  pivot cam+0xC8 approximation used); SetDefaultZoom hook untriggered by camp travel (zoom carried by game state).

## 2026-12-28 ~23:00: v0.57 far-view floor clip LIVE VERIFIED

- RP session 144 (game was paused at pause menu in camp; UpdateCamera still runs behind the pause menu): toggled
  close view ON/OFF to restore far zoom 10.00 (cv=0 dz=10.00 z160=10.00 pitch=39.87 clipZ=10.00 z64/z68=50), then
  tilted far view up with the right stick:
  * pitch -0.61: clipZ 10.00 (above floor, no clip)
  * pitch -31.98: dz 10.00 z160 10.00, clipZ 2.83, zb 2.830, far floor clip log count 12 (first log
    "far floor clip: zoom 10.00 -> 9.00 (floor pivot y=8.56 root y=10.16 rot.y=-0.167) slot=1" ...)
  * pitch -54.31: clipZ 1.84, zb 1.840, log "far floor clip: zoom 10.00 -> 1.84 (floor pivot y=8.56 root y=10.16
    rot.y=-0.812) slot=1"; cam y = 10.16 - 0.812*1.84 = 8.666 = floor pivot 8.56 + 0.106 (>= +0.1 margin)
  * status still dz=10.00 (desired zoom untouched, upstream behavior), currentZoomA/B held at the clipped value.
- Frames v57_floor_a/b/c captured pause menu (game was paused), so no visual frame; numeric + log evidence above.
  After test pitched back to 7.34 deg (clipZ/native zb easing back toward 10), far view left as found, RP stopped
  (session 144), crash.log 0 bytes.
- Remaining: PS5 GetFloorLevel (using ground pivot cam+0xC8; works on flat camp/Nautiloid floors), SetDefaultZoom
  never observed firing (camp travel preserved zoom natively; hook installed for CameraCenter action), Lua-side
  GameCameraBehavior recenter/focus tracking + live client state, auto FTB/wildshape/planar detection, real-controller
  checks, split-screen routing, ShellUI host glue.

## 2026-12-28 ~23:10: v0.58 SetDefaultZoom hook LIVE VERIFIED via simulated CameraCenter event

- v0.58 adds a test-only hook: while /data/ttpc/sim_camera_center.txt exists (checked every 30 UpdateCamera calls in
  pre_update, default absent), the camera input cave rewrites an L1 event id (0x98) to 0x61 CameraCenter, so the
  game's real input handler (0x38bd48b -> 0x387d5c0 -> 0x387d7d0) runs on demand. No normal behaviour change when
  the marker file is absent. Built/uploaded/relaunched PID 8204, all hooks installed incl SetDefaultZoom 0x387d5c0.
- Live test (RP session 145, stopped after; crash.log 0 bytes; 60 fps):
  * far view (cv=0) default dz/z160/clipZ 10.00; L3+R2 900 ms -> dz=6.40 z160=6.40 clipZ=6.40 (R2 wheel opened
    and stayed open; closed with Circle before the L1 test - wheel open blocks gameplay camera input events).
  * marker file created, L1 pressed: status cid=97 (0x61 CameraCenter), cev 4->7, preserve count=2;
    log: "SetDefaultZoom preserve: zoom 6.40 (native reset would be 10.00) close_view=0 slot=1 flags=0x67303408";
    status stayed dz=6.40 z160=6.40 clipZ=6.40 (the vanilla SetDefaultZoom reset to 10.00 was overridden back to
    the saved 6.40 as upstream kResetZoomOnZoneChange=false). Hook/trampoline/restore logic confirmed end-to-end.
  * marker file deleted via FTP; Square toggle -> close view ON dz 2.50 pitch 8.06; RP stopped; cleanup complete.
- Note: real controller play has no CameraCenter binding (BG3 "CameraCenter": []), so the hook only matters if the
  game internally fires it; zone/camp travel in the earlier user test did not call it (zoom carried natively).

## 2026-12-28 ~23:20: v0.59 upstream NotifyPadIndexForPlayer / GetPadIndexForPlayer parity (staged)

- Input cave (camera input event site 0x38bd3ae) now captures inputEvent+0x06 pad index and the UpdateCamera current
  player id (-0xc8(%rbp) player + 0x38) into g_cave_last_pad / g_cave_last_pid on every camera input event.
- pre_update consumes that (pid, pad) before pad_poll/copy_pad_to_cur and applies it to the matching assigned slot
  via ttpc::AcceptPadIndex (0..3 only; rejects a pad index already claimed by the other slot) -> SlotState
  input_pad_index (initialized -1). copy_pad_to_cur now uses ttpc::ResolvePadIndex(input_pad_index, slot_fallback,
  g_pad_nhandles): captured pad index when valid, else playerId-1 (slot index), fallback pad 0 when not opened.
  Mirrors upstream CameraInputHook -> NotifyPadIndexForPlayer + ControllerInput::ResolvePadIndex (toggle/flip/pitch/
  zoom/selector reads now come from the captured pad per slot).
- Host test host_tests/test_pad_routing.cpp: PASSED (accept/reject/claim conflicts, range checks, fallback ordering,
  handle clamping, slot map). Plugin built: dist/ttpc.elf 187040 bytes, version v0.59, uploaded to
  /data/nexHEN/plugins/ttpc.elf for the next natural launch (running console process still v0.58; not relaunched to
  avoid interrupting the user). Live split-screen verification still needs two controllers (user-assisted).

## 2026-12-28 ~23:30: v0.60 ShellUI overlay host glue + capture lease handshake

- shellui_overlay/host_glue.h + host_glue_ps5.cpp implement the strong host seam:
  * Mono resolver: libmonosgen-2.0.sprx via kernel_dynlib_handle/dlsym (all 14 MonoApi entry points, fails closed
    and logs if any missing), mono_thread_attach(mono_get_root_domain()); PUI/AppSystem assemblies opened from
    /system_ex/common_ex/lib/ first then bare names.
  * Pad read: libScePad scePadGetHandle (foreground user IDs) + scePadReadState.
  * Capture lease: overlay writes /data/ttpc/overlay_capture.txt, waits up to 250 ms for
    /data/ttpc/overlay_capture_ack.txt (fail closed); release removes both.
- Plugin v0.60 (staged, not relaunched; running console stays on v0.59): polls the request file every 30
  UpdateCamera calls, neutralises the game pad while it exists (hook_pad_readstate/hook_pad_read +
  copy_pad_to_cur zero/neutral), creates the ack, logs "overlay capture: ON/OFF", removes ack on release.
- Overlay build fix: v0.43 libc++ SDK lacks kernel_dynlib_handle/dlsym; Makefile now links the pinned SDK's
  crt1.o (--allow-multiple-definition; our _start stays entry) + stub main for its unused CRT start.
  Built shellui_overlay/bin/ttpc_overlay_payload.elf: 689688 bytes, entry _start 0x1260, ttpcov_host_* and
  kernel_dynlib_handle/dlsym symbols present. host model test PASSED (rows=25 presets=2).
- Still not injected on console: requires a 14.42-capable ShellUI injector host (nexHEN/OnionHEN overlay loader);
  console test plan in docs/SHELLUI_OVERLAY_SPEC.md §8 remains user-assisted.
- Lease timing fix: plugin polls the request every 8 UpdateCamera calls (~133 ms); overlay waits up to 1000 ms for the
  ack (250 ms was shorter than the old 0.5 s plugin poll and would have failed closed). After release the plugin
  masks still-held buttons/sticks until the pad returns to neutral (spec 3.1). Plugin rebuilt (187136 bytes) and
  uploaded to /data/nexHEN/plugins/ttpc.elf (still not relaunched; console runs v0.59 PID 8321, crash.log 0).

## 2026-12-28 ~23:40: v0.61 native InputControllerActive (partial ScriptExtender client-state bridge)

- Located the native PS5 `ecl::InputController::Active` flag: inputController+0x18 (bg3se InputController layout:
  vtable + BaseController::Owner -> Active at +0x18, field_19 +0x19, MouseHoldTime +0x1c, IsInSelectorMode_M +0x20).
  Confirmed against live actionprobe telemetry logged earlier: ic=0x... +18=0x1 (decompiled PS5 camera code and the
  bg3se vendored header agree; +0x20 is IsInSelectorMode_M, not SelectMode, and is 0 on PS5 retail).
- v0.61 `find_snapshot_for_player`: client_state.json file snapshot still wins when present; otherwise a live native
  snapshot is synthesised with InputControllerActive = ic+0x18 (SelectMode/EnemyTurnActive remain 0 until the native
  `ecl::GameCameraBehavior` component address is found; header layout is known from vendored bg3se Camera.h:
  SelectMode/WasInSelectMode near +0x148/+0x149, Target/Trigger EntityHandles at start, Array<EntityHandle> Targets,
  TargetDestination/TargetCurrent vec3s). Status line now ends with `liac=<0|1|-1>`.
- PS5 eboot does contain ECS component type strings/type-name literals (ecl::GameCameraBehavior, eoc::ftb::IsInFtbComponent,
  eoc::TurnBasedComponent) and static component type-index words used by WorldView getters (e.g. 0x3137e1a.. calls
  0x6c05450 with [r14+0x2e8]); locating the EntityWorld singleton + component type id is the next static RE step.
- Built dist/ttpc.elf v0.61 (187136 bytes), uploaded to /data/nexHEN/plugins/ttpc.elf for the next natural launch.
  Console still runs v0.59 PID 8321 (not relaunched); crash.log 0 bytes; host tests unaffected.

## 2026-12-28 ~23:05: Stage 1 targeted script bridge complete (v0.62 native SelectMode / InputControllerActive / EnemyTurnActive)

- Static RE established that the PS5 camera object (`ctx+0x30`, our `cam` / RE::CameraObject) IS the
  `ecl::GameCameraBehavior` ECS component (size 0x258, static component type-index word at 0x89b3b80; camera systems
  iterate it with `imul ..., 0x258` at 0x38aedb1/0x38b608, query spec `TypeList<GameCameraBehavior, TransformComponent,
  CameraComponent>`; UpdateCamera 0x38b2513-0x38b2535 writes SelectMode/WasInSelectMode at cam+0x14C/+0x14D and passes
  SelectMode in `dl` to GetDefaultPitch 0x38e1210). EntityWorld = [0x899b418(EoCClient)] + 0x1a0 (UpdateCamera 0x38bd009),
  Storage = EntityWorld+0x2e8. GameCameraBehavior layout matches bg3se Camera.h for early fields: Trigger +0x00,
  Target +0x08, TargetDestination +0x24, TargetCurrent +0x48, PlayerInControl +0x144, IsPaused +0x146, TargetMode dword
  +0x148, SelectMode +0x14C, WasInSelectMode +0x14D (verified in UpdateCamera 0x38bf3c0 disassembly).
- v0.62 `find_snapshot_for_player`: file snapshot still wins; otherwise live native snapshot:
  * InputControllerActive = InputController+0x18 (ecl::InputController::Active)
  * SelectMode = GameCameraBehavior+0x14C (cam+0x14C)
  * EnemyTurnActive = (GameCameraBehavior.Target (+0x08) != 0)  [BootstrapClient.lua: behavior.Target and true or false]
  Status line gains `csel=` (SelectMode), `cwas=` (WasInSelectMode), `etgt=` (Target present), plus `liac=`.
- Built dist/ttpc.elf v0.62 (187240 bytes), uploaded to /data/nexHEN/plugins/ttpc.elf for next natural launch;
  console untouched on v0.59 PID 8321; crash.log 0 bytes.
- Lua helper remaining (later stages): GameCameraBehavior recenter/focus writes (Targets array, TargetDestination/
  TargetCurrent = Trigger transform + 0.75 m; combat action-phase windows) and auto FTB/wildshape/planar detection
  (ECS components eoc::ftb::IsInFtbComponent / ecl::status etc still need live probes with user saves).

## 2026-12-28 ~23:10: Stage 2 native recenter/focus tracking (v0.63)

- core/script_bridge.h + host_tests/test_script_bridge.cpp: BootstrapClient.lua math (TargetHasDrifted 0.75 m offset /
  0.3 m threshold, RecenterTarget, ActionRecenterFinished 500 ms / 3 s windows); host test PASSED.
- v0.63 update_script_bridge(cam, cam_ok, flags, now) runs in pre_update after update_action_mode:
  * SelectMode exit (WasInSelectMode && !SelectMode at cam+0x14D/+0x14C) opens a 500 ms recenter window.
  * Combat action-phase/input-lock window (camera_state CombatFocusTrackingEnabled/CombatActionPhase formulas,
    InputController+0x18 Active edge, PlayerInControl cam+0x144) with 500 ms/3 s timeouts.
  * DoRecenter: PlayerInControl=false (cam+0x144 byte), TargetDestination/Ccurrent (cam+0x24/0x48) = Trigger
    Transform.Translate + 0.75 m. Trigger handle cam+0x00 -> EntityWorld ([0x899b418]+0x1a0) storage
    [world+0x2e8] -> 0x6c05450(storage, handle, TransformComponent type word 0x89b4050 & 0x7fff), translate at
    TransformComponent+0x10.
  * Focus tracking: while focus enabled or SelectMode, Targets[1] = Target (cam+0x08) or Trigger (cam+0x00) when
    Array<EntityHandle> at cam+0x130 (ptr/cap@0x138/count@0x13C) is empty; only writes when capacity > 0.
  * Config key script_bridge=1 default (0 disables); logs recenter window starts/ends and trigger lookup failures.
- Built dist/ttpc.elf v0.63 (187240 bytes) and uploaded to /data/nexHEN/plugins/ttpc.elf for next launch; console
  still runs v0.59 PID 8321 untouched; crash.log 0 bytes. Live verification (liac/csel/cwas/etgt + recenter/
  focus logs) still needs a relaunch when the console is free (requires user coordination).

## 2026-12-28 ~23:30: live verification v0.63-v0.68 (R3 mod menu, native bridge, recenter, capture lease)

- Relaunched/injected several builds while testing (final: v0.68 PID 9029, crash.log 0 bytes, RP session 152 stopped,
  controller handed back; game left running in loaded save).
- v0.63 R3 menu live test: hold R3 0.9 s -> kernel toast "TTPC menu 1/18 D-pad: select/adjust, Circle: close" with all
  18 rows visible; D-pad down selected row 2 (Close zoom); right changed 2.50 -> 2.55 (menu.txt/log/config saved);
  left restored 2.50; Circle closed ("menu: settings saved to config.txt", menu.txt active=0). Frames:
  screenshots/rp/v63_menu_open.jpeg, v63_menu_adj.jpeg, v63_menu_closed.jpeg.
- Stage 1 native snapshot live: status now reports liac=1, csel/cwas/cwas transitions 1/1 during L3 cursor mode and back
  to 0/0 after Circle; etgt uses valid EntityHandle check (sentinel 0xffc0000000000000 is not a target) and is 0 in
  exploration; trig=0x180000100000a6b (valid character handle).
- Bridge debugging: 0x6c05450 is ImmediateWorldCache (ECB write/read changes) lookup, not committed storage; committed
  TransformComponent getter found at 0x356a4a0(out[3], world, &handle) (fast path via [world+0x210] storage table,
  fallback 0x6c05450; type word 0x89b4050, size 0x28). Trigger resolves to Character component via 0x1218ab0
  (chRes == g_char), and Transform translate = (41.771, 17.012, -421.402) for Trigger handle.
- Stage 2 live: L3 tap -> Circle logs "SelectMode exit -> 500 ms recenter window (trig=..., pos_ok=1)" and
  "recenter (select exit) trigger=(41.77,17.01,-421.40) -> target=(41.77,17.76,-421.40)"; recenter writes
  TargetDestination/TargetCurrent and PlayerInControl=0 during the 500 ms window, no crash, 60 fps. v0.68 removed the
  per-frame debug log spam (0 trigger-pos spam lines).
- Capture lease live (plugin side): creating /data/ttpc/overlay_capture.txt via FTP logs "overlay capture: ON", ack file
  exists (FTP 226); deleting request logs "overlay capture: OFF" and ack is gone (FTP 550). Actual ShellUI PUI overlay
  payload injection remains untested (needs a ShellUI host injector; overlay.log still 0 bytes).

## 2026-12-28 ~23:35: ShellUI PUI overlay finally starts in SceShellUI (first live boot)

- Built `host_loader/bin/ttpc_overlay_host.elf` (ps5-new-overlay / John Tornblom loader sources, GPL-3.0, embedding
  `shellui_overlay/bin/ttpc_overlay_payload.elf`) and sent it to port 9021. Loader found SceShellUI PID 58, mapped
  the 689776-byte payload, started the thread ("Overlay successfully injected into SceShellUI"), ShellUI stayed alive.
- Debug with minimal payloads: injected ShellUI thread can write `/user/data/...` (same files as `/data/...` for the
  game/FTP) and `/system_tmp/...`, but libc open on literal `/data/...` fails from that sandbox context -> overlay
  paths switched to `/user/data/ttpc/...` for ConfigPaths, overlay.log, host_glue logs and capture-lease files.
- Second finding: `kernel_dynlib_handle` from the injected ShellUI thread fails to find libmonosgen-2.0.sprx. Host loader
  now passes its PayloadBootstrapArgs (pre-resolved Mono symbols + libScePad handle 0x72) to `_start(arg)`; payload
  `ttpcov_set_bootstrap()` stores it; host_glue resolves all MonoApi entries + scePadReadState/scePadGetHandle via the
  bootstrap sceKernelDlsym pointer. Live log:
    ttpc_overlay: payload start
    host_glue: Mono resolved from bootstrap (handle=157 domain=881594000)
    ttpc_overlay: model rows=2 presets=8
    ready marker /system_tmp/ttpc_overlay_ready exists (FTP 226)
  (rows=2 = minimal fallback because /data/ttpc/overlay/rows.json was not installed yet; uploaded rows.json to
  /data/ttpc/overlay/rows.json.)
- Testing overlay open via RP L3+R3 hold was started in a background shell; results pending.

## 2026-12-28 ~23:55: ShellUI PUI overlay LIVE AND WORKING (first successful end-to-end test)

- Host loader (ps5-new-overlay injector, GPL-3.0) injects `shellui_overlay/bin/ttpc_overlay_payload.elf` into SceShellUI PID 9287
  using bootstrap args (pre-resolved Mono + libScePad). Fixes found live:
  * ShellUI sandbox writes go to `/user/data/ttpc/...` (same files as `/data/ttpc/...` in game/FTP); all overlay paths updated.
  * mono symbols must come from bootstrap, not kernel_dynlib_handle from injected thread.
  * `Sce.PlayStation.Core.Runtime.Diagnostics.CheckRunningOnMainThread` must be patched to `ret` (ps5-new-overlay
    parity) or calling PUI from the injected thread crashes ShellUI (system error CE-108262-9).
  * UIColor/UIFont are value types: `mono_object_new` -> `mono_object_unbox` -> compiled `.ctor(unboxed, ptr...)`.
  * Labels need transparent Panel cell containers for MarginLeft/Top positioning; direct root labels rendered at top-left.
  * libScePad in ShellUI: pre-resolved scePad* pointers from loader + scePadOpen fallback (getHandle/readState now
    return handle 59311106; pad polling works).
  * L3+R3 collided with BG3 photo mode: plugin v0.69 `g_overlay_guard` (when /system_tmp/ttpc_overlay_ready exists)
    swallows L3+R3 in game GOT pad reads and in copy_pad_to_cur so the combo belongs to the overlay; photo mode stays
    untouched when overlay is not running.
- Live end-to-end evidence (game v0.69 PID 9412, ShellUI PID 9287 alive, crash.log 0 bytes, RP session 164 stopped):
  * overlay log: "payload start" -> "Mono resolved from bootstrap" -> "CheckRunningOnMainThread patched to ret" ->
    "PUI init ok" -> "model rows=25 presets=8" -> "widgets attached" -> "Game scene attached" -> "pad handle=59311106".
  * L3+R3 hold 900 ms -> "host_glue: capture lease acquired (plugin ack)" / "ttpc_overlay: open (capture acquired)";
    plugin "overlay capture: ON"; RP frame pui_open6.jpeg shows bottom-centre strip "Close Zoom 2.00" with arrows and
    blue slider on the Game scene over BG3. No ShellUI crash, 60 fps, game unaffected.
  * D-pad right -> value 2.05; settings.json ZoomToggleCloseValue updated atomically; plugin reloaded
    ("settings reloaded ... close_zoom=2.05 ..."). Frame pui_adjust.jpeg shows 2.05.
  * D-pad down -> next row "Close FOV 40" (pui_nextrow.jpeg). Circle -> "ttpc_overlay: close (circle)", capture lease
    released (plugin "overlay capture: OFF", request/ack deleted), strip hidden (pui_closed.jpeg).
  * settings.json restored CloseValue 2.00 after test; RP stopped; game running v0.69 PID 9412, overlay thread attached.
- Known minor: debug pui/render logs are verbose; overlay hint pill positioning now uses cell layout too (verify on next open).

## 2026-12-29 ~00:00: ShellUI PUI overlay final fixes + clean single-thread live verification

- Additional overlay fixes after first crash:
  * CheckRunningOnMainThread patch + UIColor/UIFont unbox ctor + cell-based label layout (Panel cell X/Y/Width/Height;
    label MarginLeft=0, MarginTop centred, Width; no label Height).
  * libScePad: loader pre-resolves scePadReadState/scePadGetHandle/scePadInit/scePadOpen; host_glue opens a pad if
    getHandle fails. In ShellUI session getHandle now returns handle 59311106; pad polling works.
  * Plugin v0.69 `g_overlay_guard`: when /system_tmp/ttpc_overlay_ready exists, game pad reads + copy_pad_to_cur
    swallow L3+R3 so BG3 photo mode does not open; overlay owns the chord. Without overlay marker, photo mode intact.
  * Multiple injected overlay threads conflict on capture lease -> always write /system_tmp/ttpc_overlay_unload and wait
    for "ttpc_overlay: exit" before re-injecting.
- Final live verification (game v0.69 PID 9412, SceShellUI PID 9287 alive, crash.log 0 bytes, RP session 164 stopped):
  * Single overlay thread logs payload start -> Mono bootstrap -> main-thread patch -> PUI init ok -> model rows=25
    presets=8 -> widgets attached -> Game scene attached -> pad handle=59311106.
  * L3+R3 900 ms: game stays in gameplay (no photo mode), plugin `overlay capture: ON`, overlay log
    "capture lease acquired (plugin ack)" / "open (capture acquired)". Frame pui_open6.jpeg: bottom-centre strip
    "Close Zoom 2.00" with arrows and blue slider + white labels over BG3 scene.
  * D-pad right: value 2.00 -> 2.05; settings.json ZoomToggleCloseValue 2.05; plugin "settings reloaded ...
    close_zoom=2.05 ...". Frame pui_adjust.jpeg shows 2.05; D-pad down -> "Close FOV 40" (pui_nextrow.jpeg).
  * Circle: "ttpc_overlay: close (circle)", plugin `overlay capture: OFF`, request/ack files gone, strip hidden
    (pui_closed.jpeg). ShellUI/game remain alive, 60 fps.
  * Restored settings.json ZoomToggleCloseValue to 2.00 after test (plugin reloaded close_zoom=2.00).
- Minor known: pui/render debug logs are verbose; hint pill layout now cell-based (verify on next open). Host loader
  sources under host_loader/ are from ps5-new-overlay / John Tornblom (GPL-3.0); THIRD-PARTY attribution to add.
- Remaining parity: auto FTB/wildshape/elemental/planar detection (native ECS tag research started: IsInFTB/
  IsInTurnBasedMode/ClientControl tag components; script callback IsInForceTurnBasedMode at 0x5af9080 checks type words
  0x8a516c8/0x89cfa28/0x89d3d08 via ImmediateWorldCache 0x6c05450), proper PS5 GetFloorLevel, real-controller pad-index
  + split-screen tests, trim debug logging.

## 2026-12-29 ~00:15: ShellUI menu redesign - all options visible, Basic/Advanced pages, per-row help text

- rows.json v2 (25 rows): tier basic/advanced + desc per row; Basic 8 = Close Zoom, Horizontal Offset, Vertical Offset,
  Far Zoom, Look Sensitivity, Vertical Sensitivity, Invert Pitch, Preset + "Advanced settings..." entry; Advanced 17 =
  Close FOV, Crouch Offset, Running FOV/Zoom/Horiz/Vert, Cast Zoom, Combat Zoom/FOV, Aiming Zoom/FOV, Far FOV,
  Vanilla Far View, Prevent Floor Clip, Immersive Mode, Switch Glide, Zoom Sensitivity + "< Back to Basic".
- overlay_model: Page Basic/Advanced with per-page selection, visual() returns all visible MenuEntry rows + page title,
  footer hints, selected desc (or toast). Cross opens Advanced / toggles / cycles Preset; value rows toast "Use Left /
  Right to adjust"; Circle goes Back on Advanced, closes on Basic. Up/Down wraps, Left/Right adjusts.
- pui_overlay rewrite: right-side menu panel (760px), header "TTPC | Basic settings"/"TTPC | Advanced settings", row pool
  with name/value columns, blue selection highlight bar, description line for selected row, footer control hints; hint
  pill L3+R3 bottom-center when idle. All rows in a page visible at once (Basic 9 entries, Advanced 18 entries).
- Host tests updated: overlay_model host tests PASSED (rows=25) incl Basic/Advanced entry counts, enter/back, preset
  cycling, value-row Cross hint, toggle, idle fade, Circle semantics.
- Live verification (game v0.69 PID 9412, ShellUI PID 9287 alive, crash.log 0 bytes, RP 165 stopped):
  * L3+R3 opens; newui_open.jpeg shows full Basic menu panel with all 8 basic rows + Advanced settings..., blue selection
    bar on Close Zoom 2.00, description "How close the camera sits behind your character in close view.", footer hints.
  * dpad up (wrap) + Cross opens Advanced; newui_advanced.jpeg shows all 17 advanced rows + < Back to Basic, selected
    Close FOV 40, description line, footer hints.
  * dpad right on Close FOV -> 41 (settings.json ZoomToggleCloseFOV 41); dpad down -> Crouch Offset -0.16 with desc
    "Extra vertical offset while sneaking or crouched." (newui_adv_nav.jpeg). Circle -> Back to Basic; Circle -> close
    (overlay capture OFF, files removed, strip hidden). Restored ZoomToggleCloseFOV 40 after test.

## 2026-12-29 ~00:10: v0.70 native auto-FTB detection (ECS tag type words resolved + live sanity)

- Resolved component type words from PS5 query-spec lambdas:
  * ecl::Character 0x899a878, AssignedComponent 0x89b3b90, ActiveTurnComponent 0x89b3b50,
    eoc::combat::IsInCombatComponent 0x89e9758, eoc::TurnBasedComponent 0x89d3d08,
    eoc::ftb::IsInFtbComponent 0x89e0de8, eoc::IsInTurnBasedModeComponent 0x89e08f8.
- Added committed component presence helper: resolve EntityStorageData for an entity handle via world+0x210 storage table
  (same path as 0x1218ab0) and test EntityStorageData+0 (ComponentsInClass 0x880-bit bitset).
- v0.70 `update_live_ftb(cam, cam_ok)` runs after g_live_cam; checks Trigger (cam+0x00) character entity for IsInFtbComponent /
  IsInTurnBasedModeComponent; g_eff_ftb |= live flag; config key auto_ftb=1 default; status tail `aftb=`; logs transitions.
- Live verification (game v0.70 PID 9533, crash.log 0 bytes, RP 166 stopped):
  * autoFTB probe: trig=0x180000100000aa6 storage=0x225fbe800 types(char=13 ftb=814 tb=587) bits(char=1 ftb=0 tb=0)
    (char=1 validates storage/bitset path; exploration has ftb=0 tb=0)
  * status #1780 close_view=1 dz=2.00 aftb=0; no auto FTB transitions in normal exploration (correct).
  * Real FTB toggle scenario still needed to confirm bits flip to 1 when entering free turn-based mode.
- Remaining gap: auto wildshape/elemental/planar-ally/status detection (needs RaceComponent word + template/status IDs and
  live druid/summon scenarios), GetFloorLevel proper, real-controller pad-index/split-screen tests.

## 2026-12-29 ~00:15: PC MCM replicated as 4-tab controller menu + Preset Picker + Square-hold camera status popup

- ShellUI overlay menu now mirrors upstream `MCM_blueprint.json` (29 settings) + `ZoomToggleImmersiveMode` (plugin-supported extra) = 30 rows:
  * Tabs (L1 / R1, wrapped, blue bracket on active): `Global Settings`, `Close Camera Settings`, `Combat Camera Settings`,
    `Far Camera Settings`. Section headers are non-selectable blue rows; Up/Down skips them.
  * Global: Preset picker row, controller bindings info rows (Square hold = toggle view, Triangle hold = shoulder swap,
    replacing PC keyboard keybind rows), Character Switch Transition Duration, Invert Pitch, Mouse section (3 PC-only sliders),
    Controller section (Look / Vertical / Zoom sensitivity).
  * Close Camera: Normal Zoom, Normal FOV, Horizontal Offset, Vertical Offset, Crouch Vertical Offset; Spell/Attack Cast
    Camera > Cast Zoom; Advanced > Running Zoom / FOV / Horizontal / Vertical + Immersive Combat Camera.
  * Combat Camera: Action (Combat Zoom/FOV) + Aiming (Aiming Zoom/FOV). Far Camera: Vanilla Far Camera, Prevent Floor
    Clipping, Far Zoom, Far FOV. Every edit writes settings.json atomically; dt/dpad repeat, toggles, sliders live-reload.
  * Preset row (Cross) opens a modal Preset Picker listing built-in/custom presets with friendly MCM names (Relysia Default
    Preset, Avatar: Frontiers of Pandora, Batman: Arkham Knight, Elden Ring, Hellblade, Red Dead Redemption 2, Split Screen,
    Witcher 3), marks the active preset ACTIVE, applies on Cross, cancels on Circle; Left/Right still quick-cycles.
- Added Square-hold camera status popup in the ShellUI payload (read-only, no capture lease, works while menu is closed):
  * Square held >= 250 ms (same threshold as plugin toggle) -> wait 140 ms for plugin camera_state.txt write -> read
    `/user/data/ttpc/camera_state.txt` (+ camera_state.json fallback) and `settings.json` -> show bottom-centre popup 2.8 s
    (fade in 160 ms / out 350 ms) above the hint pill.
  * Close view ON: title `CLOSE VIEW: ON`, line `Zoom 2.65  FOV 40.0  Horiz 0.72`, running line
    `Running: Zoom +3.00  FOV +3.0` (or `no zoom / FOV change`). Far view: `CLOSE VIEW: OFF (FAR VIEW)`, `Far Zoom 10.00
    Far FOV 55.0`. Logs `status popup: ...` (capped 12 logs per thread).
- Host tests: `make -C shellui_overlay host-test` -> `overlay_model host tests PASSED (rows=30, 4 tabs + preset picker)`.
- Live verification (game v0.70 PID 9533, SceShellUI PID 9287 alive, crash.log 0 bytes, RP sessions 168/169 stopped):
  * Rebuilt payload 724288 bytes + host_loader 866?KB embedded payload, unloaded old thread (log `exit`) before injecting;
    `model rows=30 presets=8`, `PUI init ok`, `Game scene attached`, no crash.
  * Square hold 360 ms -> plugin `button toggle: close_view -> 0` then `-> 1`; overlay log:
    `status popup: CLOSE VIEW: OFF (FAR VIEW) | Far Zoom 10.00   Far FOV 55.0 | Square: toggle close view`
    `status popup: CLOSE VIEW: ON | Zoom 2.65   FOV 40.0   Horiz 0.72 | Running: Zoom +3.00   FOV +3.0`
    Frames `mcm_status_off.jpeg`, `mcm_status_on_v2.jpeg`.
  * L3+R3 open -> `mcm_global_v2.jpeg` (4 tabs visible, Global 11 entries + 3 headers), R1 -> Close
    (`mcm_close.jpeg`, all 11 settings + headers), D-pad right -> `settings reloaded ... close_zoom=2.70`
    (`mcm_close_adj.jpeg`), R1 -> Combat (`mcm_combat.jpeg`), R1 -> Far (`mcm_far.jpeg`), R1 wraps Global.
  * Cross on Preset -> `mcm_picker_v2.jpeg` (friendly names, ACTIVE badge, footer hints); Down + Cross applied
    `arkham_knight` -> `settings reloaded (preset arkham_knight) close_zoom=2.00`, frame `mcm_picker_applied.jpeg`;
    Circle closed overlay (`mcm_closed.jpeg`). User's settings.json/active_preset/overlay_state restored from backup after test.
- Root cause of "camera pulls back while moving" confirmed: upstream running speed ramp in CloseViewFraming.cpp (speed of
  desiredCameraRootPos > 2.6 m/s scales ZoomToggleRunningZoomIncrease/FOV/offsets, InterpTo speed 4.0). User's live
  settings match Batman: Arkham Knight preset tuning (Running Zoom +3.00, Running FOV +3.0, Running Horizontal -0.80,
  Running Vertical +0.08; CloseValue 2.65) vs Relysia default Running Zoom -0.10 / FOV +5.0. 2.65 -> 5.65 zoom while
  moving is therefore intentional PC-mod parity; adjustable in Close Camera > Advanced or by applying Relysia Default Preset.

## 2026-12-29 ~00:22: v0.71 native RaceComponent detection (beast/elemental) — built + staged; live probe pending

- Resolved `eoc::RaceComponent` PS5 type word statically:
  * Descriptor registration function `0x118dee0` initialises word global `0x89cf5b8` (via `mov dword ptr [0x89cf5b8], 0x7fffffff`,
    descriptor at `0x89d0170` registered into component registry `0x8992d40`); its slow path at `0x118dfd0` registers
    `ls::GetTypeName() [T = eoc::RaceComponent]` (string VA `0x8096744`). `eoc::RaceComponent` layout (bg3se Data.h):
    `Guid Race` at +0x00 (16 bytes, `Guid::ToString` prints bytes p[3..0]-p[5..4]-p[7..6]-p[9..8]-p[11,10,13,12,15,14]).
  * GUID qword constants checked against the canonical Lua strings by applying Guid::ToString byte order:
    BEAST `27a5799e-1f5c-4c2c-9adf-fe1c0276a64e` -> `0x4c2c1f5c27a5799e` / `0xa64e0276fe1c9adf`
    ELEMENTAL `24dfab7b-7d7e-4df9-aa23-7212b4ef8980` -> `0x4df97d7e24dfab7b` / `0x8980b4ef7212aa23`.
  * Ported committed component lookup from native template getter `0x6c01380` (confirmed by Transform getter `0x356a4a0`):
    entity handle -> dense index via storage hash (+0x1c0/+0x1c8 buckets/count, +0x1d0 next, +0x1e0 handles, +0x1f0 packed index);
    type word -> sparse entry via storage+0x180/+0x188 (buckets/count), +0x190 next, +0x1a0 keys(u16), +0x1b0 block byte;
    data = `[ [storage+0x138 + low16*8] + block_byte*16 ] + high16*comp_size`. Helper:
    `bridge_entity_component_ptr(handle, type_word, comp_size)` (committed storage; immediate ECB cache omitted).
  * Also statically identified `eoc::status::ContainerComponent` word global `0x89d12f8` (wrapper `0x1215da0` -> descriptor
    `0x1215dd0`, type name string `0x82661be`; HashMap keys/values arrays at +0x20/+0x30 per bg3se BaseMap layout) for a
    future status-ID scan (wildshape per-form pushes / unstable bounds). FixedString string resolution still needed.
- Plugin v0.71 (`dist/ttpc.elf`, 204184 bytes; staged at `/data/nexHEN/plugins/ttpc.elf`):
  * config `auto_forms=1` default; globals `g_live_beast/g_live_elemental`; status tail `bst=%d elm=%d`.
  * `update_live_forms(cam, cam_ok)` reads RaceComponent on controlled character (cam+0 Trigger handle), compares GUIDs,
    logs `autoForm probe: trig=... race_type=... comp=... guid=...:... beast=... elem=...` (first 4) and transitions
    `auto form: beast a -> b, elemental c -> d`; ORs live flags into `g_eff_beast/g_eff_elemental` when `auto_forms` is on
    (feeds height resample, beast push, elemental fly idle offset). Host tests unchanged (overlay only).
- Live status: v0.71 is staged only. Running game is still v0.70 PID 9533 (not relaunched while user may be playing);
  `rp_ready.py` MARK moved to v0.71. Next live step: relaunch/inject v0.71, confirm `autoForm probe` has sane
  race_type/comp and normal character GUID (beast=0 elem=0), then test a wildshape/elemental form save.

## 2026-12-29 ~00:48: v0.72 live wildshape probe + v0.73 fix for wildshape zoom-out

- v0.72 live (PID 9815, Hera save, user-controlled druid, no RP input): probe fired 4x
  `autoForm probe: trig=... race_type=135 comp=0 ... imm=0 racebit=0` and diag
  `stage=6 storage=... hcount=5 ent0=0 dense=0 packed=0 tcount=389 te=-1 ... tkeys=0`.
  Lookup logic matched the native layout (hcount/packed resolved); the controlled client entity's storage has no type
  word 135 in its type map and `racebit=0`: `eoc::RaceComponent` is not present in the client player entity (the
  AddedTag Race query lives in the server ECS). RaceComponent approach retired for client camera auto-detection.
- Captured user's two wildshape recordings (PS5 video dirs 2a6/272/10d) + ttpc.log transition timeline:
  * First wildshape (#34120): `new camera object ... while close-view ON -> zoom 2.50` then
    `close-view framing SUSPENDED (cursor/selector mode, flags=0x67303408)`; status dz jumps 2.50 -> 10.00,
    defE (40,.50,.69) -> (55,0,.80), pitch 7.89 -> 21..24; rawH 1.64 -> 2.11 at #34300 with `RESUMED`, dz 2.50.
  * Second wildshape (#35000): same suspend dz=10.00 during transition; #35240 rawH 4.10, RESUMED dz=2.50.
  * Root cause: `cursor_selector_mode` included `cpos_zero_n >= 4` (cam+0xC4/C8/CC zero). Wildshape transitions zero
    those fields for ~3 s while g_selector_active=0, falsely classifying as L3 cursor mode and forcing far_zoom(10).
- v0.73 built (205368 bytes, staged `/data/nexHEN/plugins/ttpc.elf`):
  * Cursor false-positive fix: `cpos_cursor = cpos_zero_n >= 4 && g_selector_active`; cursor mode now requires
    g_native_selector || g_l3_selector_active || cpos_cursor. Pure cpos==0 no longer suspends close framing, so
    wildshape keeps close zoom locked at close_zoom + beast/planar push.
  * Added FixedString resolver from PS5 GlobalStringTable (base `[0x8bf00a8]`, subtable stride 0x1000,
    EntrySize [sub+0x1088], Buckets [sub+0x1140], id bits 0..3 sub/bits 4..19 bucket/bits 20+ entry, len hdr+8,
    text hdr+0x18; derived from FixedString DecRef `0x6d5a3e0` + CreateFromString `0x6d59e90`).
  * Added `eoc::status::ContainerComponent` scan on controlled entity (type word global `0x89d12f8`, size 0x40,
    HashMap values at +0x30/+0x38, keys size +0x2c) -> resolve status IDs -> wildshape size-push keys from upstream
    WILDSHAPE_SIZE_PUSH + `COL_RESONANCESTONE_BUFF` unstable bounds. Logs `autoStatus probe: ... first=[...]` and
    `auto status: wildshape a -> b (...) unstable c -> d`. Live status flags OR into g_eff_beast/effect_bz/bv/unstable.
- v0.73 is staged; running game remains v0.72 PID 9815 until user restarts. Next: inject v0.73, confirm autoStatus
  probe resolves real status strings (e.g. WILDSHAPE_*_PLAYER) and wildshape transition no longer suspends to dz=10.

## 2026-12-29 ~00:57: v0.73 wildshape live check (zoom-out fixed) + v0.74 spider sideways-flight fix

- v0.73 live (PID 10056, no RP): wildshape transforms no longer log `close-view framing SUSPENDED`; dz stayed 2.50
  throughout (no far-zoom snap). Logs: `close-view framing RESUMED` only, `dz=2.50` across rawH 2.12 -> 1.57 (spider)
  and 2.11 -> 4.13 (bear/owlbear); zero `SUSPENDED` lines. Cursor-mode false positive fixed.
- `autoStatus probe: trig=0x180000100000e20 status_type=524 comp=0 keys_size=0 values_size=0` -> eoc::status::ContainerComponent
  is also absent from the client player entity storage (same as RaceComponent); status IDs need another source.
- Remaining spider issue found in v0.73 log (#7520-#7660, cpos zero during morph): position lock followed the game's
  transient desiredCameraRoot jump: root (9.80,25.29,-1768.48) -> (20.19,25.29,-1769.84) (~10.4 m sideways) ->
  (9.79,24.82,-1768.01). That is the "camera flew off a bit" in the spider recording; no zoom change.
- v0.74 built + staged (205432 bytes): SlotState.cpos_hold_root/valid/resume; while cpos_zero_n > 0 (wildshape transition)
  the close-view position lock holds the last good root instead of filtering the transient desired root; resets the
  One-Euro filter on resume. Everything else identical to v0.73. Next: relaunch/inject v0.74, repeat spider wildshape,
  confirm root stays near the character while cpos==0 and no sideways jump; then pivot status/special-form detection to
  a client-visible source (shapeshift/template/visual or server world).

## 2026-12-29 ~01:03: v0.74 spider fix verified + v0.75 smooth wildshape height/root transition

- v0.74 live (PID 10379): user confirmed spider no longer flies sideways. Logs around spider/cat morphs show root held
  while cpos=(0,0,0) (no x 9.77->20.19 jump); dz stays 2.50.
- Cat issue found in v0.74 log (#3380 human -> #4140 cat): raw cloth height dropped 2.11 -> 0.92, but trackH stayed 2.10
  and ratio/effR stayed 1.028 (defE vertical 0.76), because the upstream 1 s height resample is only triggered on
  character switch or g_eff_beast/elemental change (auto form flags never fire; Race/StatusContainer absent client-side).
  RootY stayed 25.25 during cpos-zero hold, then jumped to 24.30 at resume (#4140) because One-Euro reset reinitializes
  to target. User saw camera stay at human height then jump when moving as cat.
- v0.75 built + staged (205480 bytes):
  * update_character_state: detect sustained raw height change (>25% and >0.30 m vs g_tracked_height for 3 frames) ->
    set g_height_resample_pending=1 so upstream 1 s min-resample + InterpTo(4.0) smoothly changes height_ratio/defE
    for cat (0.92), bear (4.13), and return to human.
  * position lock cpos-hold resume now starts a smooth `transition glide` from held root to current desired root over
    char_switch_duration (0.70 s) instead of snapping the reset One-Euro filter; logs
    `transition glide START: start=(...) target=(...) dur=0.70`.
  * autoStatus still comp=0 (client ContainerComponent absent); client status objects are present on g_char's
    CH_STATUS_MGR arrays (used by check_sneaking, offsets 0x1E0/0x268/0x278)) -> next detection source for wildshape
    status IDs / unstable bounds.
- v0.75 staged only; running game v0.74 PID 10379. Next: relaunch/inject v0.75, repeat cat + bear wildshape, confirm
  `height: raw ... -> resample`, smooth defE/height ratio, and `transition glide` with no instant jump.

## 2026-12-29 ~01:16: v0.75 live (cat/bear smooth height) + exit jitter + v0.76 client status probe

- v0.75 live (PID 10540) evidence:
  * height auto trigger fired: `height: raw 0.89 vs tracked 2.10 -> resample (auto form change)` (cat entry) and
    `height: raw 2.11 vs tracked 0.89 -> resample (auto form change)` (exit). At entry rawH only changes to 0.89 after
    the player starts moving (cloth visual bounds stale while standing in new form) -> camera doesn't drop until move.
  * transition glides fired on many cpos-zero resumes, including huge cross-map moves (e.g. start 10.79,27.15,-1771.69
    -> target -12.97,28.98,-1789.48) because cpos==0 also occurs on loads/character changes.
  * Exit sequence (#6280-#6760): cpos zero ~6 s, root frozen at cat root; on resume transition glide 0.7s + ratio
    0.817 -> 1.051 over ~1s; video 303 frames show camera low behind human legs during the rise (user reports
    camera/character jitter).
- v0.76 built + staged (205872 bytes):
  * Direct smooth height target: stable >25% raw-height change for 8 frames + 1.2 s cooldown sets tracked_height
    directly (no min-over-1s resample bounce); log `height: raw X vs tracked Y -> smooth target (auto form change)`.
  * Transition glide only when held-root -> target distance <= 2.5 m (teleports/loads log `transition glide SKIP`);
    eliminates wild glides from unrelated cpos-zero events.
  * Client status probe: scan status objects on g_char CH_STATUS_MGR arrays (same 0x1E0/0x268/0x278 used by
    sneak check) for valid FixedString fields; logs `autoStatus2: objs=N names=K [...]` when status strings change.
    Detects WILDSHAPE_* keys / COL_RESONANCESTONE_BUFF -> g_live_wild/unstable + pushes. For WILDSHAPE_CAT_PLAYER,
    immediately sets height target 0.90 (`height: status target ... (immediate form)`) so cat entry can drop before
    movement if the status is visible client-side. Other forms fall back to raw height detection until observed.
- Running game still v0.75 PID 10540; next relaunch/inject v0.76 to check autoStatus2 names + smooth cat entry/exit.

## 2026-12-29 ~01:45: v0.77 client status-object scan live + v0.78 smooth cat in/out verified (RP-driven)

- Found the v0.77 jitter cause: two status sources ping-ponged every poll. Client status-object scan set
  WILDSHAPE_CAT_PLAYER -> g_live_wild=1 + cat target 0.90; component-based update_live_statuses (comp=0) wrote
  g_live_wild=0 each frame, so logs looped `autoStatus2 form ...` + `height: status target 0.00 -> tracked 0.90`
  and status alternated dz 2.50/2.70, trackH 0.90/0.92, defE vertical 0.61/0.65.
- Hardened FixedString resolver in v0.77 after v0.76 scan crash: validate SubTable NumBuckets (+0x10C0) and
  EntriesPerBucket (+0x1090) before indexing Buckets (+0x1140); v0.76 crash SIGSEGV addr 0x800000008 came from
  out-of-range bucket. v0.77 scan works live and resolves real status names:
  `autoStatus2: objs=6 names=4 [PublicSplitScreen|TAD_PEACE_BREAKER|WILDSHAPE_CAT_PLAYER|WILDSHAPE_ACTIVE|]`.
- v0.78 (PID 11042, Lexa Autosave 57 camp, RP-driven Russell the Lv6 Druid):
  * Fixed ping-pong: component scanner returns early when comp==0; client scanner only applies cat height target on
    form-name change. Only one `autoStatus2 form: wildshape 0 -> 1 (WILDSHAPE_CAT_PLAYER zoom=0.20 vert=0.04)` and one
    `height: status target 0.00 -> tracked 0.90 (immediate form)` fired.
  * Cat entry verified: dz settled 2.70 (= close 2.50 + cat zoom push 0.20), trackH 0.90, ratio 0.818,
    defE (40,0.50,0.65), root offset ~0.49 m above ground pivot; began during transform without waiting for movement.
    Frames v78_cat_0..2.
  * Cat exit (Dismiss Wild Shape): `autoStatus2 form: wildshape 1 -> 0`; dz back to 2.50, trackH 2.13->2.11,
    ratio 0.953->1.028->1.046->1.051->1.052 smoothly over ~1 s, root glided (-1000.96,9.43,-394.88) ->
    (-1000.71,10.50,-395.08) smoothly; no ping-pong/jitter, no cpos hold jump. Frames v78_exit_0..2.
  * No overlay/capture lease interference; RP session stopped; crash.log reset to 0 after earlier v0.76 crash.
- Remaining: per-form immediate height table only mapped for cat (other wildshape forms still get status push zoom/vert
  immediately but wait for raw height update for the height-ratio drop); planar ally / unstable bounds status detection
  is in place (COL_RESONANCESTONE_BUFF) but unverified live; FTB flip, combat recenter, GetFloorLevel, real-controller
  pad index/split-screen still pending.

## 2026-12-29 ~01:50: v0.79 per-form immediate wildshape height table (all 15 upstream forms)

- Added g_wildshape_height[] for every WILDSHAPE_SIZE_PUSH key: cat 0.90, badger 0.55, raven 0.45, panther 0.90,
  spider_giant 1.57, wolf_dire 1.45, sabertooth_tiger 1.65, dilophosaurus 1.90, deep_rothe 1.95, bear_polar 4.10,
  owlbear 4.13, myrmidon air/earth/fire/water 2.50 (raw cloth metres; cat and bear/owlbear observed live, others by
  form model size). On WILDSHAPE_* status form change, sets g_height_force_target immediately; the stable raw-height
  detector still refines if the real cloth bounds differ >25% / >0.30 m later.
- v0.79 built (205992 bytes) + staged; running game remains v0.78 PID 11042 (cat in/out verified). Next launch loads
  v0.79; other forms not live-tested yet (Russell only has low-level forms).

## 2026-12-29 ~01:52: v0.79 all-form height table + v0.81 faster wildshape height blend

- v0.79 adds immediate raw-height targets for all 15 WILDSHAPE_* forms (cat .. myrmidons) so any form gets the status
  target on WILDSHAPE_*_PLAYER change; actual raw bounds still refine if >25% off.
- v0.80 briefly probed eoc::shapeshift::StateComponent (word 0x89cf3b8) / ReplicatedChangesComponent (0x89cf388) for
  early animation detection; component pointer scan returned unstable data (likely wrong size/offset for the large
  struct), probe removed in v0.81. Confirmed from live log that WILDSHAPE_CAT_PLAYER status arrives at transform landing
  (#9040) after ~2 s SelectMode animation (#8920 csel=1 -> #9040).
- v0.81 (206040 bytes, staged): height-ratio InterpTo speed boosted 4.0 -> 12.0 for 0.5 s right after consuming a
  status height target, so camera settles to new form height in ~0.25-0.3 s as the new form appears (instead of ~1 s).
  Running game left at v0.80 PID 11212; RP stopped. Need relaunch to verify v0.81.

## 2026-12-29 ~01:55: v0.81 live cat entry verification (faster height blend during morph)

- v0.81 PID 11381, RP-driven Lexa Autosave 57 -> Russell -> Wild Shape: Cat:
  `autoStatus2 form: wildshape 0 -> 1 (WILDSHAPE_CAT_PLAYER zoom=0.20 vert=0.04)`,
  `autoStatus2: WILDSHAPE_CAT_PLAYER -> immediate height target 0.90`,
  `height: status target 0.00 -> tracked 0.90 (immediate form)`.
- Frames v81_cat_0..5: cat_1/cat_2 mid-morph explosion show camera already dropping; cat_4/cat_5 at low cat framing
  (same low view as v0.78 final). Height blend with 12.0 speed settles in ~0.25-0.3 s at form landing. No jitter/ping-pong.
- Still starts when WILDSHAPE_CAT_PLAYER status appears (transform landing), not at the first frame of the animation;
  early animation signal unresolved (StateComponent probe removed). RP stopped; crash.log 0.

## 2026-12-29 ~02:00: LIVE auto-FTB flip verified + turn-based combat action state live (v0.81 PID 11381)

- User entered turn-based combat in Lexa save (no RP input sent):
  * `auto FTB: 0 -> 1 (IsInFTB=0 IsInTurnBasedMode=1 trig=0x180000100000d9f)` -> native ECS `IsInTurnBasedModeComponent`
    bit (type 587) on controlled character flipped during turn-based combat; status tail `aftb=1`; `g_eff_ftb`/combat
    flags (flags=0x67303409, bit0 combat) consistent. This closes the auto-FTB flip verification gap (still need to
    observe 1 -> 0 when combat/FTB ends).
  * Combat aiming/action state live: `actionModeSuspend -> 1 (flags=0x67303209 selector=1 l3sel=0)`, status
    `sel=1 sus=1 gen=1 cast=1.00 csel=1 cwas=1 dz=5.00 pitch=33.90 aftb=1` (combat action zoom 5.00 active, close-view
    framing holding). `auto FTB` stayed 1 across polling.
  * `script bridge: SelectMode exit -> 500 ms recenter` + recenter lines already observed earlier in this run
    (e.g. trigger=(-1001.07,8.94,-394.80) -> target=(-1001.07,9.69,-394.80)).
- Still pending in this combat: action-window recenter / target-drift recenter (`script bridge: recenter (action window)`
  or focus `Targets` tracking) and auto FTB 1 -> 0 on leaving turn-based mode; combat was idle/unchanged during 45 s
  watch, no RP used.

## 2026-12-29 ~02:20: v0.82 combat camera vibration root cause identified (enemy action camera overwrote player anchor)

Root cause found from high-rate v0.81 log (log_period=1) during the spider turn (End Turn -> Larger Giant Spider attack):
- During the enemy action the game renders the player camera object through a **spider-action camera**: object `0x23ad87a40`
  with `GameCameraBehavior.Trigger` = the spider entity (`0x18000010000352b`), while the player's own Trigger is
  `0x180000100000d9f`. Its native root follows the spider (`295.96,37.43,-9.85` -> `301.96,42.16,-3.84` -> ...).
- The plugin did not distinguish that foreign camera from the player's: the post-UpdateCamera anchor block wrote the
  eased anchor into the spider camera's root, then the first player camera after the attack (`0x21bc20180`) got
  `last_locked_anchor`/`idle_pin` seeded from the spider/old position (305.40,42.04,0.09) while the native player root
  was `296.203,37.363,-6.817`. With left stick idle the anchor pin holds the old point (12.4 m away), so the player
  camera stays frozen between the two destinations; moving the left stick releases the pin (cursorActive) and the
  camera snaps/settles -> exactly the reported "vibrates while focused after spider attacks, fine once you move".
- Upstream parity: `playerId = currentPlayer ? GetOrAssignPlayerSlot(...) : 0`; enemy/action cameras (currentPlayer
  null / different Trigger) use a dummy state and the player's close-view state is untouched.
- v0.82 changes (`dist/ttpc.elf` 206152 bytes, staged `/data/nexHEN/plugins/ttpc.elf`):
  * slot stores controlled character EntityHandle (`SlotState.player_handle` set by `get_current_character`).
  * pre_update: if camera `Trigger` is a valid handle different from the player's handle -> `g_cur = &g_dummy_slot`
    (bypass all player writes) and log `foreign camera ... -> player mod bypassed` (rate-limited 300 calls).
  * when the player camera returns: `anchor_reset_pending=1`; in the anchor block the shifted anchor is re-seeded from
    the native `desiredCameraRootPos` (and `has_eased_anchor` cleared) before any pinning -> log
    `player camera ... resumed -> anchor reset pending`.
  * `select_slot_for_ctx`: `pid <= 0` now selects dummy slot (upstream playerId 0), instead of forcing slot 0.
- Live sanity: relaunched PID 11591 with v0.82, load Autosave 58 (Lexa, Ruined Battlefield), travel Goblin Camp,
  exploration camera close-view normal (status ... flags=0x67303408 root matches native, ratio 0.992).
  Need user to reproduce spider attack in turn-based combat (Autosave 57) to live-verify the fix.

## 2026-12-29 ~08:00: v0.83 character-switch fix for v0.82 foreign-camera check

- Live log after switching party member on v0.82 (PID 96) confirmed the regression:
  `foreign camera 0x224e22040 (trigger=0x180000100000de7 player=0x180000100000dd4) -> player mod bypassed`
  i.e. the controlled character handle changes on switch (dd4 -> de7), the cached `player_handle` was stale, the
  player's own camera was misclassified as an enemy camera and pre_update returned early (pitch unlock lost).
- v0.83 (`dist/ttpc.elf` 206256 bytes, staged): `get_current_character` records the current ctx player's character
  handle in global `g_last_char_handle`; pre_update re-resolves the controlled character every frame before the
  foreign-camera check and updates the slot's `player_handle` (logs `character switch: controlled handle A -> B`,
  sets `anchor_reset_pending`). Enemy cameras still resolve to a different Trigger -> bypassed as in v0.82.
- Needs a game relaunch (nexHEN maps one ELF per process); not yet live-verified.

## 2026-12-29 ~08:10: v0.83 live combat-entry test + user video analysis (camera "jump" in transition)

- User re-entered turn-based combat (spiders in Shattered Sanctum) on v0.83 PID 356 and recorded a 15 s clip
  (`/user/av_contents/video/NPXS40087/PPSA14002/050/20261229_080240_00189910.webm`): NO vibration during/after the
  spider attack -> v0.82/v0.83 foreign-camera bypass fixes the spider-action camera bug.
- Log for that transition (v0.83):
  * `#5800` flags 0x67303408 -> `#5820` flags 0x67303409, `auto FTB: 0 -> 1`, zoom 2.50 -> 2.90 (selector close value
    from settings.json 2.9), pitch -> 8 (delayedTargeting=0) on the player camera 0x24d968940.
  * `foreign camera 0x24d968940 (trigger=0x180000100003e6a player=0x180000100000d80) -> player mod bypassed` for the
    game's native "Commence Battle!" intro camera (~5 s, spider close-up + room sweeps, Trigger = spider 0x3e6a).
  * `player camera 0x21be5b980 resumed (trigger=0x180000100000d80) -> anchor reset pending` at ~#6120 ("Your Turn");
    then `actionModeSuspend -> 1`, `immersive combat pitch target=40.0 (speed 6)`, `cast=1.00` (combat action zoom
    5.00) -> zoom 2.90 -> 5.00 and pitch 8 -> 40 within ~0.3 s (video 6.8-7.4 s), then stable (no oscillation).
- Video frame analysis (ffmpeg 60fps): the zoomed-out sweeps/close-ups at 2.2-6.3 s are the game's own enemy-focus
  intro camera (vanilla, plugin bypassed); the plugin's only motion is the short 2.9 -> 5.0 zoom / 8 -> 40 pitch
  combat-action blend when the player camera returns. No plugin zoom oscillation in the log.
- Config restored to log_period=20 after tests (fps 60.1, 16.64 ms). crash.log 0. RP stopped.

## 2026-12-29 ~08:25: v0.84 - foreign-camera bypass was incomplete (shared camera defs + pitch hook leaked into intro camera)

User breakdown of the combat-entry sequence (video 20261229_080240_00189910.webm) exposed that although pre/post writes were
skipped for the foreign intro camera (v0.83), two global side effects still affected the game's own "Commence Battle" camera:
1. `apply_close_view_defs` had overwritten the shared camera definition singletons (exp/combat/alt/b3: fovClose 40,
   horizMult 0.50, vertMult 0.74-0.79, zoom limits exp/b3/alt min 0.5 max 20, combat min 1 max 15) and nothing restored
   them while bypassed. The engine's intro camera reads those defs -> zoomed in too close, vertical offset shifted the
   framing down ("focusing on the floor next to the spider"), sweep looks altered.
2. `hook_pitch` did slot matching via `slot_for_cam(cam)`; the intro camera reused the player camera object
   0x24d968940 whose stale pointer was still in g_slots[0].cam, so pitch_control's transition targets (8/40, speed 6)
   were applied to the cinematic camera -> awkward top-down tilt.
v0.84 changes (dist/ttpc.elf 206256 bytes, staged):
- pre_update: while `g_foreign_cam_active`, `restore_baselines(singleton)` every frame (vanilla defs for the whole
  bypassed interval); on resume close-view defs are re-applied by the normal path + anchor_reset_pending.
- hook_pitch: early `if (g_cur == &g_dummy_slot) return vanilla;` before slot_for_cam.
- The final cut back to the player camera at "Your Turn" is the engine's own camera switch (native), now joined by
  the v0.83/v0.84 clean resume. Needs relaunch to load (one ELF per process).

## 2026-12-29 ~08:40: v0.85 - combat-entry zoom artefact + soft hand-off glide from intro camera

v0.84 live review (video 2: /user/av_contents/video/.../255/20261229_082851_00015253.webm, 29.8 s) + log:
- v0.84 fixed the intro-camera defs/pitch pollution (v0.83 run left fovClose/offsets/zoom limits and our pitch
  transitions on the native "Commence Battle" camera). Log shows intro cameras bypassed (triggers 0x3ebc, 0x3fdf),
  player camera resumed -> stable combat view (dz 5.00, pitch 40).
- Remaining user points: (1) at combat start camera "pulls away quickly then zooms back in slowly":
  log #3740 dz 2.50 zA 2.50 -> #3760 (combat flag) dz 2.90 **zA 3.36** -> #3780 zA 2.93 -> #3800 zA 2.90.
  Cause: native UpdateCamera transiently writes desiredZoom=15.0 at the combat flip (zoom sanity fallback logged
  desiredZoom 15 / currentZoom 1e38); our mid-UpdateCamera after-zoom ease used that raw desiredZoom -> eased
  currentZoomA/B jumped to 3.36 and eased back to 2.9 over ~0.4 s.
  Fix: in ttpc_after_zoom_update, when view applied && zoom_lock && no cast blend, use the plugin's own locked zoom
  target (selector/close formula, same as post zoom_lock) instead of raw native desiredZoom.
- (2)(3)(4) spider close-up blocked by another spider, wide environment sweep, spider-to-spider jumps: native
  intro camera (bypassed, vanilla defs restored) - game cinematic, not plugin driven.
- (5) hard cut back to player at "Your Turn": added **resume glide** - while bypassed the plugin samples the foreign
  camera's root + pitch each frame (g_foreign_last_root/pitch); on resume it records SlotState.resume_glide_start and
  glides the orbit root from the foreign root to the player's native root over 0.55 s smoothstep in the anchor
  block, and seeds g_pitch from the intro camera's last pitch so pitch continues smoothly toward the combat targets
  instead of snapping. Logs "resume glide START/END". Only active in anchor/selector mode (combat); exploration
  resume unchanged.
- dist/ttpc.elf 206496 bytes, md5 staged. Needs relaunch to load.

## 2026-12-29 ~08:50: housekeeping while user tests v0.85 (offline work, no RP/gameplay)

- v0.85 live on PID 688 (relaunched, injected `/data/nexHEN/plugins/ttpc.elf` md5 207ed048...); config log_period=20;
  no RP session started by us. User playing the combat entry test.
- Attribution/docs:
  * Added `THIRD_PARTY_NOTICES.md` (upstream True Third-Person Camera / Relysia GPL-3.0, Native Camera Tweaks /
    Ershin GPL-3.0, bg3se/bg3le documentation-only references with their license paths, ps5-new-overlay / John
    Tornblom `host_loader` loader sources GPL-3.0, `third_party/ploader` entity6 GPL-3.0, onionhen PRX example,
    ps5-payload-sdk GPLv3+; plus list of original port work). README licensing section links to it.
  * Refreshed `README.md` from the Gate-G0 lab notes to current state (v0.85 features, layout, build/deploy, licensing).
- Host tests re-run (docker SDK container): `test_camera_math` all passed, `test_anchor` ALL PASS, `test_glide`
  ALL PASS, `test_slots` ALL PASS, `test_input_remap` ALL PASS, `test_hook_38e1210` PASS.
  `make -C shellui_overlay host-test` -> `overlay_model host tests PASSED (rows=30, 4 tabs + preset picker)`.
- Remaining open items (not offline-resolvable or pending user test):
  * v0.85 live visual verification of the combat-entry zoom fix + resume glide (user).
  * Native "Commence Battle" intro camera framing (spider blocked by another spider, wide sweep) is the game's own
    cinematic - bypassed by v0.83+; not mod-controlled.
  * Proper PS5 `GetFloorLevel` (far-view AdjustCameraZoomForPitch) still unlocated; close-view/far-view floor clip
    uses ground pivot cam+0xC8 approximation + far floor-clip heuristic.
  * Live verification with high-level druid save for non-cat wildshape forms / myrmidons; Planar ally detection via
    ServerCharacter.Template.Name; COL_RESONANCESTONE_BUFF unstable detection unverified live.
  * FTB 1 -> 0 on leaving turn-based mode; action-window/target-drift combat recenter; auto FTB flip verified 0->1.
  * Real-controller pad-index capture and split-screen routing untested (RP has no pad-index events).

## 2026-12-29 ~09:30: v0.86 - parity gap patches (elemental form, FTB clear debounce, resume-glide guard)

- Elemental form (`IsControllingElementalForm`): upstream reads server race GUID 24dfab7b... (elemental); the client
  entity has no Race component (RaceComponent retired v0.72). v0.86 derives `g_live_elemental` in
  update_live_client_statuses from `WILDSHAPE_MYRMIDON_*_PLAYER` client statuses (the elemental wildshape forms),
  enabling the upstream 0.05 m elemental moving lift. update_live_forms no longer clobbers g_live_beast /
  g_live_elemental when the Race component is absent (returns early when comp==0, same pattern as v0.78 status fix).
  Logs `autoStatus2 elemental 0 -> 1 (myrmidon wildshape status)`.
- FTB clear debounce: upstream BootstrapServer.lua RecalculateFtbAggregateState delays ApplyFtbState(false) by 700 ms
  (rising edge immediate). v0.86 adds the 700 ms clear debounce to update_live_ftb; logs
  `auto FTB: 1 -> 0 after N ms clear debounce`.
- Resume-glide guard: v0.85 glided from the foreign camera's last root to the player's root unconditionally; v0.86
  skips the glide (snaps) when the distance exceeds 18 m (different area/cinematic) and logs `resume glide SKIP`;
  normal start log now includes `to=(...) dist=..m`.
- dist/ttpc.elf 206560 bytes md5 5f64a19d..., staged at /data/nexHEN/plugins/ttpc.elf. Running game PID 688 still has
  v0.85 in memory (v0.86 loads on the next relaunch).
- Added `docs/VERIFY_CHECKLIST.md`: exact log lines to check for each remaining live verification (combat entry
  zoom/resume glide, FTB 1->0 debounce, myrmidon elemental flag, other wildshape forms, planar ally, unstable bounds,
  combat recenter/focus, real controller/split-screen, GetFloorLevel).

## 2026-12-29 ~09:35: v0.87 - planar ally detection (client template probe) + GetFloorLevel static RE attempt notes

- Planar ally (upstream PLANAR_ALLY_OFFSET_PUSH keyed by ServerCharacter.Template.Name: Cambion/Deva/Djinni + Female
  variants, all containing "PlanarAlly"): client-side implementation via ecl::Character.Template at ch+0x58 (bg3se
  ecl::Character layout matches the PS5 client object - InputController+0xA0, StatusManager+0xB8, ClothVisual+0xD0
  verified live), vtable range check (eboot rodata), FixedString Id/TemplateName scanned at +0x10..+0x2C and
  resolved through bridge_fixedstring_text; matches "PlanarAlly" and maps the 6 upstream push rows
  (Cambion 2.0/-0.18/-0.10 elev0; Deva 2.0/-0.18/-0.10 elev1; Djinni F 0.0/-0.22/0.0 elev1, Djinni 0.3/-0.24/0.0
  elev1). Sets g_live_planar_* -> pre_update overrides g_eff_planar_active/pz/pv/ph/elevate when auto_forms.
  Logs `planar probe: ch=... tmpl=... names=[...]` (first 3 readable template names, to confirm the template offset
  on the live character) and `autoStatus2 planar active 0 -> 1 (name zoom=.. vert=.. horiz=.. elevate=..)`.
  *Not live-verified* (needs a save controlling a planar ally summon); the probe line will also confirm whether the
  controlled character's template name resolves (e.g. player character template).
- GetFloorLevel static RE attempt: no "FloorLevel"/"GetFloor"/"GroundLevel"/"FloorQuery" strings in the decrypted
  eboot. UpdateCamera (0x38b22d0) ground-pivot store at 0x38b6b67 (cam+0xC4..CC) is fed from the character transform
  (call 0x1218ab0 character resolver at 0x38b6872, virtual [rax+0xd8] transform, call 0x362d610, position combined
  into xmm2 -> rsp+0xd0/0xc0), not from a floor query. The native floor/collision clamp is not a separate call in this
  path; locating an equivalent floor query remains open (needs deeper RE of the native camera collision path).
- dist/ttpc.elf 206880 bytes md5 (staged). Running game PID 688 still has v0.85 in memory.

## 2026-12-29 ~09:50: v0.88 - v0.87 live test, combat-intro hold + rot-blended resume glide, planar probe fix

v0.87 live test (PID 771, video /265/../286/20261229_094341_00451393.webm, 14.8 s; log /tmp/ttpc_v87.log):
- v0.86 zoom fix verified: at the combat flip `#3380 dz=2.50 zA=2.50 -> #3400 dz=2.90 zA=2.86 -> #3420 zA=2.90`
  (no 3.36 overshoot), pitch 27.8 -> 8.0.
- `resume glide START: from=(296.75,37.52,-8.25) to=(295.25,37.48,-6.40) dist=2.4m pitch=52.42` ... END root=(295.76,37.38,-6.51)
  ran; FTB debounce code not exercised (combat still active in clip).
- Planar probe v0.87: `names=[PublicSplitScreen|PublicSplitScreen]` -> ch+0x58 is NOT the CharacterTemplate pointer on
  the PS5 build (offsets differ from bg3se); planar detection silently inactive (harmless). v0.88 instead probes
  qword offsets 0x40..0x88 (plausible pointer near g_char + eboot-rodata vtable, FixedString names at +0x10..0x2C,
  match "PlanarAlly"), logs up to 8 `planar probe: ... off=0x..` candidates.
- User feedback on v0.87: zoom wobble gone, but (a) camera still "jumps around erratically at the start of combat"
  (the native "Commence Battle!" intro: ~8 s alternating spider close-ups/wide sweeps, clipping through a spider),
  and (b) the hand-off back still reads as an unnatural cut (v0.87 glide only moved the root 2.4 m while the camera
  direction snapped to the player's yaw and showed a spider body in front of the camera for the first frames).
- v0.88 changes:
  * **Combat-intro hold**: 12 s window from the rising edge of combat flag / auto FTB (`g_combat_intro_until`).
    While a foreign camera is active inside the window and the cached player pose is valid, the plugin no longer
    bypasses: in post_update `hold_foreign_camera()` writes the cached player root (root/desired/unkA/unkB), combat
    zoom (selector_close_value, or close_zoom), close-view camera definitions and eases the pitch target; at the
    mid-UpdateCamera cave `ttpc_after_zoom_update` writes the camera direction vector cam+0x70..0x78 = f(cached player
    yaw, held pitch) before the native position (unkRootB + rot*zoomA) is computed. Result: the modded camera stays on
    the character through the whole intro (no enemy-camera cuts / sweeps), and when the player camera returns the
    pose is already there -> `player camera ... resumed after intro hold -> anchor reset pending` (no glide).
  * **Resume glide rotation/zoom continuity** (for foreign cameras outside the window, e.g. enemy action cameras):
    samples foreign rot (0x70..0x78) and zoom (currentZoomA) while bypassed; on resume blends rot from the foreign
    direction to the player's native rot in the cave (normalized lerp with the smoothstep glide T) and seeds
    floor_clip_eased_zoom from the foreign zoom so the camera position/orientation stay continuous.
  * Planar probe multi-offset (above).
- dist/ttpc.elf 207488 bytes md5 aa262b6e..., staged. Running game still has v0.87 (PID 771); relaunch needed.

## 2026-12-29 ~09:59: v0.89 live test - combat-intro hold had no visible effect; v0.90 diagnostics + cave full writes

- v0.89 live (PID 954, video /170/20261229_095549_00556255.webm): option added and enabled (config combat_intro_hold=1;
  R3 menu row 19 "Combat intro cam"; overlay rows.json 31 rows; host test updated/passing 31). Log shows the hold
  branch was active (`foreign camera 0x250a3dbc0 ...`, `resumed after intro hold -> anchor reset pending`), the zoom
  fix still clean, but the video still shows the native "Commence Battle!" intro shots (spider close-ups/wide sweeps)
  -> the v0.88 hold writes (rot at cave; root/zoom/defs in post_update) did not change the rendered intro camera.
  Also with hold active the resume branch skipped the glide -> hard cut returned.
- v0.90 (`dist/ttpc.elf` 223992 bytes, staged): write ALL held fields (root/desired/unkA/unkB, rot 0x70..0x78, zoom
  0x54/0x58/0x5C/0x160, pitch 0x164, pans) at the mid-UpdateCamera cave (before the native position computation)
  in addition to post_update; added bounded diagnostics `hold pre #n: cam=... root/rot/dz/zA/pitch` (fields at the
  start of the foreign frame) and `hold post #n: native root/... -> hold root/...` (native values after UpdateCamera
  vs our post writes) to see whether native overwrites the held fields or renders the intro camera from elsewhere.
- Needs relaunch + replay to diagnose. Running game PID 954 still v0.89.

## 2026-12-29 ~10:07: v0.90 hold diagnostics -> intro camera is not driven by GameCameraBehavior fields; v0.91 default stock intro + continuous glide

- v0.90 live (PID 1124, video /16f/20261229_100337_00135788.webm): diagnostics `hold pre/post #n` show the held
  camera fields (root (298.57,32.00,2.03), rot (-0.195,0.139,-0.971), dz/zA 2.90, pitch 8.0) stayed exactly at our
  written values across 120+ frames and across the camera-object switch (0x24f11f240 -> 0x21dc87980), yet the video
  still shows the native "Commence Battle!" intro shots (frame-diff analysis: moving t=2..8 s, static t=9..13 s).
  => the rendered intro/cinematic camera transform is NOT consumed from the GameCameraBehavior fields we can write
  (they are overwritten/ignored for that camera mode); the hold approach cannot suppress the native intro.
- Also found: the v0.88 player-pose cache ran in post_update on the transition frame after the director had already
  rewritten Trigger/root on the player camera object -> cached the intro root as the player root (hold root printed
  as (298.57,32.00,2.03) instead of player (295.37,37.46,-6.53)). v0.91 only caches when Trigger == player_handle.
- v0.91 (`dist/ttpc.elf` 223992 bytes, staged; md5 6a1ad77f...): `combat_intro_hold` default 0 (Stock intro), console
  config set to 0, overlay rows default false + labelled experimental (host test updated: 31 rows, passes). With
  hold off the v0.88 continuous glide path is active for the first time: on return from the intro camera the orbit
  root glides from the intro camera's last root to the player root, the camera direction vector (0x70..0x78) blends
  from the intro camera's last rot to the player's native rot (normalized lerp, smoothstep 0.55 s), pitch continues
  from the intro camera's last pitch and the zoom ease starts from the intro camera's last zoom.
- To retry suppression would need hooking the cinematic camera path itself (not the GameCameraBehavior fields) - open.

## 2026-12-29 ~10:31: v0.92 - preserve pitch on combat entry; skip resume glide on enemy-turn returns

- v0.91 live review (trimmed clip `_QkVidEdt/PPSA14002/1f5/20261229_101225_00369487.webm`, 43 s): entry + native intro +
  pause menu (14-27 s) + "Your Turn". `resume glide START from=(297.25,37.45,-7.25) to=(294.96,37.63,-6.54) dist=2.4m`
  then END. User: entry/hand-off "looks a lot better". v0.91 log status after resume is static (#3320..#68940 same
  cam/root/pitch) -> enemy-turn transitions are not in the fetched log / trimmed clip window.
- v0.92 changes:
  * Pitch (user item 1): entering immersive combat no longer commands pitch 8 (kCombatActionPitch) which reset the
    player's looking-down pitch and tilted the camera away from the enemies. The pitch target is only set when
    delayedTargeting actually changes (aiming/selector phase at the player's turn -> 40, or back -> 8) or combat is
    entered already in the targeting phase. Log `immersive combat: pitch preserved (%.2f) on combat entry`.
  * Enemy-turn glide (user item 5): during enemy turns the game returns to the player camera between enemy-action
    cameras; the 0.55 s resume glide ran on each return, swinging the camera to the character and straight back out
    to the next spider. v0.92 skips the glide when the input controller is inactive (enemy turn) and we are outside
    the 12 s combat-intro window (`resume glide SKIP (enemy turn, input controller inactive)`); intro hand-off and
    returns to the player's own turn (input active) still glide.
- dist/ttpc.elf 223992 bytes md5 82c52956..., staged. Needs relaunch.

## 2026-12-29 ~10:40: v0.92 live verified (pitch preserved, stock intro + glide, enemy turns stock)

- v0.92 live (PID 1455): `immersive combat: pitch preserved (21.77) on combat entry (no pitch target)` -> pitch reset
  fixed (user: "pitch was preserved which is great").
- Intro: `foreign camera 0x251055c40 (trigger=0x…3ebc)` -> `resume glide START from=(296.25,32.14,2.25)
  to=(294.81,37.48,-6.37) dist=10.2m pitch=52.42` -> END. Stock intro + continuous glide accepted.
- Enemy turns: `actionModeSuspend -> 0` then three foreign spider cameras (`0x…3fdf`, `0x…3ebc`, `0x…3ebc`) with no
  glide between them (player camera never returned in between -> no `resume glide SKIP` either); single glide at the
  return to the player's turn (`from=(295.13,36.21,-8.84) to=(294.81,37.48,-6.37) dist=2.8m`). Spider-to-spider
  camera selection is stock engine behaviour; user: leave it alone for now.
- Parked features documented in `docs/FUTURE_CONSIDERATIONS.md`: combat-intro hold (option exists, ineffective until
  the engine's cinematic camera path is understood), enemy-turn camera selection, plus remaining parity/verification
  backlog (GetFloorLevel, planar ally, wildshape/elemental live checks, unstable bounds, FTB 1->0, recenter/focus,
  real controller/split-screen, custom preset import, polish). README docs list updated.

## 2026-12-29 ~10:45: v0.93 - custom preset import in R3 menu + wider template probe; custom preset loading verified live

- Custom presets: reload_all already loads `/data/ttpc/presets/<name>.json` for any active_preset.txt name (verified live on
  PID 1455/v0.92: uploaded custom_test.json (copy of relysia_default with CloseValue 2.55) + active_preset=custom_test
  -> `settings reloaded (preset custom_test): ... close_zoom=2.55 ...`; restored -> `settings reloaded (preset
  relysia_default): ... close_zoom=2.50 ...`; test files deleted). The ShellUI overlay and web UI already list every
  JSON in that folder. v0.93 adds the upstream `_manifest.json` JSON string-array model to the R3 menu preset picker:
  `preset_list_refresh()` appends manifest names to the built-in list (max 40), logs `preset list: N entries (M custom)`.
- v0.93 also widens the client template probe (planar ally) from offsets 0x40..0x88 to 0x20..0xF0 (max 12 logged
  candidates, PublicSplitScreen-only candidates filtered out) to locate the PS5 ecl::Character.Template pointer.
- dist/ttpc.elf 224216 bytes md5 02173be7..., staged. config pad_verbose=1 set for real-controller pad-index capture.
- Pending live verifications (need user at console): relaunch for v0.93 (probe lines), FTB 1->0 on leaving TB combat,
  action-window recenter, real pad index, wildshape forms (Lv10 druid), unstable bounds, planar ally.

## 2026-12-29 ~10:48: v0.94/v0.95 - manifest parser host-tested; planar probe result; content-gated items closed as unverifiable

- v0.94 (PID 1620): JSON string-array manifest parsing moved to `core/preset_manifest.h` + `host_tests/test_preset_manifest.cpp`
  (`RESULT: ALL PASS (preset manifest: append, dedup, invalid stems, cap, malformed, long names)`); all other host
  tests + overlay model test (31 rows) re-run PASS.
- v0.94 live planar probe (candidate qword offsets 0x20..0xF0 on `g_char`): only status-name objects resolve via
  FixedStrings (offsets 0x58/0x60/0x68/0x90/0x98/0xA0/0xA8/0xB0/0xB8/0xD0 -> PublicSplitScreen / VFX_LevelUp / Kill);
  no template names, no "PlanarAlly" candidate. Client-side `CharacterTemplate` name is not reachable this way on the
  PS5 build; planar ally detection stays inactive (harmless) and is unverifiable without a planar-ally save (user
  confirmed none of their saves have a planar ally, a Lv10+ druid, or Steeped In Bliss).
- Content-gated verifications closed as "code complete, cannot be live-verified with available saves": all-15
  wildshape forms / myrmidon elemental flag (Lv10+ druid), planar ally, unstable bounds (COL_RESONANCESTONE_BUFF).
  Documented in docs/FUTURE_CONSIDERATIONS.md.
- v0.95 (`dist/ttpc.elf` 224216 bytes md5 8dbe4255..., staged): pad-index log no longer gated by pad_verbose (so the
  per-frame `pad:` verbose log can stay off; pad_verbose reset to 0 in config), planar-probe candidate logging removed
  (only logs on an actual PlanarAlly match). Needs relaunch to load.

## 2026-12-29 ~10:56: v0.94 full combat session live evidence (FTB 1->0, action recenter, pad index, enemy-turn glide skip)

Full round played on v0.94 (PID 1620, log run 6869 lines) - live evidence captured:
- FTB leave debounce: `auto FTB: 1 -> 0 after 701 ms clear debounce (IsInFTB=0 IsInTurnBasedMode=0 ...)` and
  `auto FTB: 1 -> 0 after 714 ms clear debounce ...` (two combats) -> upstream 700 ms falling-edge delay verified.
- Action-window recenter (BootstrapClient Tick #2): 9x `script bridge: action recenter window start (inputLock) trig=...`
  and 9x `script bridge: recenter (action window) drift dest=(...) trigger=(...) -> target y=..` ->
  combat recenter/focus bridge verified live (in addition to the earlier SelectMode-exit recenter lines).
- Real-controller pad index: 602x `pad index: slot 1 (native=1) -> pad 0` during physical DualSense camera input ->
  v0.59 pad-index capture verified with a real controller (single pad; 2-pad split-screen still needs 2 controllers).
- Enemy-turn glide skip (v0.92): 7x `resume glide SKIP (enemy turn, input controller inactive) dist=...` (3.7-19.1 m) ->
  no glide between consecutive enemy cameras; `resume glide START` 3x (incl. intro 14.4 m) at real returns.
- Party switch (16x `character switch: controlled handle ...`) works; transient `trigger transform lookup failed
  (trig=0xffc0000000000000)` logged during switch frames (invalid handle from camera during switch; harmless, to be
  silenced in polish).
- R3 menu opened (`menu: open`, `preset list: 10 entries (0 custom) from built-ins`, `menu: settings saved`) - built-in
  list refresh works; manifest custom preset listing test prepared (custom_example.json + _manifest.json uploaded).
- `immersive combat: pitch preserved (21.43) on combat entry` verified again.

## 2026-12-29 ~10:58: R3-menu manifest custom preset verified live; final status of all verification items

- v0.94 PID 1620: `menu: open` -> `preset list: 11 entries (1 custom) from manifest` -> `menu: settings saved to config.txt`
  with custom_example.json + _manifest.json (test files removed afterwards). R3-menu custom presets verified.
- Verified live so far (all on PS5 PID 1620 v0.94 unless noted): close/far framing, FOV/offsets, zoom limits, pitch
  unlock, position lock, presets (built-in + custom hot-reload + manifest in R3 menu), R3 menu, shellui overlay rows/
  picker/status popup, capture lease, pitch preserved on combat entry (21.43), stock intro + continuous resume glide,
  enemy-turn glide skip (7x), FTB 0->1 and 1->0 (701/714 ms), action-window recenter (9x), SelectMode-exit recenter,
  real-controller pad index (602x pad 0), character switch, wildshape cat in/out height + status auto-detection,
  all-15 height table coded, planar probe scanned (no template names found), host tests + overlay model test pass.
- Remaining / not verifiable:
  * content-gated (no save exists, user confirmed): Lv10+ druid wildshape forms (myrmidon/elemental flag),
    planar ally detection (inactive; client template name not reachable via probe), Steeped in Bliss unstable bounds.
  * split-screen two-pad routing: needs a second physical controller (single-pad real controller verified).
  * PS5 GetFloorLevel: unlocated (documented RE notes); far-view floor clip uses ground-pivot heuristic.
  * v0.96 staged (md5 833c45a7...): polish - silences transient invalid-handle trigger-lookup log during character
    switch + v0.95 pad-index log unconditional/probe log filter. Needs relaunch to load.

## 2026-12-29 ~11:05: v0.97 - move settings to the in-game ShellUI overlay (R3 menu becomes fallback only)

- User request: move away from relying on the R3 kernel-toast menu and use the in-game mod menu (ShellUI overlay,
  L3+R3) instead.
- Delta found: overlay rows (31) lacked 7 options that only existed in the R3 menu/config: Position lock, Zoom lock,
  Pitch unlock, Pitch center (deg), Pitch far (deg), L2/R2 pitch remap (TriggerPitch), FPS panel. (Close view and
  shoulder flip are runtime toggles bound to Square/Triangle, already shown as info rows in Global.)
- v0.97 changes:
  * `shellui_overlay/rows.json`: new Global tab section "Camera & Input" with 7 rows (38 rows total):
    position_lock(PositionLock, default true), zoom_lock(ZoomLock, true), pitch_unlock(PitchUnlock, true),
    trigger_pitch(TriggerPitch, false), pitch_center(PitchCenterDeg 8), pitch_far(PitchFarDeg 40), fps_panel(FpsPanel, true).
    Uploaded to /data/ttpc/overlay/rows.json (38 rows on console); overlay loads rows at start.
  * `apply_mcm_json` in ps5/ttpc/main.cpp now reads PositionLock, ZoomLock, PitchCenterDeg, PitchFarDeg, TriggerPitch,
    FpsPanel (PitchUnlock already read) from settings.json / presets.
  * overlay model host test updated + extended: rows=38, Global entries 22 (4 sections), Camera & Input labels/values,
    FpsPanel toggle writes settings.json, PositionLock/ZoomLock/PitchCenter/PitchFar/TriggerPitch/PitchUnlock display ->
    `overlay_model host tests PASSED (rows=38, 4 tabs + preset picker)`.
  * dist/ttpc.elf v0.97 md5 b8f76c12..., staged. Toast on load now says "hold L3+R3 0.6s for menu".
- README updated: ShellUI overlay = primary in-game mod menu; R3 menu = fallback only. Needs relaunch (plugin) and
  overlay host re-inject (overlay payload reads rows.json at init) to pick up the new rows.

## 2026-12-29 ~11:08: v0.98 - probing the native camera collision/placement query (0x38c3bd0) for a proper floor query

- RE finding: native UpdateCamera computes ArmCollisionDistance via `call 0x38c3bd0` at 0x38b87cd / 0x38b8aa5 /
  0x38b953f / 0x38b9e51. Args (SysV): rdi=out struct (0x30 B, +0x18 float = hit fraction / 0x7f7fffff no-hit),
  rsi=a1 (UpdateCamera arg1), rdx=context object (r12; derived from [rsp+0x60] chain: a bitset/component query
  object -> [rax+0x90] -> [+0x30]), rcx=TargetCurrent vec3, r8=point along the camera arm, r9d=flag (cam+0x18a),
  xmm0=radius (camdef+0xe0). Inside: reads singleton [0x88b70e0], builds a query and calls vtable +0x78 - a physics
  sweep/overlap between the two points.
- v0.98 (`dist/ttpc.elf` 224456 bytes md5 48a858e8..., staged) adds a 14-byte entry hook on 0x38c3bd0 (20-byte
  prologue copied to trampoline: push rbp; mov rbp,rsp; push r15/r14/r13/r12/rbx; sub rsp,0xb8) that logs the first
  6 calls (`query probe #n: out= a2= a3= from=(..) to=(..) flag= radius= -> ret= out=(8 floats)`) and forwards.
  Purpose: capture the real context pointers (a2/a3) and confirm the from/to/out semantics at runtime, then call the
  query from the plugin with a downward segment from the camera position to get true floor height for the pitch/zoom
  floor clip (replacing the ground-pivot heuristic).

## 2026-12-29 ~11:12: v0.98 probe results (menu-origin frames) + v0.99 in-game query / floor probe

- v0.98 loaded clean (PID 1785, base 0x11778000, cam query hook entry=0x1503bbd0 tramp=0x4f8b58f00, crash.log 0 B).
  First 6 calls of 0x38c3bd0 were all main-menu/loading camera frames: from=(0,0,0) (or (0,-0.917,0) once),
  to=(1.551,1.199,-1.551) rotating (~2.5 m orbit around world origin), a2=stack ptr, a3=0x200a82c40 (heap, world object),
  out=(0,0,0,0,0,0,7f7fffff,0) = no hit. Confirms result layout: out+0x18 = hit fraction, 0x7f7fffff = no hit;
  argument `p_to` is an OFFSET added to `p_from` inside 0x38c3bd0 (sweep = from -> from+to).
- v0.99 (`dist/ttpc.elf` 224640 bytes, md5 28fb7579..., staged):
  * cache a2/a3 in hook_cam_query (g_query_a2 / g_query_a3).
  * query probe logs only world-space calls (|from| > 10, cap 12) + a3 vtable word + a2 word0.
  * floor_probe_try(): after the native UpdateCamera call in hook_update_camera (every 1.5 s, cap 24) computes
    camera Pos = cam+0x48 + rot(cam+0x70) * cam+0x54, calls 0x38c3bd0 with from=(pos.x,pos.y+0.5,pos.z),
    to=(0,-20,0), flag=1, radius=0.05, then logs `floor probe #n: ... frac= hitY= floorMinusR= outPos=`
    vs rootY (cam+0x24.y) and pivotY (cam+0xC8) - validates floor semantics against the known ground pivot.

## 2026-12-29 ~11:15: v0.99 in-game floor query probe - native sweep gives the true floor height

- v0.99 injected into PID 1950 (relaunch, base 0x130b8000, crash.log 0 B). 12 world-space query probes logged:
  `query probe #n: a2=0x7ee264e58 a3=0x200c82c40 a3vt=0x1b914380 a2w0=0x200f33d00 from=(273.469,42.363,-18.570)
  to=(-1.747,1.219,-1.309) flag=1 radius=0.100` -> from = cam+0x48 world root, to = arm offset (len 2.5 m),
  a3 = stable heap world object, a2 = stable UpdateCamera arg2 filter context.
- 24 downward floor probes `from=(camPos.x, camPos.y+0.5, camPos.z) to=(0,-20,0) radius=0.05`:
  * floor probe #1: camPos=(271.51,43.73,-19.56) rootY=42.36 pivotY=40.88 -> frac=0.1646 hitY=40.934
    o0..2=(0.00,1.00,0.00) o3..5=(271.51,40.88,-19.56)  -> contact point y == pivotY 40.88 (delta 0.00)
  * #5 pivotY=38.48 -> contact y=38.44; #6 pivotY=36.25 (slope) -> contact y=36.39, normal (0.19,0.96,0.19)
  * #7/#8 camera over a lower floor than the character: pivotY=38.42 -> contact y=36.44 (the exact case the
    ground-pivot heuristic gets wrong); #9-#24 flat: contact y=40.88 == pivotY.
  => result layout confirmed: out+0x00 normal, out+0x0c contact point, out+0x18 fraction, 0x7f7fffff = no hit.
- Session perf during v0.99 (incl. 1.5 s floor probes): 159 frame-stats lines, fps 59.9-60.0, mean 16.68 ms,
  max frame 17.0-17.2 ms, wrap_us pre 46-48 / upd 79-83 / post 8 us; frames.csv 10,351 frames: mean 16.68 ms,
  p99 17.24 ms, 1 frame >33 ms (first plugin frame 53.8 ms), hook max pre 211 us / upd 180 us / post 94 us.

## 2026-12-29 ~11:17: v1.00 - real PS5 floor query wired into far-view AdjustCameraZoomForPitch

- `native_floor_query(x, y_top, z, depth, radius, &floorY)`: calls the native camera query helper 0x38c3bd0 via
  the trampoline with cached a2/a3, from=(x,y_top,z), to=(0,-depth,0), flag=1, radius 0.05; accepts only hits
  with upward normal (o[1] > 0.2) on the swept column; returns contact point Y = o[4].
- `far_floor_clip_update()` (far view only, UnlockedPitchLimitClipping on) now mirrors upstream
  `AdjustCameraZoomForPitch`: candidate camera pos = desiredRoot(cam+0x24) + rot(cam+0x70) * desiredZoom;
  floor from native_floor_query at that XZ (sweep from camY+0.5 down 40 m; if no hit - camera below floor - from
  rootY+1.0 down 80 m); old cam+0xC8 ground-pivot heuristic kept only as fallback when the sweep finds no hit.
  Steps currentZoomA/B down via ttpc::FarFloorClipZoom as before; log now
  `far floor clip: zoom X -> Y (floor y=.. src=1|2|0 pivot y=.. camera y=.. root y=.. rot.y=..) slot=N`.
- cam-query probe logging + periodic floor probe removed (hook_cam_query now just caches a2/a3 and forwards).
  Build: dist/ttpc.elf 224544 B md5 f747671f0423fef71225870539b7c700, staged. Host tests all PASS.
- Open: live exercise of far-view floor clip with the real query (need relaunch to load v1.00, far view zoom ~10,
  tilt camera up) + close-view dynamic pitch clamp unchanged (upstream only runs AdjustCameraZoomForPitch in far view).

## 2026-12-29 ~11:27: v1.00 live floor-clip test analysis -> v1.01 fix (ledge override + spring write)

User far-view test on v1.00 (close view OFF, tilted up): mostly above the floor but rubber-bands near ledges and
clipped into the floor several times. Log analysis (345 status rows + 109 `far floor clip` lines):
- GOOD: real query floor values: flat ground floor y=40.89 (pivot 40.88), slopes `floor y=40.57..40.93`, and at
  steep pitch src=2 finds the platform floor 40.88 when the desired-zoom candidate is underground:
  `zoom 10.00 -> 1.50 (floor y=40.88 src=2 ... camera y=32.52 root y=42.48 rot.y=-0.996)` -> camY 40.99.
- BUG (clipping): row `#2440 clipZ=9.27 zb=9.27 z64=1.82 z68=1.82 rot.y=-0.825 camY=34.83 pivotY=40.88`:
  our v1.00 clip started from desiredZoom/currentZoomB, queried the floor at the desired-zoom XZ which was beyond
  a ledge (floor y=34.65, lower terrace), and wrote currentZoomA/B=9.27 -- overriding the native arm-collision
  zoom (z64/z68=1.82) that had correctly stopped the camera at the platform edge. Camera then hung below the
  platform floor (camY 34.83 vs floor 40.88) -> visible clip into the floor.
- BUG (rubber band): floor under the desired-zoom candidate jumps discontinuously between lower terrace 34.65 and
  platform 40.88 as the candidate XZ crosses the ledge edge (log: `9.80 src=1 floor 34.65` then `1.61 src=2
  floor 40.88` at rot.y -0.82 -> -0.93); plus v1.00 wrote currentZoomB (0x58, the native zoom-spring state),
  fighting the native spring and collision-limited zoom (e.g. #1740 clipZ=2.26 vs zb=9.68, #2100 zb=4.89).
- Upstream reference (ersh1/BG3_NativeCameraTweaks src/CameraTweaksManager.cpp AdjustCameraZoomForPitch):
  starts from currentZoomB, loops `do { cameraPos = desiredRoot + rot*finalZoom; GetFloorLevel(cameraPos);
  if (camY < floor+offset) { finalZoom -= 0.01; write currentZoomA/B; } } while (underFloor);` -> re-queries the
  floor at every 0.01 step and only steps down, never above the current zoom.
- v1.01 fix in far_floor_clip_update():
  * base/cap = native currentZoomA (0x54) at the cave (already includes native arm collision) -> never increases
    zoom above the native collision-limited value; no more ledge override clipping.
  * candidate camera pos = unkRootB (0x48) + rot (0x70) * z (exact native final-position formula); floor via
    native_floor_query (sweep under candidate; if candidate below floor, sweep from rootY+1.0 down 80 m).
  * loop re-queries the floor after each step (ttpc::FloorClipNextZoom(z, rootY, rotY, floorY, off, 0.5, 0.01)):
    direct jump to the largest 0.01-grid zoom clearing the current floor, then re-query at the new position and
    repeat (same result as the 0.01 loop when the floor is unchanged, re-validated at ledges); no floor -> stop.
  * writes ONLY currentZoomA (0x54); currentZoomB (0x58) left native so the zoom spring handles ease in/out.
  * removed pivot fallback (upstream stops when no floor is reported).
  * log: `far floor clip: zoom X -> Y (floor y=.. src=1|2 root y=.. rot.y=.. it=N) slot=N`.
- core/camera_math.h: added inline FloorClipNextZoom + host test cases; all host tests PASS.
- dist/ttpc.elf v1.01 224544 B md5 (staged). Needs relaunch to load.

## 2026-12-29 ~11:40: v1.01 far-view floor clip LIVE VERIFIED + texture-loading investigation (not the mod)

- v1.01 (PID 2282, base 0x2130000, hooks clean, crash.log 0) far-view tilt-up test: 10 `far floor clip` lines, all
  `src=1` (floor under camera), 2 iterations each, tiny final-grid clips only (e.g. `zoom 4.08 -> 4.07 floor y=40.91
  rot.y=-0.361`, `1.57 -> 1.56 floor y=40.88 rot.y=-0.957`) because native arm collision already stops most of the
  descent; camera stays >= floor+0.1, 60 fps (mean 16.69 ms max 17.17 ms, wrap pre 46 / upd 81 / post 8 us).
  User: "that's working well". Matches upstream TTPC (CameraZoomHook gates AdjustCameraZoomForPitch to
  !IsCloseViewMode && !IsSelectorModeActive; PitchControl.cpp 160-202).
- Note: in close view, tilting all the way up (pitch -56..-75 in the same session, close_view=1) still puts the
  camera below the floor (camY 40.06-40.64 vs floor 40.88) - upstream behaviour (floor clip is far-view only;
  close view overrides zoom without collision). The v0.36 close-view pitch clamp was removed in v0.52 for parity.
  Optional port-side enhancement if desired: run the same floor clip in the close-view branch.
- Texture loading investigation (user asked if slow texture load-in is our mod): NOT our mod.
  * our overhead on v0.99/v1.01: fps 59.9-60.0, frame mean 16.68 ms, p99 17.24 ms, wrapper pre 46-48 / upd 79-83 /
    post 8 us (~0.8 % of a frame); only 1 frame > 33 ms in 172 s (first plugin frame 53.8 ms); logging async
    (background thread, ring buffer, ~2-3 KB/s), no asset/texture/pak code touched.
  * installed game content: /data/homebrew/PPSA14002-app (139 files, 165 GB extracted dump mounted through
    ShadowMountPlus nullfs + backport/fakelib); Data/Mods contains only official GustavX/Story (no user mods).
  * only injected process code is ttpc.elf; nexHEN plugins.ini still lists our old Gate-G0 test plugins
    ttpc_hello.elf / ttpc_probe.elf (harmless, last ran pid 882; cleanup pending); ShellUI overlay host not attached
    this session (overlay.log last write 00:19).
  * Conclusion: slow texture stream-in is the game's own VirtualTexture paks read from the unpacked/nullfs install;
    A/B test = relaunch without injecting ttpc.

## 2026-12-29 ~11:45: console cleanup

- /data/nexHEN/plugins/ini: removed the two Gate-G0 test autoload entries (ttpc_hello.elf, ttpc_probe.elf);
  header + [PPSA14002] section kept. /data/nexHEN/plugins/ now only contains ttpc.elf (v1.01, md5 bc037d20...).
- Deleted stale test ELFs: ttpc_hello/probe/mhook/hook/hook3..10/padprobe.elf.
- Deleted obsolete RE/test artifacts from /data/ttpc: hello.log, probe*.log, singleton.bin, code_sample.bin, hook.log,
  hook_mask.txt, padprobe.log, fakesignin.log, fswprobe.log, zzz_payload.txt, min_libc.log (kept plugin_to_load.txt /
  nexload.log used by injection tooling and all current mod files).

## 2026-12-29 ~11:47: v1.02 - floor clip in close view too (port-side improvement beyond upstream)

- User chose to have the close camera never sink below the floor (upstream TTPC only runs AdjustCameraZoomForPitch
  when !IsCloseViewMode && !IsSelectorModeActive, so close view clips at pitch < ~-40 deg).
- Refactor: shared floor_clip_zoom_at(cam, z0, res) (start from z0, iterative floor query at unkRootB + rot*zoom,
  only steps down, re-queries after each step, reports z/floor_y/src/iters/clipped); far_floor_clip_update uses it.
- Close/selector branch in ttpc_after_zoom_update: computes the clip on the eased close zoom (g_cur->floor_clip_eased_zoom)
  and writes the clipped value to currentZoomA/B (0x54/0x58); the eased target state is untouched so the camera
  eases back out to the normal close zoom when clear. Logs `close floor clip: zoom X -> Y (floor y=.. src=.. it=..)`
  rate-limited (30 calls / 0.2 m). Needs live verification + frame-cost check (one extra sweep per close-view frame).
- dist/ttpc.elf 224768 B md5 (staged; console /data/nexHEN/plugins/ttpc.elf updated). Host tests all PASS.

## 2026-12-29 ~11:56: v1.02 close-view floor clip test -> partial only; root causes found -> v1.03

- v1.02 live (PID 2447, 3782 lines, crash 0): `close floor clip` fired 34x (all src=1, iters 2-4, e.g. 2.50 -> 1.48 at
  pitch -85), 60 fps; but 55/63 status rows with steep close-view up-look still had clipZ=2.50-2.44 (camera under
  floor) -> clip only worked intermittently. Two root causes found:
  1. Query start: floor_clip_zoom_at swept from cy+0.5 first; once the candidate camera is >0.5 m below the real
     floor, that start is underneath the floor/platform, so the sweep missed it and reported a lower collider
     (terrain ~1 m below, floor y~39.9-40.0) as the floor -> "clear" (no clip) or tiny clip (2.46/2.42).
     v1.03: always sweep DOWN from qtop = max(cy, rootY) + 0.02 (above both camera and character root, below any
     ceiling) -> first upward hit is the standing surface at the candidate XZ (platform/terrain), even when the
     candidate itself is deep under the floor.
  2. Native camera position uses prevZoom_15C (0x38baa82: unkRootB + rot * [cam+0x15c]); [0x15c] is only copied
     from currentZoomA (0x54) at 0x38baa65-0x38baa6a under gates (incl. |zoomDelta 0xa4| > eps, mode flags,
     cam+0x13c). v1.02 wrote only 0x54/0x58, so a clipped 0x54 did not always reach the rendered position.
     v1.03 writes 0x15c directly in the close/selector branch (same value as 0x54/0x58); status prints z15c and the
     close clip log prints z15c (before write) + zd (zoomDelta).
- v1.03 (dist/ttpc.elf 224712 B md5 staged; console /data/nexHEN/plugins/ttpc.elf updated). Needs live retest.

## 2026-12-29 ~12:05: v1.04 - polish pass + close-view up-look cap (-45 deg default) + overlay lease/liveness fixes

- Close-view up-look cap: new config `close_pitch_min_deg` default -45.0 (also settings.json key `ClosePitchMinDeg`,
  overlay row Global -> Camera & Input -> "Close Up-Look Limit (deg)", slider -85..0; -85 = upstream unlimited).
  Applied in pitch_control only while close view is active (close_view && g_active && !action_suspend && not
  combat/TB/tactical); far view keeps -85. Stops the close camera swinging under the character's feet / straight up
  under characters; the floor clip (v1.03) stays as the safety net for slopes/ledges.
- Tidy-ups:
  * autoStatus2: status-name list only logged on first scan or when wildshape/unstable/elemental state changes
    (transient VFX statuses no longer spam the log); sig trimmed to 200 chars.
  * log volume: default log_period 0 (no periodic status spam; events + frame stats remain), console config.txt set
    to log_period=0; config.txt now also stores close_pitch_min_deg=-45.00.
  * overlay rows.json: 39 rows (added close_pitch_min), fixed stale descriptions (floor_clip now close+far,
    combat_intro_hold duplicate text, trigger_pitch wording); console rows.json updated (39 rows).
  * overlay unload/reload: overlay consumes /system_tmp/ttpc_overlay_unload on exit (v1.04 start also clears a stale
    marker), closes model cleanly, heartbeats /system_tmp/ttpc_overlay_ready every ~400 ms; plugin treats the overlay
    as alive only when the marker mtime is < 6 s old and drops a stale capture lease / request (unlinks request when
    the heartbeat is lost) so a crashed overlay can't leave L3+R3 swallowed or the game pad neutralised.
  * rebuilt shellui_overlay/bin/ttpc_overlay_payload.elf + host_loader/bin/ttpc_overlay_host.elf; re-injected into
    SceShellUI PID 58 via port 9021: overlay.log shows `model rows=39 presets=8`, Game scene attached, pad handle
    opened; /system_tmp/ttpc_overlay_ready present and being heartbeated.
- v1.04 plugin staged (dist/ttpc.elf 224752 B md5 320d8276...). Host tests (plugin + overlay model rows=39) PASS.

## 2026-12-29 ~12:07: v1.04 live load (PID 2613) + overlay re-inject (rows=39, heartbeat verified)

- Game relaunched, v1.04 injected PID 2613 (base 0x45b24000, all 7 hooks clean, crash.log 0 B). Config log_period=0
  -> no periodic status spam (event logs + frame stats only); close_pitch_min_deg=-45.00 present.
- Overlay host re-injected into SceShellUI PID 58: first attempt exposed a heartbeat bug (open(O_TRUNC) on a 0-byte
  marker did not advance mtime -> plugin v1.04 liveness would consider the overlay dead). Fixed: heartbeat writes
  "1\n" every ~400 ms. Old overlay unloaded cleanly via /system_tmp/ttpc_overlay_unload ("unload requested" ->
  "exit", marker consumed and removed, no ttpc files left in /system_tmp). Re-injected fixed host:
  `ttpc_overlay: model rows=39 presets=8`, Game scene attached, pad handle=54723586; /system_tmp/ttpc_overlay_ready
  is 2 bytes with fresh mtime. Awaiting user test: close-view -45 deg cap + overlay menu row check.

## 2026-12-29 ~12:13: v1.05 - overlay idle-fade fix, optional view-mode popup, close up-look yaw diagnostics

- User feedback on v1.04: -45 deg close up-look cap good; far view look-up fine. Issues: (a) in close view at the
  cap, swinging yaw left/right makes the camera jump forward/back a bit; (b) opening the L3+R3 menu: it disappears
  after a few seconds and a "L3+R3 camera" hint popup appears; (c) make the view-mode-change popup optional, default
  off.
- Overlay fixes (rows.json + main.cpp + host test, rows now 40, host-test PASS):
  * timing.idle_fade_ms 6000 -> 0: the open menu no longer auto-fades into the OpenHint "L3+R3 camera" pill when
    idle (hint code kept for configurable idle_fade_ms > 0; test updated).
  * new Global -> Camera & Input row "View Mode Popup" (toggle, key StatusPopup, default OFF): main.cpp only shows
    the Square-hold camera status popup when StatusPopup is ON.
  * rebuilt payload/host, unloaded old overlay cleanly (unload marker consumed, ready marker removed), re-injected:
    overlay.log `model rows=40 presets=8`, Game scene attached, pad handle opened, ready marker 2 bytes fresh.
- Close up-look yaw jump: v1.04 log's 47 `close floor clip` lines show the clip zoom steady at ~2.10-2.14 with flat
  ground floor 40.88-40.93 while at the cap, so the jump cause isn't visible in event logs. Added diagnostic config
  `clip_debug` (default 0, console temporarily 1) logging `clipdbg: eased= clipped= final= floorY= src= it= rotY=
  yaw= root=(...) z15c= z54=` every 12 calls in the close/selector branch; v1.05 plugin staged (md5 19fdc7bd...).

## 2026-12-29 ~12:19: v1.05 clipdbg root cause of the yaw "jumps" -> v1.06 fix

- v1.05 live (PID 2782) clipdbg at close up-look cap (-45 deg, rotY=-0.707, rootY 42.47, floor 40.88): clip alternates
  clipped=1 (final 2.10) at yaws near +-0.78, +-2.36 ... and clipped=0 / it=0 (final 2.500, z15c=2.500) at most other
  yaws -> camera bounces 2.10 <-> 2.50 m (0.4 m forward/back) while swivelling = the reported jump.
- Cause: floor_clip_zoom_at validated the rotation vector with the L1 sum |x|+|y|+|z| in (0.5, 1.5). For a unit
  rotation vector the L1 sum ranges 1.00..1.73; at pitch -45 deg it is 0.707*(|sin|+|cos|)+0.707 = 1.414..1.707, so the
  check only passed near diagonal yaws (L1 >= 1.5) and returned early (it=0, no clip) elsewhere.
- v1.06: L2 norm check rl2 in (0.25, 2.25). Host tests PASS. dist/ttpc.elf md5 a268d8bb..., staged. clip_debug stays 1
  on console for this verification round.
- Overlay v1.05 confirmed by user: menu stays open (no auto-fade/hint) and view-mode popup optional default off.

## 2026-12-29 ~12:22: v1.06 live verified (yaw jump fixed) + vanilla relaunch for texture A/B test

- v1.06 (PID 2947): clipdbg at up-look cap: 66/66 cap rows clipped=1 (v1.05 had ~half clipped=0), all yaws from -3.11
  to +3.11 -> floor clip now active at every yaw; user: "cool, looks good". frame stats 59.9 fps mean 16.69 ms max
  17.95 ms wrap pre 49 / upd 98 / post 6 us. clip_debug reset to 0 in console config.
- Relaunched the game WITHOUT injecting ttpc for the user's texture-loading A/B test (vanilla run; overlay host in
  ShellUI stays idle/closed and fails closed without the plugin's capture ack).

## 2026-12-29 ~12:28: wrap-up for v1.06 - release packaging, docs, sharing readiness

- Final state: v1.06 (`dist/ttpc.elf` md5 a268d8bb..., overlay host `host_loader/bin/ttpc_overlay_host.elf` built
  12:12 with rows=40 payload; console has ttpc.elf v1.06, rows.json 40 rows, overlay injected, config log_period=0,
  clip_debug=0, close_pitch_min_deg=-45).
- Texture A/B test: vanilla relaunch (no ttpc injected, PID 3154) still showed slow texture load-in -> confirmed
  game/extracted-install environment, not the mod.
- Added: COPYING (GPL-3.0 text), README rewritten (v1.06 features, install, requirements, verified/limitations,
  layout, build, licensing; console IP placeholder, scripts read TTC_PS5_IP), docs/RELEASE_NOTES.md,
  scripts/make-release.sh -> dist/ttpc-ps5-v1.06-src.tar.gz (1.6 MB, 253 files; excludes logs/, screenshots/,
  host_tests/fn_38e1000.bin game-code sample, caches and compiled test binaries).
- docs/FUTURE_CONSIDERATIONS.md + VERIFY_CHECKLIST.md updated to v1.06 final state.

## 2026-12-29 ~12:35: repository packaging - git baseline + packages/ split (shellui-mod-menu extracted)

- Initialised git repo (branch main, tag v1.06). .gitignore excludes logs/, screenshots/, dist/, compiled payload/host
  binaries, host_tests/fn_38e1000.bin (game-code sample), compiled host test binaries, __pycache__.
- packages/ split (behaviour-preserving):
  * packages/shellui-mod-menu/{overlay,host_loader}: moved from shellui_overlay/ + host_loader/ (git mv); overlay-build.sh,
    ttpc_settings_ui.py (rows path), make-release.sh, README/RELEASE_NOTES updated. Rebuilt payload + host loader and ran
    overlay host tests: PASSED (rows=40).
  * packages/ps5-mod-kit/tools: moved tools/ (RE scripts); ps5ctl.py jxr path updated.
  * packages/bg3-ps5-camera: README scaffold documenting offsets/query boundary for the next extraction pass.
  * packages/README.md: package table, dependency direction, split-out order.
- Release tarball regenerated: dist/ttpc-ps5-v1.06-src.tar.gz (261 files).

## 2026-12-29 ~12:58: v1.07 - rename everything to ttpc (TTPC) with legacy data-dir compatibility

- Renamed: ps5/ttcp -> ps5/ttpc; dist/ttpc.elf; script ttpc_settings_ui.py; overlay payload/host ttpc_overlay_*.elf;
  markers /system_tmp/ttpc_overlay_ready / _unload; data dir /data/ttpc; namespace ttc -> ttpc; TTPC-PS5 banners/toast;
  namespace/symbol prefixes ttcp/ttcov -> ttpc/ttpcov; docs/readme/scripts strings. Local working folder ttpc-ps5
  (symlink ttc-ps5 -> ttpc-ps5 kept for the old path).
- Compatibility: plugin ensure_data_dir() creates /data/ttpc on start; if it did not exist and legacy /data/ttc does,
  copies config.txt, settings.json, active_preset.txt, camera_state.json/txt, overlay_state.json, presets/*.json and
  overlay/rows.json (never overwrites existing files). Overlay (host_glue / main) resolves /user/data/ttpc if present
  else /user/data/ttc for config/presets/lease/status/log paths.
- Console: copied data files /data/ttc -> /data/ttpc (16 files incl. 9 presets + overlay/rows.json); uploaded
  dist/ttpc.elf (241288 B) -> /data/nexHEN/plugins/ttpc.elf and removed old ttcp.elf; rebuilt nexload.elf (reads
  /data/ttpc/plugin_to_load.txt); unloaded old overlay via legacy marker, injected new host
  (ttpc_overlay_host.elf 892800 B): /data/ttpc/overlay.log shows rows=40 presets=8 (/user/data/ttpc/settings.json),
  /system_tmp/ttpc_overlay_ready present. Relaunched game + injected: TTPC-PS5 v1.07 start pid=3319 cfg_file=yes
  close_view=1, crash.log 0 bytes.
- Builds/host tests: plugin 241288 B, overlay payload 724880 B, host loader 892800 B, overlay host-test rows=40 PASS.

## 2026-12-29 ~13:10: v1.07 live sanity PASSED + overlay row-limit fix + legacy /data/ttc removed

- User live test on PID 3319 (v1.07, /data/ttpc): L3+R3 menu opens/closes (Circle), presets list 9 intact after data
  migration, View Mode Popup ON -> Square popup shown on close/far toggle, OFF -> no popup; settings written to
  /data/ttpc/settings.json (StatusPopup=false, FpsPanel=true, ClosePitchMinDeg=-45); 10x overlay capture ON/OFF in
  ttpc.log; overlay.log open/close via capture lease; 59.9 fps mean 16.68 ms max 17.24 ms; crash.log 0 bytes.
- Bug found during test: Global tab has 24 entries (20 rows + 4 section headers) but PUI widget pool kMaxRows was 20
  -> last 4 rows (Far/Aim Pitch, FPS Panel, Close Up-Look Limit, View Mode Popup) were not drawn. Fixed kMaxRows
  20 -> 32, rebuilt overlay payload/host, unloaded+re-injected live (rows=40), committed 1460d79, tag v1.07 updated,
  release asset replaced (ttpc-ps5-v1.07-src.tar.gz 1709952 B md5 3e59fde7...).
- Legacy /data/ttc (incl. old 89 MB ttcp.log) deleted via FTP after verification; only /data/ttpc remains.

## 2026-12-29 ~13:12: v1.08 - phase-2 package extraction (ps5-mod-kit mem/hook helpers + bg3-ps5-camera module)

- New packages/ps5-mod-kit/include/ps5kit_mem.h (rd64/rdf/wrf/rdvec3/wrvec3/valid_entity_handle ...) and
  ps5kit_hook.h (ps5kit_emit_abs_jmp + w32/w64) — removed duplicates from ps5/ttpc/main.cpp.
- New packages/bg3-ps5-camera/include/bg3ps5_camera.h + src/bg3ps5_camera.cpp: camera hook/struct/offset table for
  PPSA14002 v01.800.905 (OFF_UPDATE_CAMERA/PITCH/SET_DEFAULT_ZOOM/CAM_QUERY, DEF_*, CAM_* incl CAM_POS_ZOOM 0x15C),
  ttpc_cam_hook_query (context cache + forward), ttpc_cam_floor_query (downward sweep floor query), and
  ttpc_cam_floor_clip_at (iterative AdjustCameraZoomForPitch clip using ttpc::FloorClipNextZoom). main.cpp includes
  the headers and links bg3ps5_camera.cpp via ps5/ttpc/Makefile (-I package include dirs).
- Build: dist/ttpc.elf 241400 bytes, version strings v1.08; all host tests pass; release tarball
  dist/ttpc-ps5-v1.08-src.tar.gz (267 files). Behaviour unchanged. Staged to console; live sanity on next relaunch.

## 2026-12-29 ~21:35: v1.09 - far->close zoom ease + free look in far view with VanillaFarCamera

- **Far view -> close view zoom snap fixed:** `ttpc_after_zoom_update` now eases `floor_clip_eased_zoom` from the
  previous far zoom into the close zoom with `kCloseEnterZoomEaseTau` (0.28 s) when close-view framing activates
  (`close_enter_zoom_active` set in the `want_view` rising edge, cleared when settled or when leaving close view),
  then falls back to the normal 0.12 s floor-clip/zoom-lock ease. `floor_clip_eased_zoom` is seeded from
  `CAM_CURRENT_ZOOM_A` (not from target) so both vanilla-far and modded-far starts ease in. The native close->far
  spring already eased zoom-out via `0x54/0x58`; FOV follows `0x58` natively.
- **Far-view free look with VanillaFarCamera fixed:** `pitch_control` no longer returns the raw native default pitch
  when `is_vanilla_far_active()`. It runs the normal player pitch controller and adds
  `SlotState.pitch_follow_vanilla`: on toggling to far view with VanillaFarCamera on (or when far view starts), pitch
  follows the native zoom-dependent `vanilla` default until the player moves the pitch stick/trigger, then switches to
  player-controlled pitch. `pspeed` override is skipped only while following the native default (so the close->far
  pitch glide keeps vanilla smoothing). Normal far view (VanillaFarCamera off) is unchanged.
- Overlay row description for "Use Vanilla Camera in Far View" now notes free look still works. Plugin version
  strings -> v1.09; installer version 1.2 (embeds plugin v1.09, docs r1.11).
- Live test (PID 413, PS5 firmware 14.42, nexHEN v1.50 build 240, Shattered Sanctum save, config close_view=0,
  vanilla_far_camera=1, log_period=2):
  * far view free look: virtual-pad right stick up 0.7 s -> pitch164 31.72 -> -32.68; stick down -> -32.68 -> 35.93
    (previously frozen at 31.72 with VanillaFarCamera on).
  * far -> close toggle: clipZ/zb eased 10.00 -> 9.53 -> 8.39 -> 7.90 -> ... -> 2.0 -> 1.90 over ~1.2 s (no snap);
    pitch eased 35.93 -> 8.00.
  * close -> far toggle: native zoom-out clipZ 1.90 -> 4.73 -> 6.69 -> 8.03 -> ... -> 10.00, pitch followed native
    default 19 -> ... -> 31.72, then free look worked again (31.72 -> -14.79).
  * crash.log unchanged/empty; 60 fps; config log_period restored to 0 and game left in far view at 31.72.
- Host tests: test_camera_math, test_floor_clip, test_input_remap, test_anchor, test_glide, test_slots,
  test_script_bridge, test_pad_routing, test_preset_manifest, test_installer_ini ALL PASS.

## 2026-12-29 ~21:42: v1.10 - ease shoulder framing during far->close transition (no sideways jump)

- Cause of the remaining far->close sideways jump: the zoom/pitch eased, but `apply_close_view_defs` switched
  `camHorizontalOffsetMult_64` (and `camVerticalOffsetMult_68`) from the far baseline (exploration 0.0 / 0.8) to the
  close values (0.50 / 0.79) on the first transition frame, so the camera snapped sideways toward the shoulder while
  still zoomed out.
- Fix: `SlotState.close_enter_blend` (0..1) advances with the same `kCloseEnterZoomEaseTau` (0.28 s) while
  `close_enter_zoom_active` is set; `apply_close_view_defs` now interpolates each definition's HORIZ/VERT mult from
  its captured far baseline to the close target by that blend, and uses blend 1 outside the transition. FOV continues
  to interpolate natively from `currentZoomB` (0x58).
- Live test (PID 538, Shattered Sanctum save, `vanilla_far_camera=1`, `log_period=2`):
  * far -> close: `defE` horizontal eased `0.00 -> 0.00 -> 0.08 -> 0.12 -> 0.15 -> 0.19 -> ... -> 0.45 -> 0.49 -> 0.50`
    (vertical `0.80 -> 0.79`) in lockstep with zoom `clipZ 10.00 -> 9.53 -> 8.35 -> 7.77 -> ... -> 1.93 -> 1.90`;
    root moved continuously alongside `droot`; pitch eased `31.72 -> 8.00`. Close -> far: defE returned to
    `55.00, 0.00, 0.80`, pitch followed native default `19 -> ... -> 31.72`, zoom `1.90 -> ... -> 10.00`.
  * far-view free look after the round trip: stick up moved pitch to `4.68` (from 31.72); toggled close/far again to
    restore far view at pitch 31.72. crash.log 0 bytes, 59.9-60 fps.
  * Plugin version -> v1.10, installer 1.3; config restored to log_period=0 / close_view=0, camera_state close_view=0;
    RP stopped. Final plugin dropped in by watcher on next launch (test build PID 538 was the same code with v1.09
    version strings).

## 2026-12-29 ~22:12: v1.11 - clean zoom controls: L3 chord suppression + tap-R3 far zoom mode

- L3 + L2/R2 cleanup (pad GOT hooks): while raw L3 is held during gameplay (`g_cam_gameplay`, camera mode13c==1),
  the game's pad reads have L3 and L2/R2 masked, so native cursor mode (ToggleInputMode) and native Manage
  Party/Shortcut radial triggers do not fire. A short L3 tap (released with no trigger input) replays an 80 ms
  synthetic L3 press, so native cursor mode still works on a tap. L3+R3 is left to the overlay guard when the overlay
  runs, or passed through untouched as the game's Photo Mode chord when it does not. Stale cave ToggleInputMode skip
  flags are cleared on L3 release. Raw input for the plugin is unaffected (pad_poll calls the original scePadReadState).
- Alternative zoom without L3: `SlotState.zoom_mode` toggles on a quick R3 tap (<0.35 s) in far view (hold R3 >=
  0.45 s still toggles the fallback menu). In zoom mode, right stick up/down zooms instead of pitching (up = closer),
  using the same far_zoom_rate (8) * ControllerZoomMult (0.5) = 4 units/s. Tapping R3 again exits; entering close
  view clears zoom mode. A toast and log line announce the mode. Far zoom via L3+L2/R2 now also works with
  VanillaFarCamera (range comes from the baseline definition, e.g. 3.5..12).
- Far zoom dt now uses live `g_pre_dt` (clamped 0..0.1 s) instead of `g_smoothed_dt`: the smoothed value is only
  updated by the close-view position lock and was stale (~0.12 s) on the first zoom use, making the first zoom input
  jump ~7x too fast. Live test confirmed steady 4 units/s after the fix.
- Live test (PID 788, then earlier PID 664; Shattered Sanctum, log_period=2, camera_state close_view=1):
  * L3+R2 in far view: zoom 9.85 -> 6.45 over ~0.8 s (steady), no "L3 tap" log, no close-view SUSPENDED/cursor,
    no radial menu in an RP frame captured during the chord; raw frames showed zoom only.
  * tap R3 ON/OFF log lines; zoom mode ON + stick up 0.5 s: zoom 10.00 -> 7.93; stick down 0.5 s -> ~9.85; pitch
    stayed 40.00 (modded far). After R3 tap OFF, stick up moved pitch 40.00 -> 3.75 with zoom unchanged 2.48.
  * tap L3 alone in close view: log `L3 tap: l3SelectorActive -> 1` + `close-view framing SUSPENDED
    (cursor/selector mode)`, RP frame shows the game cursor UI; second tap clears both.
  * VanillaFarCamera=true (settings.json temp): close->far pitch followed native default to 31.72; tap-R3 zoom mode:
    zoom 10.00 -> ~8.00 with range 3.5..12.0 and pitch following the zoom-dependent native pitch (25.11); L3+R2 also
    zoomed (6.45 -> 4.04) with no L3 tap / menu.
  * crash.log 0 bytes; 59.9 fps. Settings restored (VanillaFarCamera=false), config close_view=1/log_period=0,
    camera_state close_view=1, RP stopped. Final plugin/installer dropped in by installer on next step.

## 2026-12-29 ~22:16: version scheme consolidated - one version number for mod, docs and release

- Removed the separate docs revision (`docs rX.Y`) from release files and merged numbering: plugin, release title/tag
  and docs now use the same version `v1.13`; installer version 1.5 logs `plugin TTPC-PS5 v1.13`; source archive is
  `ttpc-ps5-v1.13-src.tar.gz`. No behaviour change in the plugin binary beyond the version strings.
- Developer guide now records both rules: short change-only release notes, and one shared version number across
  mod/docs/release (no docs revision suffix).

## 2026-12-29 ~23:55: v1.14 - free R3 World Info; fallback menu moved to L3 + D-pad Up

- User request: holding R3 (native BG3 World Info, used to highlight unopened containers/objects) must not open the
  fallback menu. The old R3-hold fallback also spammed the top-left PS5 "Debug:" notification boxes.
- Plugin change:
  * `menu_handle_input` no longer opens/closes on R3 hold. Plain R3 is never consumed: hold = native World Info, tap
    (< 0.35 s in far view) still toggles `zoom_mode` as in v1.11.
  * Simple fallback menu (overlay not installed) now opens/closes with hold L3 + D-pad Up (~0.6 s). While raw L3 is
    held as the modifier, `pad_filter_l3_zoom_modifier` also hides D-pad Up from the game during that chord and marks
    the L3 tap replay suppressed, so a short chord press does not jump/examine or open cursor mode on release.
  * Modal input release mask includes L3/D-pad Up; overlay menu (L3+R3) and Photo Mode behavior when overlay is not
    running are unchanged. Toast on load: "v1.14 loaded - L3+R3 menu / L3+D-pad Up simple".
  * Version strings -> v1.14; installer -> 1.6 (also updates installer fallback text to L3 + D-pad Up).
- Built: dist/ttpc.elf 241752 B md5 56720731b719a9faae47c429b30581e7; dist/ttpc_install.elf 1408136 B md5
  fd367257b6c2bb88f0dee95424bc25a7. Installed via installer 1.6; watcher reloaded v1.14 into PID 1986, all hooks
  installed, crash.log 0 bytes.
- Live test (user): confirmed "looks good!" after holding R3 in game (World Info works, no fallback menu) and checking
  the new fallback chord. Docs/README/site/community launch/release notes updated for v1.14.
