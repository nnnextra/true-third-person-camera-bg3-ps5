# ttpс-ps5 v1.12 — selected visuals, honest BEFORE/AFTER, camera tracking, native 1080p menu shots

- New **BEFORE / AFTER** comparison: stock camera zoomed in as far as it goes (left) vs True Third-Person Camera after
  holding Square (right), same trail and spot, labelled in the style of the PC mod's demonstrations.
- New **one-tap toggle clip** (`docs/visuals/toggle.mp4` / `.gif`): AFTER (True Third-Person Camera) → one tap of
  Square → BEFORE (stock camera), 4 seconds, 1080p60, silent.
- New **camera tracking demo** (`camera-tracking.mp4` / `.gif`): BEFORE stock camera walking vs AFTER True Third-Person
  Camera walking — close view stays locked behind the character instead of floating high and loosely following.
- **Free look** section now includes the Rosymorn cliff pan clip (`free-look-pan.mp4` / `.gif`) alongside the two
  Moonrise Towers look-up stills (stairway updated to the selected "ceiling shot").
- New **shoulder swap** pair (4K + 1080): over the left shoulder vs over the right shoulder after holding Triangle.
- **In-game menu screenshots** replaced with native 1920×1080 PNG captures (`menu-global.png`,
  `menu-close-camera.png`) from a 1080p Remote Play stream — no upscaling or sharpening. (The overlay is not part of
  PS5 gallery screenshots, and Remote Play tops out at 1080p, so 4K menu captures aren't possible.)
- README and the GitHub Pages site (https://nnnextra.github.io/ttpc-ps5/) updated with all of the above;
  `scripts/build_visuals.py` rebuilds every file from the selected captures.
- Plugin binary unchanged (still reports `TTPC-PS5 v1.08`).

---

# ttpс-ps5 v1.11 — visual tour + GitHub Pages site

- New visual site: **https://nnnextra.github.io/ttpc-ps5/** — hero still, stock-vs-mod comparison, 10-second
  camera-toggle clip (MP4 + GIF), in-game menu tabs, Moonrise Towers look-up stills, install steps and controls on one
  page.
- README opens with a "See it in action" section: the same-spot stock camera vs True Third-Person Camera comparison,
  the Square toggle clip/GIF, indoor look-up stills and the in-game menu.
- Visual assets live in `docs/visuals/`; capture and processing helpers are in `scripts/visuals.py` (PS5 gallery JXR →
  tone-mapped SDR, Remote Play frames) and `scripts/build_visuals.py` (rebuilds every published visual).
- README troubleshooting now notes that while the in-game menu overlay is running it owns **L3 + R3**, so BG3 Photo
  Mode does not open on that chord; unload the overlay to hand L3 + R3 back to the game.
- Plugin binary unchanged (still reports `TTPC-PS5 v1.08`).

---

# ttpс-ps5 v1.10 — plain-language docs + standalone package repositories

- The main README is rewritten for players first: what the mod does in plain words, what you need, step-by-step
  install, controls, in-game menu, troubleshooting, limitations — with the technical details, build instructions and
  developer links further down.
- The reusable packages are now also published as their own repositories, each with a newcomer-friendly README,
  examples and license/notices: [shellui-mod-menu](https://github.com/nnnextra/shellui-mod-menu),
  [ps5-mod-kit](https://github.com/nnnextra/ps5-mod-kit), [bg3-ps5-camera](https://github.com/nnnextra/bg3-ps5-camera).
- `packages/ps5-mod-kit/examples/updatecamera_log` is now self-contained (defines the 3 addresses it uses locally) and
  `docs/DEVELOPER_GUIDE.md` links the standalone repos.
- Plugin binary unchanged (still reports `TTPC-PS5 v1.08`).

---

# ttpc-ps5 v1.09 — developer resources release

Plugin binary unchanged from v1.08 (still reports `TTPC-PS5 v1.08`); this release adds the community/developer material:
- `docs/DEVELOPER_GUIDE.md` — build and inject your first PS5 plugin, trampoline hook pattern, using `bg3-ps5-camera`
  (floor query / floor clip), using `shellui-mod-menu` (rows.json schema, capture-lease protocol, unload/reload),
  RE tools, versioning/pitfalls.
- `packages/ps5-mod-kit/examples/updatecamera_log/` — ~100-line buildable example plugin (hooks UpdateCamera, logs the
  camera root, aborts safely on prologue mismatch). Build: `./scripts/sdk-build.sh make -C packages/ps5-mod-kit/examples/updatecamera_log`.
- `packages/shellui-mod-menu/examples/minimal_rows.json` — minimal 3-row menu example.
- README "For modders" section linking the packages + developer guide.

---

# ttpc-ps5 v1.08 — release notes

Package extraction (refactor, no behaviour change):
- `packages/ps5-mod-kit/include/ps5kit_mem.h` — inline memory read/write helpers (rd64/rdf/wrf/rdvec3/...).
- `packages/ps5-mod-kit/include/ps5kit_hook.h` — hook/trampoline emission helpers (`ps5kit_emit_abs_jmp`).
- `packages/bg3-ps5-camera/` — extracted camera native layer for `PPSA14002` v01.800.905:
  `include/bg3ps5_camera.h` (hook offsets, `CameraObject`/`CameraDefinition` offsets, API) and
  `src/bg3ps5_camera.cpp` (`ttpc_cam_hook_query` context cache, `ttpc_cam_floor_query` real floor query,
  `ttpc_cam_floor_clip_at` iterative AdjustCameraZoomForPitch clip). The mod includes/links these instead of
  duplicating them; `ps5/ttpc/Makefile` adds the package include paths and source file.
- Plugin size 241400 bytes; host tests pass. Live verification pending (behaviour identical).

---

# ttpc-ps5 v1.07 — release notes

Naming release: everything is now consistently **ttpc** (`True Third-Person Camera`):
- repo/folder `ttpc-ps5`; plugin source `ps5/ttpc/` → `dist/ttpc.elf`; console plugin path `/data/nexHEN/plugins/ttpc.elf`.
- data directory `/data/ttpc/` (config, settings, presets, `ttpc.log`, overlay rows); legacy `/data/ttc/` is auto-detected
  and the plugin copies existing config/settings/presets/overlay rows into `/data/ttpc/` on first start (old folder is
  left untouched, existing files in the new dir are never overwritten).
- overlay files `ttpc_overlay_payload.elf` / `ttpc_overlay_host.elf`, markers `/system_tmp/ttpc_overlay_ready` /
  `_unload`, capture lease files in `/data/ttpc/`, log strings `TTPC`.
- scripts/tools/docs renamed accordingly; `scripts/ttcp_settings_ui.py` → `ttpc_settings_ui.py`; SDK image `ttpc-ps5-sdk`.
- No behaviour change vs v1.06 (same camera logic, settings keys, presets, offsets). Host tests pass.
- Upgrade note: update both plugin and ShellUI overlay together; copy existing `/data/ttc` to `/data/ttpc` if you want
  the new name immediately (otherwise first plugin start migrates the files automatically).

---

# ttpc-ps5 v1.06 — release notes

PS5 port of **True Third-Person Camera** (BG3 PC mod, Nexus 23959, Relysia, GPL-3.0-or-later) for
`PPSA14002` v01.800.905 on jailbroken PS5 (verified on firmware 14.42).

## Contents

- `dist/ttpc.elf` — game plugin (inject into the running game via nexHEN or any ELF injector).
- `packages/shellui-mod-menu/host_loader/bin/ttpc_overlay_host.elf` — ShellUI host loader embedding the in-game menu
  payload (GPL-3.0, derived from ps5-new-overlay).
- `packages/shellui-mod-menu/overlay/rows.json` — in-game menu layout (40 rows, 4 tabs); copy to `/data/ttpc/overlay/rows.json`.
- `presets/*.json` — PC-compatible camera presets; copy to `/data/ttpc/presets/`.
- Source: `ps5/`, `core/`, `packages/` (`shellui-mod-menu`, `ps5-mod-kit`, `bg3-ps5-camera`), `scripts/`,
  `host_tests/`, `docs/`. See `packages/README.md` for the reusable pieces.

## Highlights

- Close over-the-shoulder camera + far/selector/combat-action camera modes mirroring the PC mod, with
  One-Euro position lock, pitch unlock, running FOV/zoom ramp, character switch glide, combat intro/action
  camera bypass + 0.55 s resume glide, FTB/combat auto-detection, wild-shape height/zoom table (all 15 forms).
- **Real floor clipping** (close and far view) via the game's native camera physics sweep (PS5 `GetFloorLevel`
  equivalent), iterative AdjustCameraZoomForPitch loop; **close up-look cap** default -45° (`close_pitch_min_deg`).
- **In-game ShellUI menu** (L3+R3 hold): 4 tabs, 40 rows (MCM settings + port options), preset picker, optional
  view-mode popup (default off), controller capture lease with heartbeat watchdog, clean unload/reload.
- **R3 hold fallback menu** (19 rows, kernel toast) when ShellUI menu is not running.
- Settings/presets hot-reload from `/data/ttpc/settings.json`, `config.txt`, `active_preset.txt`, `presets/`;
  web settings panel in `scripts/ttpc_settings_ui.py`.
- Logging is asynchronous with low default volume (`log_period=0`, event logs + 1/s frame stats only).

## Fixes since v0.9x

- v0.98-v1.01: decoded native camera query helper (0x38c3bd0) and wired a real floor query into far-view
  AdjustCameraZoomForPitch; respects native collision-limited zoom and re-queries per step.
- v1.02-v1.06: floor clip extended to close view; 0x15c position-zoom write; query always starts above camera and
  character; rotation-vector sanity check fixed (L2 norm) so the clip applies at every yaw (fixes forward/back jump
  while swivelling at the up-look cap).
- v1.04-v1.05: close up-look cap (-45° default), overlay idle-fade disabled (menu stays open), optional view-mode
  popup (default off), overlay heartbeat/stale-lease watchdog, autoStatus2 log noise removed, config log_period=0.
- v0.94-v0.97: FTB 1->0 debounce, action-window recenter, real-controller pad index, R3 manifest presets, port
  options moved into the in-game overlay.

## Verified / limitations

See `docs/VERIFY_CHECKLIST.md` and `docs/FUTURE_CONSIDERATIONS.md`. Not verifiable here: Lv10+ druid forms, planar
ally summons (detection inactive on PS5), Steeped in Bliss status; two-controller split-screen. Combat-intro hold
option is inactive/default off; enemy-turn camera selection is stock.
