# True Third-Person Camera for Baldur's Gate 3 PS5 (jailbroken)

PS5 port of the Baldur's Gate 3 PC mod **True Third-Person Camera** (Nexus 23959, Relysia; GPL-3.0-or-later),
targeting `PPSA14002` **v01.800.905** on a jailbroken PS5 (developed and verified on firmware **14.42**).
No game code, game assets or keys are included in this repository or its release archives.

Current release: **v1.08** (`dist/ttpc.elf`). Release notes: [`docs/RELEASE_NOTES.md`](docs/RELEASE_NOTES.md);
full per-version evidence log: [`docs/PORT_STATUS.md`](docs/PORT_STATUS.md); backlog / limitations:
[`docs/FUTURE_CONSIDERATIONS.md`](docs/FUTURE_CONSIDERATIONS.md); verification state:
[`docs/VERIFY_CHECKLIST.md`](docs/VERIFY_CHECKLIST.md).

## For modders — reusable packages and developer guide

The PS5-specific pieces are reusable by other mods and live under [`packages/`](packages/README.md):

- [`packages/ps5-mod-kit`](packages/ps5-mod-kit/README.md) — memory/hook helpers (`ps5kit_mem.h`, `ps5kit_hook.h`),
  RE tools, and a ~100-line minimal example plugin (`examples/updatecamera_log/`) that hooks `UpdateCamera`.
- [`packages/bg3-ps5-camera`](packages/bg3-ps5-camera/README.md) — BG3 `PPSA14002` v01.800.905 camera offsets/structs,
  camera query hook, real floor query (`GetFloorLevel` equivalent) and iterative floor clip.
- [`packages/shellui-mod-menu`](packages/shellui-mod-menu/README.md) — generic ShellUI overlay settings menu
  (MCM-style `rows.json`, preset picker, controller capture-lease protocol) with a minimal `examples/minimal_rows.json`.

**Start here:** [`docs/DEVELOPER_GUIDE.md`](docs/DEVELOPER_GUIDE.md) — build/inject your first plugin, upload a minimal
menu, use the camera layer, capture-lease protocol, pitfalls and versioning.

## Requirements

- Jailbroken PS5 able to inject ELF plugins into the running game (developed against **nexHEN**; any loader that
  can inject an ELF into the game process works).
- A way to inject an ELF into **SceShellUI** for the in-game menu (the included `host_loader/bin/ttpc_overlay_host.elf`,
  built from ps5-new-overlay loader sources; the optional menu simply stays closed if it is not running — the game
  plugin still works with the built-in R3 fallback menu).
- Game: Baldur's Gate 3 `PPSA14002` v01.800.905 (PS5). Other versions have different code offsets and will not work.

## What it does

- **Close third-person camera** in exploration and immersive combat: 2.5 m zoom, FOV 40/40, horizontal 0.50,
  vertical 0.74, One-Euro filtered position lock; far view / selector / combat-action camera mirror upstream
  `CloseViewFraming.cpp`, `PitchControl.cpp`, `ActionModeSuspend.cpp`, `CameraZoomHook.cpp`.
- **Real floor clipping in close and far view**: queries the real floor through the game's own camera physics sweep
  (native helper `0x38c3bd0`, the PS5 equivalent of `GetFloorLevel`) and pulls the zoom in when looking up would put
  the camera under the floor. Close view also caps up-look at **-45°** by default (`close_pitch_min_deg` /
  `ClosePitchMinDeg`, adjustable; this cap and the close-view floor clip are port-side improvements beyond the PC mod).
- **Controller-first**: right stick camera, pitch unlock (exploration; combat optional), L3 tap cursor mode,
  R3 hold fallback menu, L3+R3 hold in-game ShellUI menu, hold Square toggles close/far view, hold Triangle swaps
  shoulder, L2/R2 stay native (optional pitch remap via `trigger_pitch`).
- **Auto-detection from live game state** (no Script Extender on PS5): turn-based/FTB state, wild-shape forms with all
  15 forms' height/zoom table, combat selector/action camera, enemy action / combat-intro cameras bypassed with a
  continuous 0.55 s resume glide.
- **Settings & presets**: same schema/keys as the PC mod (`settings.json`, `config.txt`, `active_preset.txt`,
  `presets/*.json` built-ins + custom presets), hot-reloaded within ~0.5 s; web settings panel
  (`scripts/ttpc_settings_ui.py`).
- **In-game mod menu (ShellUI overlay, L3+R3 hold 0.6 s)**: 4 tabs (Global, Close Camera, Combat Camera, Far Camera),
  40 rows, preset picker, optional "View Mode Popup" (default off), controller capture lease with heartbeat/watchdog;
  injected into SceShellUI by `host_loader/bin/ttpc_overlay_host.elf`. R3-hold kernel-toast menu (19 rows) is a fallback
  only.

## Install (console)

1. Copy `dist/ttpc.elf` → `/data/nexHEN/plugins/ttpc.elf`.
2. (Menu) Copy `packages/shellui-mod-menu/overlay/rows.json` → `/data/ttpc/overlay/rows.json`.
3. (Optional) Copy `presets/*.json` → `/data/ttpc/presets/`; copy `config.txt`/`settings.json` only if you want custom
   defaults (the plugin/menu create them on first run).
4. Launch the game, then inject the plugin: `python3 scripts/ps5ctl.py inject /data/nexHEN/plugins/ttpc.elf`
   (or load it from your plugin manager). **One ELF per game process** — relaunch the game to load a new build.
5. (Optional in-game menu) With the game running, inject the overlay host into SceShellUI:
   `./scripts/ps5.sh send <console-ip> packages/shellui-mod-menu/host_loader/bin/ttpc_overlay_host.elf` (the dev loader
   listens on port 9021).
   To unload the overlay write `/system_tmp/ttpc_overlay_unload` (it cleans up and can be re-injected).

