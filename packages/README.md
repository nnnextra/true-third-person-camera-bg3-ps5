# packages/ — reusable pieces extracted from the mod

`ttpc-ps5` is the mod (the application). The pieces other PS5 modders can reuse are kept in `packages/` so they
have a clear boundary and can later be lifted into their own repositories without changing the mod.

| package | what it is | audience | status |
|---|---|---|---|
| `shellui-mod-menu/` | Generic in-game overlay settings menu for PS5: ShellUI PUI/Mono payload, MCM-style model (`rows.json` schema, tabs, sliders, picker, popups), host loader (ps5-new-overlay derived) and the controller capture-lease/heartbeat protocol. The mod's menu is just one `rows.json` + settings file. | any PS5 mod that wants a controller-driven settings menu without Script Extender | **extracted and working** (build + host tests live here) |
| `ps5-mod-kit/` | Generic PS5 in-game plugin infrastructure: `include/ps5kit_mem.h` (memory read/write helpers), `include/ps5kit_hook.h` (abs-jump/trampoline emission), `tools/` (ELF/RE helper scripts); async logger/crash handler/pad hooks/config helpers/deploy scripts still to extract from `ps5/ttpc/main.cpp` and `scripts/`. | anyone writing an injected PS5 ELF plugin | partially extracted (v1.08: mem + hook helpers + tools) |
| `bg3-ps5-camera/` | BG3 camera native layer for PPSA14002 v01.800.905: `include/bg3ps5_camera.h` (hook offsets, CameraObject/CameraDefinition offsets, API) + `src/bg3ps5_camera.cpp` (camera query hook context cache, real floor query via 0x38c3bd0, iterative floor-clip). | other camera / photo-mode / FOV mods | **extracted and used by the mod** (v1.08) |
| `bg3-ps5-bridge/` *(future)* | Script-Extender-less game-state readers: component manager walk, FixedString resolver, character/trigger lookup, status scan conventions. | any BG3 PS5 mod needing live game state | planned — currently inside `ps5/ttpc/main.cpp` |

## Standalone repositories

Each package is also published as its own repository (plain-language READMEs, examples, notices):

- https://github.com/nnnextra/shellui-mod-menu
- https://github.com/nnnextra/ps5-mod-kit
- https://github.com/nnnextra/bg3-ps5-camera

## How the mod uses them

`ps5/ttpc/main.cpp` includes the packages directly from the repo (no submodules yet). The ShellUI menu talks to the
plugin only through the documented files (`/data/ttpc/settings.json`, `active_preset.txt`, `presets/`,
`overlay_capture.txt` + `_ack.txt`, `/system_tmp/ttpc_overlay_ready` heartbeat). When a package gets an external
consumer it can be lifted into its own GPL-3.0-or-later repository and pinned as a submodule/tag.

## Split-out order

1. `shellui-mod-menu` — clean boundary, ready to move to its own repo whenever needed.
2. `ps5-mod-kit` — move hook/log/pad/config helpers + `scripts/sdk-build.sh`, `ps5.sh`, `ps5ctl.py`.
3. `bg3-ps5-camera` (with offsets as a versioned data header) and then `bg3-ps5-bridge`.

All packages are GPL-3.0-or-later; see `COPYING` and `THIRD_PARTY_NOTICES.md` (ShellUI host loader derives from
ps5-new-overlay, GPL-3.0). Never add game code, EBOOT dumps or game assets.
