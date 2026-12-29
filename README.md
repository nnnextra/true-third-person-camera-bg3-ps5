# True Third-Person Camera for Baldur's Gate 3 on PS5

A PS5 port of the PC camera mod **True Third-Person Camera**. It adds a close, over-the-shoulder camera to
Baldur's Gate 3 on PS5, with free look, a combat camera, presets and an in-game settings menu.

![Hera looking out over the Rosymorn Monastery Trail with True Third-Person Camera](docs/visuals/hero-1080.jpg)

*Rosymorn Monastery Trail.*

[Install](#install-for-players) · [Controls](#controls) · Web version with videos:
**[nnnextra.github.io/true-third-person-camera-bg3-ps5](https://nnnextra.github.io/true-third-person-camera-bg3-ps5/)**.

## Visuals

**Stock camera vs True Third-Person Camera.** Same spot on the Rosymorn Monastery Trail.

![Left: stock camera. Right: True Third-Person Camera, same spot.](docs/visuals/stock-vs-ttpc.jpg)

**Close Camera Toggle** — close view, then the wider view ([MP4, 4 s](docs/visuals/toggle.mp4)):

![Close Camera Toggle](docs/visuals/toggle.gif)

**Walking: stock camera vs True Third-Person Camera** — stock camera first, then True Third-Person Camera
([MP4, 17 s](docs/visuals/walking-comparison.mp4)):

![Walking comparison: stock camera, then True Third-Person Camera](docs/visuals/walking-comparison.gif)

**Free look — Moonrise Towers** ([MP4, 15 s](docs/visuals/moonrise-pan.mp4)):

![Free look inside Moonrise Towers](docs/visuals/moonrise-pan.gif)

| Moonrise Towers — staircase | Moonrise Towers — ceiling and gates |
|---|---|
| ![Hera at the Moonrise Towers staircase, looking up at the ceiling and statue knights](docs/visuals/moonrise-stairway-1080.jpg) | ![Hera looking up at the vaulted ceiling and gates in Moonrise Towers](docs/visuals/moonrise-vault-1080.jpg) |

**Free look — Rosymorn Monastery Trail** ([MP4, 13 s](docs/visuals/free-look-pan.mp4)):

![Free look pan at the Rosymorn Monastery Trail](docs/visuals/free-look-pan.gif)

**Shoulder swap** — left and right shoulder at the same spot:

| Left shoulder | Right shoulder |
|---|---|
| ![Close view over the left shoulder](docs/visuals/shoulder-left-1080.jpg) | ![Close view over the right shoulder](docs/visuals/shoulder-right-1080.jpg) |

**In-game menu.** Native 1920×1080 captures:

| Global tab | Close Camera tab |
|---|---|
| ![Global settings tab](docs/visuals/menu-global.png) | ![Close Camera settings tab](docs/visuals/menu-close-camera.png) |

Full-size stills and capture notes: [docs/visuals](docs/visuals/README.md).

## Features

- Close over-the-shoulder camera, with the normal wider view one press away.
- Free look: the right stick turns the camera and tilts it up and down.
- Combat camera: stays close on your turn, pulls back while aiming or casting, and returns afterwards. Enemy turns
  use the game's cameras.
- Switches automatically for turn-based mode and combat. The height/zoom table covers all 15 wild-shape forms
  (higher-level forms are not yet verified on PS5); works while walking, running, crouching or at camp.
- Floor clipping using the game's floor height, so the camera stays above the ground when you look up; close view
  stops at -45°.
- Eight built-in camera presets, plus custom presets: Relysia Default, Hellblade, The Witcher 3, Red Dead Redemption 2,
  Elden Ring, Batman: Arkham Knight, Avatar and Split Screen.
- In-game settings menu: 4 tabs, 40 options, presets and instant apply. A simple hold-L3 + D-pad Up fallback menu is
  available if the overlay isn't installed. Holding R3 stays native World Info.
- Shoulder swap, FOV, offsets, zoom limits, sensitivity, L2/R2 pitch remap and other options.

## What you need

- A **jailbroken PS5 with nexHEN running**, plus a way to send one ELF payload to it (for example **Payload Manager**,
  elfldr on port 9021, or `scripts/install.py` from a PC). Tested on **firmware 14.42**.
  **It has to be nexHEN specifically** — tested with **nexHEN v1.50 build 240**. The installer, watcher and autoload
  use nexHEN's IPC (`127.0.0.1:9030`) and `/data/nexHEN/payloads.ini`; other HENs are not supported.
  ElNino + Payload Manager alone only runs payloads — add nexHEN to your autoload chain or start it from Payload
  Manager before installing.
- **Baldur's Gate 3 on PS5, title `PPSA14002`, game version `v01.800.905`.** This exact version is required — other
  versions have different code addresses, and the mod safely refuses to load rather than risk breaking anything.
  A future game patch will need an updated release.
- For the full in-game menu, the overlay must be injected into `SceShellUI` — the one-file installer does this
  automatically. Without it the mod still works using the simple hold-L3 + D-pad Up menu.
- **No game files are included or needed** — just your own copy of the game.

## Install (for players)

Everything is installed from the [latest release](https://github.com/nnnextra/true-third-person-camera-bg3-ps5/releases/latest)
(`-src.tar.gz`). Close Baldur's Gate 3 before installing, and make sure **nexHEN is running** (the installer stops with
a clear message if it isn't).

### Easy install (one payload)

1. **[Download `ttpc_install.elf`](https://github.com/nnnextra/true-third-person-camera-bg3-ps5/releases/latest/download/ttpc_install.elf)**
   (1.4 MB) and send it to your PS5 with the ELF loader or payload sender you already use (for example elfldr on
   port 9021, or a payload sender app). The payload is self-contained. It writes the plugin, menu layout, presets and
   overlay to `/data`, installs and starts the autoload watcher (`ttpc_watch.elf`) and overlay host
   (`ttpc_overlay_host.elf`), and shows a PS5 notification. Its log is `/data/ttpc/install.log`.
2. **Start Baldur's Gate 3** (or wait a few seconds if it is already running). The watcher loads the plugin into the
   game automatically.
3. Done! Controls are listed below in [Controls](#controls).

Both helpers are registered in `/data/nexHEN/payloads.ini` (`ttpc_watch.elf?autoload` and
`ttpc_overlay_host.elf?autoload`), so they start at every console boot:

- `ttpc_watch.elf` loads the plugin into `PPSA14002` each time the game starts (log: `/data/ttpc/watch.log`).
- `ttpc_overlay_host.elf` injects the L3 + R3 menu into `SceShellUI` if it isn't already running (log:
  `/data/overlay/overlay.log`).

Nothing needs to be re-run after a reboot. Just start the game.

From a PC on the same network, `python3 scripts/install.py <ps5-ip>` sends `dist/ttpc_install.elf` and prints the
result.

After a PS5 reboot, send `dist/ttpc_install.elf` once again (or add `ttpc_overlay_host.elf` to your boot payloads) to
restore the menu overlay. Without the overlay the mod still works: hold **L3 + D-pad Up** for the simple menu.

### Manual install (advanced)

If you prefer to copy files yourself or use separate loaders:

1. Copy `dist/ttpc.elf` to `/data/nexHEN/plugins/ttpc.elf`.
2. Copy `packages/shellui-mod-menu/overlay/rows.json` to `/data/ttpc/overlay/rows.json`.
3. Optional: copy `presets/*.json` to `/data/ttpc/presets/`.
4. **Autoload (recommended for manual installs too):** copy `dist/ttpc_watch.elf` and
   `packages/shellui-mod-menu/host_loader/bin/ttpc_overlay_host.elf` to `/data/nexHEN/payloads/` and add
   `ttpc_watch.elf?autoload` and `ttpc_overlay_host.elf?autoload` to `/data/nexHEN/payloads.ini`. After a reboot (or
   starting those payloads manually) the watcher loads the plugin at game start and the overlay host injects the menu.
   To load the plugin into the currently running game instead: `python3 scripts/ps5ctl.py inject /data/nexHEN/plugins/ttpc.elf`
   (set `TTC_PS5_IP` first; needs FTP on port 2121 and the payload port 9021).
5. Optional overlay without autoload: send `ttpc_overlay_host.elf` with your ELF loader while the game is running (it
   skips injection if the menu is already active).
6. Start the game and play.

Note: on nexHEN v1.50 build 240, adding `/data/nexHEN/plugins/ttpc.elf?autoload` to `plugins.ini` does not work for
this plain ELF plugin — nexHEN's early loader tries to load it as a PS4 module. The one-file installer,
`ttpc_watch.elf` and `ttpc_overlay_host.elf` avoid that path by using payload autoload and nexHEN's `SET_PLUGIN` IPC.

**Updating:** close the game, send the new `dist/ttpc_install.elf` (or replace the files manually), then start the
game again. One plugin per game session — relaunching is how you unload it.

### Using another HEN (not nexHEN)

The one-payload installer, autoload watcher and overlay autoload currently require **nexHEN v1.50 build 240**; other
HENs are untested. You can still use the mod manually if your setup lets you inject an ELF into the running game
process:

1. Copy the files over FTP or with a file manager:
   - `dist/ttpc.elf` → `/data/ttpc/ttpc.elf` (or any path your loader can read)
   - `packages/shellui-mod-menu/overlay/rows.json` → `/data/ttpc/overlay/rows.json`
   - `presets/*.json` → `/data/ttpc/presets/`
2. Start Baldur's Gate 3, load a save, then inject `ttpc.elf` into the running game process with your HEN's plugin
   loader. Do this again each time the game launches (or use your HEN's own autoload).
3. For the L3 + R3 menu, send `packages/shellui-mod-menu/host_loader/bin/ttpc_overlay_host.elf` with your payload loader
   (elfldr, Payload Manager, etc.) while the console is running; it injects the menu into `SceShellUI` and can be sent
   again after a reboot. Without it, hold **L3 + D-pad Up** for the simple fallback menu.
4. There is no one-payload installer or automatic game-start loading for other HENs yet.

If your HEN cannot inject an ELF into a running game process, the mod cannot load on it at the moment. Feedback from
other HEN setups is welcome.

## Controls

| Action | Control |
|---|---|
| Switch close view / normal wider view | hold **Square** (~0.25 s) |
| Swap shoulder | hold **Triangle** (~0.25 s) |
| Turn and tilt the camera | **right stick** |
| Zoom in far view | **tap R3** to toggle zoom mode, then **right stick up/down** (tap R3 again to exit); or hold **L3 + L2/R2** |
| World Info / highlight containers | hold **R3** (native, unchanged) |
| Open / close the settings menu | hold **L3 + R3** (~0.6 s) |
| Menu navigation | **D-pad** move, **L1/R1** change tab, **left/right** change a value, **Cross** opens the preset picker, **Circle** closes |
| Simple fallback menu (overlay not installed) | hold **L3 + D-pad Up** (~0.6 s) |

**Zoom:** in far view, tap **R3** once and the right stick zooms up/down instead of tilting; tap **R3** again to go
back to free look. **L3 + L2/R2** also zooms without opening cursor mode or the trigger menus. A quick **L3** tap
still opens the game cursor. In close view the distance is set in the menu under **Close Camera → Normal Zoom**.

## The in-game menu

Hold **L3 + R3** while playing. Four tabs:

- **Global** — preset picker, look sensitivity, invert pitch, pitch limits, FOV/offset options, position/zoom lock,
  L2/R2 pitch remap, the close up-look limit, and whether the little "view changed" popup appears.
- **Close Camera** — close distance, field of view, horizontal/vertical framing, running/crouch/cast adjustments.
- **Combat Camera** — combat zoom/FOV and aiming-camera options.
- **Far Camera** — normal-view zoom/FOV and "Use Vanilla Camera in Far View" (stock far-camera framing and zoom;
  right-stick free look still works).

Changes apply immediately and are saved automatically to `/data/ttpc/settings.json`. While the menu is open the game
ignores the controller. Close it with **Circle**.

**Presets:** select the **Preset** row and press **Cross** to pick from the built-in styles. To add your own, drop a
JSON file in `/data/ttpc/presets/` shaped like the included ones (`{ "name": "...", "preset": { "key": value, ... } }`).

**Settings files (for tinkerers):** `/data/ttpc/settings.json` (shared with the menu), `/data/ttpc/config.txt`
(advanced), `/data/ttpc/active_preset.txt`. Edit any of them while playing and the change applies within a second.
There is also an optional web panel (`scripts/ttpc_settings_ui.py`) for editing settings from a PC browser.

## If something goes wrong

- **Nothing happens / the log says "prologue mismatch":** your game isn't version `v01.800.905` (or an update moved
  the code). The mod detects this and stops without touching the game. Update the mod when a new release exists.
  Check `/data/ttpc/install.log` if you used the one-file installer.
- **The plugin won't load:** with the installer, check `/data/ttpc/watch.log` (did the watcher start and find
  `PPSA14002`?) and `/data/ttpc/ttpc.log`. If the watcher is not running, send `dist/ttpc_install.elf` again or reboot;
  it starts at boot from `/data/nexHEN/payloads.ini`. For manual installs the plugin must be injected into the running
  game. Also check `/data/ttpc/crash.log`.
- **L3+R3 menu doesn't open:** the overlay host must be running in the PS5 shell process. Send `dist/ttpc_install.elf`
  again (it skips re-injecting if the overlay is already alive) or use the manual overlay step. Meanwhile, hold
  **L3 + D-pad Up** for the simple built-in menu. Logs: `/data/ttpc/install.log`, `/data/ttpc/overlay.log`.
- **Menu closed / controller not reaching the game:** the mod releases the controller automatically ~6 s after the
  menu stops responding. You can also request a clean unload by creating the file `/system_tmp/ttpc_overlay_unload`
  (or just restart the game).
- **BG3 Photo Mode doesn't open with L3+R3:** while the menu overlay is running it owns **L3+R3**, so the game's own
  Photo Mode never sees that chord. Unload the overlay (create `/system_tmp/ttpc_overlay_unload`, or don't launch the
  overlay host) and **L3+R3** opens Photo Mode again; close/far view and the simple **L3 + D-pad Up** menu keep working.
  Launch the overlay host again to get the full menu back.
- **Textures load in slowly:** this happens without the mod too (we tested a vanilla launch) — it's the game/install
  environment, not this mod.
- **Camera clips or does something odd?** Log files are at `/data/ttpc/` (`ttpc.log`, `overlay.log`, `install.log`,
  `watch.log`); include them when reporting an issue.

## Known limitations

- Only for the exact game version `PPSA14002 v01.800.905` (tested on PS5 firmware 14.42).
- Not yet testable with the saves available here: high-level druid wild shapes (Lv10+), planar ally summons (their
  auto-detection is inactive on PS5), and the "Steeped in Bliss" status effect; two-controller split-screen. These are
  coded but unverified — if you have the saves, feedback is welcome!
- Tiny or very large wild-shape forms can put the close camera inside the character at the default close zoom
  (observed with cat and polar bear), especially near walls or when looking up.
- The "Commence Battle!" combat intro is still the game's own cinematic (an optional experimental setting exists but
  is inactive); the camera then smoothly returns to you.
- Enemy turn camera moves are the game's stock behaviour.
- PC-only extras (Script Extender mods, keyboard/mouse bindings, the PC MCM menu) don't apply on PS5.

## For modders and developers

Everything reusable is open source and documented separately, written to be friendly if you're new to PS5 modding:

| repository | what it is | start with |
|---|---|---|
| **[shellui-mod-menu](https://github.com/nnnextra/shellui-mod-menu)** | A ready-made in-game settings menu for *any* PS5 mod (the same menu this mod uses) — describe your options in JSON, no Script Extender needed. | its README's "Try it in 5 minutes" |
| **[ps5-mod-kit](https://github.com/nnnextra/ps5-mod-kit)** | Small helpers for writing PS5 game plugins: memory read/write, function hooking, reverse-engineering tools, and a buildable ~100-line example plugin. | its "Try the example" section |
| **[bg3-ps5-camera](https://github.com/nnnextra/bg3-ps5-camera)** | BG3 PS5 camera addresses and helpers: read/change the camera and ask the game for the real floor height (PS5 equivalent of `GetFloorLevel`). | its README's usage examples |

Inside this repo the same code lives in [`packages/`](packages/README.md), and our
**[developer guide](docs/DEVELOPER_GUIDE.md)** walks you through building and injecting your first plugin, using the
camera layer, or building your own menu. More technical notes: [docs/PORT_STATUS.md](docs/PORT_STATUS.md) (full
development/verification log), [docs/GATE1_FINDINGS.md](docs/GATE1_FINDINGS.md) (reverse-engineering notes),
[docs/RELEASE_NOTES.md](docs/RELEASE_NOTES.md).

## Project layout

```
true-third-person-camera-bg3-ps5/   (you are here)
├── dist/                      built files: ttpc.elf (plugin), ttpc_watch.elf (autoload watcher), ttpc_install.elf (one-file installer), ttpc_overlay_host.elf (menu loader)
├── packages/                  reusable pieces (also published as the three repos above)
│   ├── shellui-mod-menu/      overlay payload + host loader + rows.json + examples
│   ├── ps5-mod-kit/           include/ps5kit_mem.h, ps5kit_hook.h, tools/, examples/updatecamera_log/
│   └── bg3-ps5-camera/        camera offsets, floor query, floor clip (headers + source)
├── ps5/ttpc/main.cpp          the plugin itself (camera behaviour, settings, detection)
├── ps5/ttpc_watch/            autoload watcher payload (loads the plugin via nexHEN IPC at game start)
├── ps5/ttpc_install/          one-file installer payload (embeds plugin, watcher, overlay, menu layout and presets)
├── core/                      shared camera math (host-testable)
├── host_tests/                unit tests (run with any C++17 compiler)
├── scripts/                   build / deploy / install / web settings panel helpers
├── docs/                      developer guide, release notes, evidence log, verification checklist
├── presets/                   the eight built-in camera presets
└── third_party/               third-party sources (GPL-3.0 notices in THIRD_PARTY_NOTICES.md)
```

## Building it yourself (technical)

```sh
./scripts/sdk-build.sh make -C ps5/ttpc clean all           # plugin -> dist/ttpc.elf
./scripts/overlay-build.sh                                  # menu payload -> packages/shellui-mod-menu/overlay/bin/
cp packages/shellui-mod-menu/overlay/bin/ttpc_overlay_payload.elf packages/shellui-mod-menu/host_loader/bin/overlay_payload.elf
./scripts/sdk-build.sh make -C packages/shellui-mod-menu/host_loader clean all
./scripts/sdk-build.sh make -C ps5/ttpc_watch clean all     # autoload watcher -> dist/ttpc_watch.elf
./scripts/sdk-build.sh make -C ps5/ttpc_install clean all   # one-file installer -> dist/ttpc_install.elf
make -C packages/shellui-mod-menu/overlay host-test         # menu model unit test (host C++17)
cc -c -std=c99 ps5/ttpc_install/autoload_ini.c -o /tmp/autoload_ini.o
c++ -std=c++17 host_tests/test_installer_ini.cpp /tmp/autoload_ini.o -o host_tests/test_installer_ini && host_tests/test_installer_ini
./scripts/make-release.sh v1.14                             # clean source+binary tarball -> dist/
```

SDK container: `docker/Dockerfile.sdk` (Ubuntu 24.04 + clang/lld-18 + ps5-payload-sdk). `scripts/ps5.sh`,
`scripts/ps5ctl.py` and `scripts/ttpc_settings_ui.py` read the console IP from `TTC_PS5_IP`.

## Credits, license and technical background

GPL-3.0-or-later. This is a derivative of **[True Third-Person Camera](https://www.nexusmods.com/baldursgate3/mods/23959)**
by Relysia ([source](https://github.com/TheRelysia/BG3-True-Third-Person-Camera), GPL-3.0) and builds on
**[Native Camera Tweaks](https://github.com/ersh1/BG3_NativeCameraTweaks)** by Ershin (GPL-3.0). The ShellUI host loader derives from [ps5-new-overlay](https://github.com/smoxa/ps5-new-overlay)
(GPL-3.0, smoxa / John Tornblom). See [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) and [`COPYING`](COPYING) for
the full attribution and license texts. All trademarks and game content remain with their owners.

How it works in one paragraph: a native ELF plugin hooks the game's camera update, pitch, zoom/input and camera-query
functions, re-implements the PC mod's camera behaviour against the PS5 build, reads game state (turn-based mode,
wild shapes, statuses) directly from the engine's components, and uses the engine's own physics sweep to find the real
floor height. The in-game menu is a separate overlay drawn by the PS5 system shell with the controller "leased" to it
while open. Everything is implemented from scratch against the retail binary; no Script Extender, no game files.
