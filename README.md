# True Third-Person Camera for Baldur's Gate 3 on PS5

A PS5 port of the PC camera mod **True Third-Person Camera**. It gives Baldur's Gate 3 a close,
over-the-shoulder camera that follows your character the way modern action games do — with free look, a dynamic combat
camera, presets, and a proper in-game settings menu — all controlled with the DualSense and no PC needed while playing.

![Hera looking out over the Rosymorn Monastery Trail with True Third-Person Camera](docs/visuals/hero-1080.jpg)

*In-game on PS5, close view on the Rosymorn Monastery Trail.*

New here? Read [Install](#install-for-players) and [Controls](#controls), then you're set.
Prefer a web page? There is a visual site with the screenshots and clips at
**[nnnextra.github.io/ttpc-ps5](https://nnnextra.github.io/ttpc-ps5/)**.

## See it in action

**Before and after — at the closest the stock camera gets.** Left: Baldur's Gate 3's own camera, zoomed in as far as
it goes. Right: True Third-Person Camera after holding Square, on the same trail and spot. No trick angles — the stock
camera simply sits high and can't tilt up.

![BEFORE: stock camera zoomed in as far as it goes. AFTER: True Third-Person Camera close view on the same trail](docs/visuals/stock-vs-ttpc.jpg)

**One button.** Hold **Square** for a moment and the camera drops in behind your character; press it again and the
stock camera is back. In this clip the mod is on first (AFTER), then one tap returns to the stock camera (BEFORE) —
no sound:

![One tap toggles from True Third-Person Camera (AFTER) back to the stock camera (BEFORE)](docs/visuals/toggle.gif)

[Full 1080p60 clip, 4 seconds](docs/visuals/toggle.mp4).

**It sticks to your character.** The stock camera floats high and loosely follows; True Third-Person Camera stays
locked close behind your character while you move. BEFORE: stock camera walking the trail. AFTER: the mod on the same
kind of walk:

![Camera tracking comparison: BEFORE stock camera walking far above; AFTER True Third-Person Camera locked behind the character](docs/visuals/camera-tracking.gif)

[Full 1080p60 clip, 12 seconds](docs/visuals/camera-tracking.mp4).

**Free look — tilt up and pan around.** Use the right stick to look up at the sky or pan across the valley, outdoors
and indoors. Here is a pan across the Rosymorn Monastery vista:

![Free look pan across the Rosymorn Monastery vista with True Third-Person Camera](docs/visuals/free-look-pan.gif)

[Full 1080p60 pan clip, 13 seconds, no sound](docs/visuals/free-look-pan.mp4). And indoors, looking up at Moonrise
Towers:

![Hera looking up at the vaulted ceiling and statue knights in Moonrise Towers](docs/visuals/moonrise-stairway-1080.jpg)

*Same save: [the vaulted ceiling and Moonrise gates](docs/visuals/moonrise-vault-1080.jpg).*

**Swap shoulders whenever you like.** Hold **Triangle** to flip the camera to the other shoulder — here left and right
at the same spot:

| Over the left shoulder | Over the right shoulder |
|---|---|
| ![True Third-Person Camera over Hera's left shoulder](docs/visuals/shoulder-left-1080.jpg) | ![True Third-Person Camera over Hera's right shoulder](docs/visuals/shoulder-right-1080.jpg) |

**Everything is adjustable in-game.** Hold **L3 + R3** to open the menu; the game ignores the controller while it is
open, and changes apply instantly (native 1920×1080 captures):

| Global settings | Close Camera settings |
|---|---|
| ![Global settings tab](docs/visuals/menu-global.png) | ![Close Camera settings tab](docs/visuals/menu-close-camera.png) |

Full-size stills and how they were captured: [docs/visuals](docs/visuals/README.md).

## What it does

- **Close third-person view** — press and hold **Square** to move the camera in close behind your character; hold again
  to return to the normal wide view. The game's normal camera is still there whenever you want it.
- **Sticks to your character** — close view stays locked right behind your character while you move, instead of
  floating high and loosely following like the stock camera.
- **Free look** — tilt the camera up and down with the right stick instead of being stuck at the game's fixed angles.
- **Combat camera** — on your turn it stays close and over the shoulder; while aiming/targeting it pulls back for a
  clear view. Enemy turns use the game's own cameras, then glide smoothly back to you.
- **Always knows what's going on** — switches automatically for turn-based/combat mode, wild shapes (all 15 forms have
  their own height/zoom tuning), and works whether you're walking, running, crouching or back at camp.
- **Never sinks into the ground** — it asks the game for the real floor height and pulls the camera in when you look
  up, plus close view stops at a comfortable -45° so the camera doesn't swing under your feet.
- **Nine ready-made camera styles** — Relysia Default, Hellblade, The Witcher 3, Red Dead Redemption 2, Elden Ring,
  Batman: Arkham Knight, Avatar, Split Screen and Wide Angle — plus any custom presets you add.
- **Proper in-game menu** — hold **L3 + R3** to open a four-tab settings panel (Global, Close Camera, Combat Camera,
  Far Camera) with 40 options, a preset picker and plain-English descriptions. Everything applies instantly.
- **Optional extras** — choose how the game looks/feels with settings like FOV, offsets, zoom limits, sensitivity,
  shoulder swap and more. A basic built-in menu is also available if you don't install the fancy one.

## What you need

- A **jailbroken PS5** with a way to load ELF plugins into a running game — the project was developed on **firmware
  14.42** with **nexHEN** (other loaders that inject ELF files should work too).
- **Baldur's Gate 3 on PS5, title `PPSA14002`, game version `v01.800.905`.** This exact version is required — other
  versions have different code addresses, and the mod safely refuses to load rather than risk breaking anything.
  A future game patch will need an updated release.
- For the fancy in-game menu: a way to inject an ELF into the PS5's system UI (`SceShellUI`) — the included
  `ttpc_overlay_host.elf` does that for you once launched with a compatible loader. Without it the mod still works
  using the simple hold-R3 menu.
- **No game files are included or needed** — just your own copy of the game.

## Install (for players)

You need the files from the [latest release](https://github.com/nnnextra/ttpc-ps5/releases/latest) (the
`-src.tar.gz` contains everything below) and a way to move files to your PS5 (FTP or a file-manager app).

1. **Copy the plugin** — put `dist/ttpc.elf` on your PS5 at `/data/nexHEN/plugins/ttpc.elf`
   (or anywhere you like if you use a different loader).
2. **Copy the menu layout** (for the in-game menu) — put
   `packages/shellui-mod-menu/overlay/rows.json` at `/data/ttpc/overlay/rows.json`.
3. **Optional:** copy the `presets/*.json` files to `/data/ttpc/presets/` if you want to swap presets quickly.
4. **Start the game**, load a save, then load the plugin:
   - with nexHEN: `python3 scripts/ps5ctl.py inject /data/nexHEN/plugins/ttpc.elf` from a PC on the same network
     (set `TTC_PS5_IP=<your PS5's IP>` first; or load it from nexHEN's plugin manager if yours supports that), or
   - any other ELF injector: inject `ttpc.elf` into the running game process.
5. **(Fancy menu only)** With the game running, launch `ttpc_overlay_host.elf` from
   `packages/shellui-mod-menu/host_loader/bin/` using the loader you use for system-UI ELFs (the project's own
   instructions are in the [developer guide](docs/DEVELOPER_GUIDE.md)).
6. Done! In game, **hold Square** to switch the close camera on/off, and **hold L3 + R3** for the settings menu.

**Updating:** close the game, replace `/data/nexHEN/plugins/ttpc.elf` with the new release, relaunch and inject again.
One plugin per game session — relaunching is how you unload it.

## Controls

| Action | Control |
|---|---|
| Switch close view ↔ normal view | hold **Square** (~0.25 s) |
| Swap shoulder (left/right side) | hold **Triangle** (~0.25 s) |
| Turn / tilt the camera | **right stick** (left/right turns, up/down tilts freely) |
| Zoom in normal (far) view | hold **L3** + **L2/R2** |
| Action wheel (as usual) | **R2** |
| Cursor / target selection | tap **L3** (as in the base game) |
| Open/close the settings menu | hold **L3 + R3** (~0.6 s) |
| Menu navigation | **D-pad** move, **L1/R1** change tab, **left/right** change a value, **Cross** opens the preset picker, **Circle** closes |
| Simple fallback menu | hold **R3** (~0.45 s) — only needed if the fancy menu isn't installed |

## The in-game menu

Hold **L3 + R3** while playing. Four tabs:

- **Global** — preset picker, look sensitivity, invert pitch, pitch limits, FOV/offset options, position/zoom lock,
  L2/R2 pitch remap, the close up-look limit, and whether the little "view changed" popup appears.
- **Close Camera** — close distance, field of view, horizontal/vertical framing, running/crouch/cast adjustments.
- **Combat Camera** — combat zoom/FOV and aiming-camera options.
- **Far Camera** — normal-view zoom/FOV and "Use Vanilla Camera in Far View".

Changes apply **immediately** and are saved automatically to `/data/ttpc/settings.json`. The menu also remembers where
you left off, and while it's open the game ignores the controller so you don't accidentally move your character. Close
it with **Circle** (it no longer disappears on its own).

**Presets:** select the **Preset** row and press **Cross** to pick from the built-in styles. To add your own, drop a
JSON file in `/data/ttpc/presets/` shaped like the included ones (`{ "name": "...", "preset": { "key": value, ... } }`).

**Settings files (for tinkerers):** `/data/ttpc/settings.json` (shared with the menu), `/data/ttpc/config.txt`
(advanced), `/data/ttpc/active_preset.txt`. Edit any of them while playing and the change applies within a second.
There is also an optional web panel (`scripts/ttpc_settings_ui.py`) for editing settings from a PC browser.

## If something goes wrong

- **Nothing happens / the log says "prologue mismatch":** your game isn't version `v01.800.905` (or an update moved
  the code). The mod detects this and stops without touching the game. Update the mod when a new release exists.
- **The plugin won't load:** it must be injected into the *running game* after it has started; a new build needs a
  game relaunch first. Look at `/data/ttpc/ttpc.log` and `/data/ttpc/crash.log`.
- **L3+R3 menu doesn't open:** the optional `ttpc_overlay_host.elf` must be running (it's injected into the PS5 shell
  process, not the game). Meanwhile, hold **R3** for the simple built-in menu. The overlay's log is
  `/data/ttpc/overlay.log`.
