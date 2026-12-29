# Third-party notices and attribution

`ttpc-ps5` is a derivative work released under **GPL-3.0-or-later**. It ports the PC mod
**True Third-Person Camera** to the PS5 build of Baldur's Gate 3 and reuses/derives from the
following third-party projects. All trademarks and copyrights remain with their respective owners.
No game code or game assets are included in this repository or in the distributed plugins.

| Component | Author / Source | License | How it is used here |
|---|---|---|---|
| **True Third-Person Camera** (BG3 Nexus mod 23959) | Relysia — <https://github.com/TheRelysia/BG3-True-Third-Person-Camera> (source: linked repo; not vendored here) | GPL-3.0-or-later (see `COPYING` in this repository) | Primary upsteam: camera math, close/far framing, pitch control, action-mode suspend, anchor easing, combat focus/action camera, settings/presets semantics. The PS5 plugin (`ps5/ttpc/main.cpp`) is a C++ re-implementation of these behaviours against the PS5 binary (`PPSA14002` v01.800.905). |
| **Native Camera Tweaks** | Ershin — <https://github.com/ersh1/BG3_NativeCameraTweaks> (Nexus 945) | GPL-3.0 | Upstream dependency of True Third-Person Camera; pitch unlock and camera-mode rules were studied via the upstream port and its comments. No Native Camera Tweaks source is vendored here. |
| **bg3se** (Baldur's Gate 3 Script Extender) | Norbyte — <https://github.com/Norbyte/bg3se> (not redistributed here) | "Commons Clause" License Condition v1.0 | Used as **documentation only** (component/struct layouts such as `ecl::GameCameraBehavior`, `ecl::Character`, `eoc::shapeshift::*`). Not linked, compiled, or redistributed in the PS5 plugin. |
| **bg3le** | Lenon Kitchens — <https://github.com/lenonk/bg3le> (not redistributed here) | MIT | Reference for Linux-native Script Extender layout; documentation only. |
| **ps5-new-overlay** ShellUI/loader sources | smoxa — <https://github.com/smoxa/ps5-new-overlay> (loader portions by John Tornblom) | GPL-3.0 | `host_loader/loader/` and `host_loader/common/` are derived from the ps5-new-overlay ELF loader/injector (ucred/ptrace escalation, embedded payload injection, ShellUI process attach). Modified for this project to embed `bin/overlay_payload.elf` and to log to `/data/ttpc/overlay.log`. |
| **ploader** (ps5-plugin-loader) | entity6 — <https://github.com/entity6/ps5-plugin-loader> (vendored in `third_party/ploader/`) | GPL-3.0 | PS5 in-game PRX/ELF plugin loader used as a reference/injector during bring-up. |
| **onionhen_sprx_hello** | OnionHEN project — PRX example (vendored in `third_party/onionhen_sprx_hello/`) | See upstream project | Minimal standalone PRX example used as a build/smoke-test reference. |
| **ps5-payload-sdk** | <https://github.com/ps5-payload-dev/sdk> | GPL-3.0-or-later (toolchain) | Build toolchain only (clang/lld, libkernel stubs, `prospero-clang`). Not redistributed. |

## Original work in this repository

The following are original to this port and are released under GPL-3.0-or-later together with the port:

- `ps5/ttpc/` — the PS5 plugin (hooks, native camera state bridge, PS5-specific wildshape/status auto-detection,
  anchor/glide logic, R3 in-game menu, config/preset hot-reload, ShellUI capture lease).
- `shellui_overlay/` — the ShellUI PUI/Mono overlay payload, MCM-style model (`overlay_model.*`, `rows.json`),
  capture-lease host glue and the embedded host-loader additions.
- `core/` — shared camera math headers and `host_tests/`.
- `scripts/`, `tools/`, `docs/` — build, deployment and verification tooling/documentation.

## Upstream licence texts

- GPL-3.0: `COPYING` (in this repository)
- Upstream project licenses: see their linked repositories (True Third-Person Camera GPL-3.0; Native Camera Tweaks
  GPL-3.0; ps5-new-overlay GPL-3.0; ploader GPL-3.0; ps5-payload-sdk GPL-3.0-or-later).
- bg3se (Commons Clause) and bg3le (MIT) are referenced as documentation only; no code from them is included.

This program is free software: you can redistribute it and/or modify it under the terms of the GNU
General Public License as published by the Free Software Foundation, either version 3 of the License,
or (at your option) any later version. It is distributed WITHOUT ANY WARRANTY; without even the implied
warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
more details.