Reusable packages for other modders live under [`packages/`](packages/README.md) (`shellui-mod-menu`,
`ps5-mod-kit`, `bg3-ps5-camera`).

`scripts/ps5.sh`, `scripts/ps5ctl.py`, `scripts/ttpc_settings_ui.py` read the console IP from the `TTC_PS5_IP`
environment variable (default is the development console — change it or export `TTC_PS5_IP=<console-ip>`).

## Verified live (PS5 fw 14.42, PPSA14002 v01.800.905)

Close/far framing, FOV/offset settings, zoom limits, pitch unlock, position lock, presets (built-in, custom hot-reload,
manifest custom presets in the R3 menu), ShellUI overlay menu + preset picker + capture lease, real floor clip in far
view and close view (flat ground, slopes, ledges; 60 fps), -45° close up-look cap, combat camera (selector/action,
pitch preserved on combat entry, stock intro + continuous resume glide, enemy-turn glide skip), FTB 0→1 and 1→0
(700 ms clear debounce), combat recenter bridge (select-exit and action-window), real controller pad index, character
switch, wild-shape detection/height (cat/bear/owlbear live; all 15 forms coded), host tests for core math/glide/anchor/
slots/bridge/input remap/preset manifest and the overlay model.

## Not verifiable / known limitations

- **Content-gated (no save tested)**: Lv10+ druid forms (myrmidon / elemental flag), planar ally summons (detection is
  currently inactive on PS5 — the client template name could not be located via probes; harmless), Steeped in Bliss
  unstable bounds.
- **Split-screen two-controller routing**: code present, single-controller verified; two physical pads not tested here.
- **Enemy-turn camera selection** is left as stock game behaviour (the engine's own enemy cameras).
- **Combat-intro camera hold** option exists but is inactive/default off (the intro cinematic is rendered by an engine
  path outside the camera object fields we can write); default = stock "Commence Battle!" intro + resume glide.
- Texture streaming slow load-in observed on the development console was reproduced **without** the mod loaded
  (vanilla run) — it is the game/extracted-install environment, not this mod.

## Layout

```
ttpc-ps5/
├── ps5/ttpc/main.cpp        PS5 plugin source (UpdateCamera / pitch / zoom / input hooks, camera query, floor clip)
├── core/                    shared camera math headers (host-testable)
├── host_tests/              host unit tests for core math/glide/anchor/slots/bridge/input remap/manifest
├── packages/                reusable pieces for other modders (see packages/README.md)
│   ├── shellui-mod-menu/    generic ShellUI overlay menu: overlay/ payload+model+rows, host_loader/ ELF loader
│   ├── ps5-mod-kit/         PS5 plugin infrastructure + RE tools/ (further extraction planned)
│   └── bg3-ps5-camera/      BG3 camera native layer scaffold (offsets/floor query to be extracted)
├── scripts/                 build (sdk-build.sh, overlay-build.sh, make-release.sh), deploy (ps5.sh, ps5ctl.py),
│                            web settings UI (ttpc_settings_ui.py), verification helpers
├── docs/                    RELEASE_NOTES.md, PORT_STATUS.md (evidence log), FUTURE_CONSIDERATIONS.md,
│                            VERIFY_CHECKLIST.md, SHELLUI_OVERLAY_SPEC.md, RUNBOOK.md, GATE1_FINDINGS.md
├── third_party/             ploader (GPL-3.0), onionhen_sprx_hello example
├── presets/                 PC-compatible preset JSONs
├── dist/                    release binaries (ttpc.elf, ttpc_overlay_host.elf) + source tarball
├── COPYING                  GPL-3.0 license text
└── THIRD_PARTY_NOTICES.md   attribution & licenses
```

(`logs/` and `screenshots/` in the work tree are development captures and are excluded from release archives;
`host_tests/fn_38e1000.bin` is a 4 KB game-code byte sample used only by a local RE test and is excluded too.)

## Build

```sh
./scripts/sdk-build.sh make -C ps5/ttpc clean all           # plugin -> dist/ttpc.elf
./scripts/overlay-build.sh                                  # overlay payload -> packages/shellui-mod-menu/overlay/bin/
cp packages/shellui-mod-menu/overlay/bin/ttpc_overlay_payload.elf packages/shellui-mod-menu/host_loader/bin/overlay_payload.elf
./scripts/sdk-build.sh make -C packages/shellui-mod-menu/host_loader clean all   # -> .../host_loader/bin/ttpc_overlay_host.elf
make -C packages/shellui-mod-menu/overlay host-test        # overlay model host test (needs host c++)
./scripts/make-release.sh v1.07                             # clean source+binary tarball -> dist/
```

SDK container: `docker/Dockerfile.sdk` (Ubuntu 24.04 + clang/lld-18 + ps5-payload-sdk). Host tests for `core/` can be
compiled with any C++17 host compiler (`c++ -std=c++17 -Icore host_tests/test_floor_clip.cpp -o /tmp/t && /tmp/t`).

## Licensing / credits

GPL-3.0-or-later. This is a derivative of **True Third-Person Camera** by Relysia (GPL-3.0) and builds on **Native
Camera Tweaks** by Ershin (GPL-3.0). `packages/shellui-mod-menu/host_loader/` derives from **ps5-new-overlay** (GPL-3.0, smoxa / John Tornblom);
`third_party/ploader` is GPL-3.0 (entity6); `ps5-payload-sdk` is GPL-3.0-or-later (toolchain only, not redistributed).
All trademarks and game content remain with their owners. See [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md)
and [`COPYING`](COPYING).