- **Menu closed / controller not reaching the game:** the mod releases the controller automatically ~6 s after the
  menu stops responding. You can also request a clean unload by creating the file `/system_tmp/ttpc_overlay_unload`
  (or just restart the game).
- **BG3 Photo Mode doesn't open with L3+R3:** while the menu overlay is running it owns **L3+R3**, so the game's own
  Photo Mode never sees that chord. Unload the overlay (create `/system_tmp/ttpc_overlay_unload`, or don't launch the
  overlay host) and **L3+R3** opens Photo Mode again; close/far view and the simple hold-**R3** menu keep working.
  Launch the overlay host again to get the full menu back.
- **Textures load in slowly:** this happens without the mod too (we tested a vanilla launch) — it's the game/install
  environment, not this mod.
- **Camera clips or does something odd?** Log files are at `/data/ttpc/` (`ttpc.log`, `overlay.log`); include them when
  reporting an issue.

## Known limitations

- Only for the exact game version `PPSA14002 v01.800.905` (tested on PS5 firmware 14.42).
- Not yet testable with the saves available here: high-level druid wild shapes (Lv10+), planar ally summons (their
  auto-detection is inactive on PS5), and the "Steeped in Bliss" status effect; two-controller split-screen. These are
  coded but unverified — if you have the saves, feedback is welcome!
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
ttpc-ps5/                     (you are here)
├── dist/                      built files: ttpc.elf (plugin), ttpc_overlay_host.elf (menu loader)
├── packages/                  reusable pieces (also published as the three repos above)
│   ├── shellui-mod-menu/      overlay payload + host loader + rows.json + examples
│   ├── ps5-mod-kit/           include/ps5kit_mem.h, ps5kit_hook.h, tools/, examples/updatecamera_log/
│   └── bg3-ps5-camera/        camera offsets, floor query, floor clip (headers + source)
├── ps5/ttpc/main.cpp          the plugin itself (camera behaviour, settings, detection)
├── core/                      shared camera math (host-testable)
├── host_tests/                unit tests (run with any C++17 compiler)
├── scripts/                   build / deploy / web settings panel helpers
├── docs/                      developer guide, release notes, evidence log, verification checklist
├── presets/                   the nine built-in camera presets
└── third_party/               third-party sources (GPL-3.0 notices in THIRD_PARTY_NOTICES.md)
```

## Building it yourself (technical)

```sh
./scripts/sdk-build.sh make -C ps5/ttpc clean all           # plugin -> dist/ttpc.elf
./scripts/overlay-build.sh                                  # menu payload -> packages/shellui-mod-menu/overlay/bin/
cp packages/shellui-mod-menu/overlay/bin/ttpc_overlay_payload.elf packages/shellui-mod-menu/host_loader/bin/overlay_payload.elf
./scripts/sdk-build.sh make -C packages/shellui-mod-menu/host_loader clean all
make -C packages/shellui-mod-menu/overlay host-test         # menu model unit test (host C++17)
./scripts/make-release.sh v1.09                             # clean source+binary tarball -> dist/
```

SDK container: `docker/Dockerfile.sdk` (Ubuntu 24.04 + clang/lld-18 + ps5-payload-sdk). `scripts/ps5.sh`,
`scripts/ps5ctl.py` and `scripts/ttpc_settings_ui.py` read the console IP from `TTC_PS5_IP`.

## Credits, license and technical background

GPL-3.0-or-later. This is a derivative of **[True Third-Person Camera](https://github.com/TheRelysia/BG3-True-Third-Person-Camera)**
by Relysia (GPL-3.0) and builds on **[Native Camera Tweaks](https://github.com/ersh1/BG3_NativeCameraTweaks)** by
Ershin (GPL-3.0). The ShellUI host loader derives from [ps5-new-overlay](https://github.com/smoxa/ps5-new-overlay)
(GPL-3.0, smoxa / John Tornblom). See [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) and [`COPYING`](COPYING) for
the full attribution and license texts. All trademarks and game content remain with their owners.

How it works in one paragraph: a native ELF plugin hooks the game's camera update, pitch, zoom/input and camera-query
functions, re-implements the PC mod's camera behaviour against the PS5 build, reads game state (turn-based mode,
wild shapes, statuses) directly from the engine's components, and uses the engine's own physics sweep to find the real
floor height. The in-game menu is a separate overlay drawn by the PS5 system shell with the controller "leased" to it
while open. Everything is implemented from scratch against the retail binary; no Script Extender, no game files.
