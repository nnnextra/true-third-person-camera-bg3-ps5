# TTPC compact ShellUI overlay — reference implementation

Implements an MCM-style ShellUI overlay drawn by ShellUI (PUI/Mono) over the running game: four tabs (Global,
Close Camera, Combat Camera, Far Camera) with section headers, all rows visible, per-row description and a modal
Preset Picker. It edits `/data/ttpc/settings.json` (MCM key names) and applies `/data/ttpc/presets/*.json` directly,
and shows a bottom-centre camera status popup while Square is held >= 250 ms. No plugin IPC, no game hooks, no game memory
(status popup reads the plugin-written `camera_state.txt`).

## Files
| File | Role |
|---|---|
| `rows.json` | declarative row set (30 rows = 29 MCM settings + immersive toggle; 4 tabs, section headers, descriptions, limits/step/defaults) |
| `overlay_model.h/.cpp` | platform-neutral model: JSON parser/loaders, atomic settings/preset writes, navigation state machine, idle fade/hint timers, visual snapshot |
| `pui_overlay.h/.cpp` | PUI/Mono widget layer: `Game` scene RootWidget attach, tabbed menu panel, section headers, description/footer, hint pill, Square-hold camera status popup |
| `main.cpp` | ShellUI payload worker thread: L3+R3 hold, L1/R1 tabs, D-pad/Cross/Circle handling, repeat, capture lease check, Square-hold status popup, fail-closed lifecycle |
| `host_glue.h` | shared `PadState` + capture-lease file paths (`/data/ttpc/overlay_capture.txt`, `_ack.txt`) |
| `host_glue_ps5.cpp` | PS5 host glue (strong definitions of the weak seam): libmonosgen-2.0 resolver via `kernel_dynlib_handle/dlsym` + `mono_thread_attach`, libScePad `scePadGetHandle/ReadState`, file-based capture lease handshake with TTPC-PS5 v0.60+ plugin |
| `tests/test_model.cpp` | host unit test for the model (no console needed) |

## Host integration seam (`main.cpp` weak symbols)
The payload is injected into `SceShellUI` by a 14.42-capable host. `host_glue_ps5.cpp` provides the strong definitions:
- `bool ttpcov_host_resolve_mono(ttpcov::MonoApi*)` — resolves libmonosgen-2.0.sprx via `kernel_dynlib_handle` and
  `kernel_dynlib_dlsym` (same kernel API as the TTPC game plugin), requires all 14 Mono entry points, then calls
  `mono_thread_attach(mono_get_root_domain())`. PUI/AppSystem assemblies are opened from `/system_ex/common_ex/lib/`
  first, then by bare name.
- `bool ttpcov_host_pad_read(ttpcov::PadState*)` — libScePad `scePadGetHandle` (tries foreground user IDs) +
  `scePadReadState`.
- `bool ttpcov_host_pad_capture_acquire()` / `void ttpcov_host_pad_capture_release()` — lease handshake with the
  TTPC-PS5 v0.60+ game plugin: the overlay creates `/data/ttpc/overlay_capture.txt` and waits up to 1000 ms for
  `/data/ttpc/overlay_capture_ack.txt`. The plugin polls the request every 8 UpdateCamera calls (~133 ms), neutralises the
  game pad (`scePadReadState`/`scePadRead` hooks + internal pull input) while it exists, and creates the ack. On
  release the overlay deletes both files. **Fail-closed:** no ack within 1 s → request removed and overlay does
  not open; if the plugin is not running (v0.59 or older) the overlay stays closed.

`/system_tmp/ttpc_overlay_ready` is created when attached; write `/system_tmp/ttpc_overlay_unload` to ask the payload
to detach and exit cleanly (unload hook).

## Build
- Host model tests: `make host-test` (uses the system clang/g++; no PS5 SDK needed).
- Payload: `../scripts/overlay-build.sh` (runs the pinned Docker SDK container, downloads the ps5-payload-sdk v0.43
  release zip which includes libc++ and builds `bin/ttpc_overlay_payload.elf`; the pinned Docker SDK image itself has
  C headers only, so a plain `make` there cannot compile STL). Because v0.43's libkernel/crt1 lack
  `kernel_dynlib_handle/dlsym`, the link pulls the pinned SDK's `crt1.o` (with `--allow-multiple-definition`, our
  `_start` stays the entry) and provides a stub `main` for its unused CRT start. Equivalent manual:
  `make PS5_PAYLOAD_SDK=<sdk-with-libcxx> KERNEL_LIB=/opt/ps5-payload-sdk/target/lib/crt1.o`.
  Built payload (host glue included): 689688 bytes, ELF entry `_start` at 0x1260; strong `ttpcov_host_*` and
  `kernel_dynlib_handle/dlsym` symbols present.
  The PUI/Mono payload is an integration reference and has not been injected on the console in this session
  (ShellUI is a shared system process; follow the test plan in the spec §8 on a spare session and keep the
  fail-closed defaults).

## Console data contract
- `/data/ttpc/settings.json` — flat MCM keys; atomic write (`settings.json.tmp` + rename); plugin reloads within
  ~0.5 s (`config_files_changed` + `reload_all` last-writer-wins, TTPC-PS5 v0.53+).
- `/data/ttpc/presets/*.json` — 8 shipped presets (`{ "name": ..., "preset": { 16 MCM keys } }`).
- `/data/ttpc/active_preset.txt` — `default` after manual edits (label reset); preset id after a preset apply.
- `/data/ttpc/overlay/rows.json` — optional override of the compiled/default row set (same schema as `rows.json`).
- `/data/ttpc/overlay_state.json` — last selected preset / row index.

License: GPL-3.0-or-later (part of the TTPC-PS5 port; upstream True Third-Person Camera © Relysia, GPL-3.0).
PUI/Mono approach informed by the public ShellUI overlay prior art (ps5-new-overlay, OnionHEN, Prospero-Menu).
