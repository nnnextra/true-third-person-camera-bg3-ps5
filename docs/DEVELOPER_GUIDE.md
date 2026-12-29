# Developer guide — building on the ttpc-ps5 toolkit

This page is for PS5 modders who want to reuse pieces of ttpc-ps5 instead of starting from scratch. Everything here is
GPL-3.0-or-later; no game code or assets are included. The reusable code lives in [`packages/`](../packages/README.md)
and is also published as standalone repositories:
[shellui-mod-menu](https://github.com/nnnextra/shellui-mod-menu) ·
[ps5-mod-kit](https://github.com/nnnextra/ps5-mod-kit) ·
[bg3-ps5-camera](https://github.com/nnnextra/bg3-ps5-camera).

| package | what you get | use it for |
|---|---|---|
| [`packages/ps5-mod-kit`](../packages/ps5-mod-kit/README.md) | `include/ps5kit_mem.h` (safe memory read/write helpers), `include/ps5kit_hook.h` (absolute-jump/trampoline emitter), `tools/` (ELF/capstone RE helpers), minimal example plugin | any injected PS5 ELF plugin |
| [`packages/bg3-ps5-camera`](../packages/bg3-ps5-camera/README.md) | `include/bg3ps5_camera.h` (hook sites + `CameraObject`/`CameraDefinition` offsets for PPSA14002 v01.800.905), `src/bg3ps5_camera.cpp` (camera query hook, real floor query, floor-clip) | camera / FOV / photo-mode mods for BG3 PS5 |
| [`packages/shellui-mod-menu`](../packages/shellui-mod-menu/README.md) | ShellUI PUI/Mono overlay settings menu: payload, MCM-style model (`overlay_model.*`, `rows.json` schema), host loader, controller capture-lease protocol, minimal example `examples/minimal_rows.json` | any PS5 mod that wants a controller-driven in-game settings menu without Script Extender |

## Before you start

- **Exact versions matter.** The offsets in `bg3-ps5-camera` and the example are for **Baldur's Gate 3 `PPSA14002`
  v01.800.905** on **jailbroken PS5 firmware 14.42**. A game update will move the code; re-verify offsets before
  assuming anything works.
- **Environment:** the dev setup was nexHEN (ELF plugin injection into the running game) + a payload loader that
  injects ELFs into `SceShellUI` (for the menu). Any equivalent ELF injector works.
- **Tooling:** Docker (for the `ps5-payload-sdk` build container, see `scripts/sdk-build.sh` and
  `docker/Dockerfile.sdk`), a host C++17 compiler for unit tests, and FTP/curl access to the console (scripts read
  `TTC_PS5_IP`).
- **Never ship game code or assets** (no EBOOT dumps, PAKs, or extracted samples). All packages are GPL-3.0-or-later —
  keep the notices and share your source.

## 1. Build and inject your first plugin (the `updatecamera_log` example)

The example in [`packages/ps5-mod-kit/examples/updatecamera_log/main.cpp`](../packages/ps5-mod-kit/examples/updatecamera_log/main.cpp)
is ~100 lines. It hooks `UpdateCamera` (entry `0x38b22d0`), logs the camera's desired root position every ~120 calls
to `/data/ttpc_example.log`, and always calls the original function through a trampoline.

```sh
# from the repo root
./scripts/sdk-build.sh build-image          # first time only: builds the ttc-ps5-sdk docker image
./scripts/sdk-build.sh make -C packages/ps5-mod-kit/examples/updatecamera_log
# -> packages/ps5-mod-kit/examples/updatecamera_log/out/example_updatecamera.elf

# copy + inject into the running game (game must be at/in a save; one ELF per game process)
./scripts/ps5.sh put <console-ip> packages/ps5-mod-kit/examples/updatecamera_log/out/example_updatecamera.elf /data/example_updatecamera.elf
python3 scripts/ps5ctl.py inject /data/example_updatecamera.elf
# read the log via FTP
curl -s ftp://<console-ip>:2121/data/ttpc_example.log | tail
```

The hook pattern (see `ps5kit_hook.h` and the example):
1. Resolve the eboot base (`kernel_dynlib_handle(pid, "eboot.bin", &h)` + `kernel_dynlib_mapbase_addr`).
2. Make the target page writable (`kernel_get_vmem_protection` / `kernel_set_vmem_protection(..., 7)`).
3. **Verify the prologue bytes** you intend to overwrite (the example checks the 12-byte `UpdateCamera` prologue;
   abort on mismatch instead of corrupting code).
4. Copy those bytes into a trampoline buffer, append `ps5kit_emit_abs_jmp(tramp + n, entry + n)`.
5. Overwrite the entry with `ps5kit_emit_abs_jmp(patch, (uint64_t)&your_wrapper)`, copy the patch, `__builtin___clear_cache`.
6. In `your_wrapper`, do your work, then call the trampoline so the original function still executes.
7. Anything your wrapper calls must match the target's calling convention (the game is SysV x86-64: integer args in
   rdi/rsi/rdx/rcx/r8/r9, floats in xmm0..; see the `main.cpp` wrappers for examples with float args).

> Plugin main() runs on a loader thread when injected. Do not patch more than needed, log every hook result, and keep a
> crash log (the mod writes `/data/ttpc/crash.log` from a SIGSEGV handler — copy the pattern).

## 2. Using `bg3-ps5-camera` (BG3 camera layer)

Include `bg3ps5_camera.h` (and `ps5kit_mem.h` for `rdf`/`wrF` etc.). Quick tour:

- **Offsets:** `OFF_UPDATE_CAMERA 0x38b22d0`, `OFF_DEFAULT_PITCH 0x38e1210`, `OFF_SET_DEFAULT_ZOOM 0x387d5c0`,
  `OFF_CAM_QUERY 0x38c3bd0`; `CameraObject` fields (`CAM_ROOT 0x18`, `CAM_DESIRED_ROOT 0x24`, `CAM_UNK_ROOT_B 0x48`,
  current zoom `0x54/0x58`, `CAM_DESIRED_ZOOM 0x5C`, rotation `0x70`, `CAM_FLAGS 0xA8`, `CAM_POS_ZOOM 0x15C`,
  `CAM_CURRENT_ZOOM 0x160`, `CAM_CURRENT_PITCH 0x164`); `CameraDefinition` fields relative to the definition base
  (`CAM singleton + DEF_EXP 0x834 / DEF_COMBAT 0x9C8 / DEF_ALT 0xCF0`). How they were found: `docs/GATE1_FINDINGS.md`
  and the v0.x/v1.x entries in `docs/PORT_STATUS.md`.
- **Real floor query:** install the hook on `0x38c3bd0` (see `ps5/ttpc/main.cpp` hook 6 — 20-byte prologue, copied to a
  trampoline, calls `ttpc_cam_set_query_trampoline(tramp)` and patches the entry to `ttpc_cam_hook_query`). Once the
  game calls it (every camera frame), `ttpc_cam_floor_query(x, y_top, z, depth, radius, &floor_y)` sweeps a small sphere
  down from `(x, y_top, z)` and returns the contact-point Y of the first upward-facing hit — a PS5 `GetFloorLevel`
  replacement. This is the trickiest part to replicate (needs the camera's cached filter/world context from the hook).
- **Floor clip:** `ttpc_cam_floor_clip_at(cam, z0, &result)` implements the upstream `AdjustCameraZoomForPitch` loop
  (starts from your current zoom, queries the real floor, steps down on a 0.01 grid until the camera is above
  floor + 0.1 m; never increases zoom). See the mod's `far_floor_clip_update` and close-view branch for where to call
  it (mid-`UpdateCamera` after the zoom update, before the camera position is computed — cave at `0x38ba9c1`).

## 3. Using `shellui-mod-menu` (in-game settings menu)

- **Menu content is data:** copy `packages/shellui-mod-menu/examples/minimal_rows.json` to `/data/ttpc/overlay/rows.json`
  (back up the mod's 40-row file first), unload/re-inject the overlay (see below) and open the menu with L3+R3 — you
  get a 2-row example page. Row types: `toggle` (key → `settings.json` bool), `float`/`int` (key, min, max, step,
  format, default), `preset` (preset picker, a folder of `*.json` presets with `{ "name": ..., "preset": { key: value } }`),
  `info` (read-only). Tabs are fixed to Global / Close Camera / Combat Camera / Far Camera (`tab` field); `section`
  starts a section header; `desc` shows in the description box.
- **Settings contract:** everything is a flat JSON key in `settings.json` (`/data/ttpc/settings.json` in the current
  port; the overlay model's `ConfigPaths` are set in `main.cpp`). Toggles write `true/false`, sliders numbers; the
  preset picker also updates `active_preset.txt` and redraws the preset as `(custom)` when the file was hand-edited.
- **Capture lease:** while open the overlay creates `/data/ttpc/overlay_capture.txt` and waits for
  `/data/ttpc/overlay_capture_ack.txt` (max 1 s, fail-closed). The game plugin polls the request, neutralises the game
  pad, writes the ack, and keeps it while the request + `/system_tmp/ttpc_overlay_ready` heartbeat (touched every
  ~400 ms, 2 bytes) are fresh; stale leases are dropped automatically. On close, both the request and ack are removed.
  If you write your own plugin side, copy the ~40-line lease block from `ps5/ttpc/main.cpp` (search
  `overlay capture: ON`) and the hooks that neutralise pad reads (`hook_pad_readstate`/`pad_neutralize`).
- **Build / run / unload:** `./scripts/overlay-build.sh`, copy `packages/shellui-mod-menu/overlay/bin/ttpc_overlay_payload.elf`
  to `.../host_loader/bin/overlay_payload.elf`, `./scripts/sdk-build.sh make -C packages/shellui-mod-menu/host_loader clean all`,
  then inject `packages/shellui-mod-menu/host_loader/bin/ttpc_overlay_host.elf` into SceShellUI via your ELF loader
  (dev: `./scripts/ps5.sh send <console-ip> ...`). To unload: create `/system_tmp/ttpc_overlay_unload` (FTP `-T` an
  empty/1-byte file); the overlay consumes the marker, closes the menu, releases the lease and removes the ready marker.
  Do not inject two overlay instances at once.
- **One-file installer (working example):** `ps5/ttpc_install/` embeds the plugin, the autoload watcher
  (`ps5/ttpc_watch/`, `dist/ttpc_watch.elf`), the overlay host (`host_loader/bin/ttpc_overlay_host.elf`), `rows.json`
  and presets into `dist/ttpc_install.elf`. It writes the files, adds `ttpc_watch.elf?autoload` and
  `ttpc_overlay_host.elf?autoload` to `/data/nexHEN/payloads.ini` (preserving existing lines; host-tested in
  `host_tests/test_installer_ini.cpp`), removes any stale `plugins.ini` autoload line, and starts the watcher and
  overlay host through nexHEN IPC `ACTION_LAUNCH_PAYLOAD` unless their heartbeats are fresh. Build:
  `./scripts/sdk-build.sh make -C ps5/ttpc_watch && ./scripts/sdk-build.sh make -C packages/shellui-mod-menu/host_loader clean all && ./scripts/sdk-build.sh make -C ps5/ttpc_install`;
  send it with `python3 scripts/install.py <ip>` or any payload sender. It needs **nexHEN running** (specifically nexHEN, tested with v1.50 build 240; other HENs are not supported): it aborts
  with a clear error if nexHEN IPC `127.0.0.1:9030` is unreachable. Logs: `/data/ttpc/install.log`, `/data/ttpc/watch.log`,
  `/data/ttpc/overlay.log`, `/data/overlay/overlay.log`.
- **Overlay host as payload:** `ttpc_overlay_host.elf` is safe to start at boot: it retries `SceShellUI` for up to
  20 s and exits immediately if `/system_tmp/ttpc_overlay_ready` is fresh (overlay already active).
- **nexHEN v1.50 quirk:** `plugins.ini` `?autoload` misclassifies a plain payload-SDK ELF plugin as a PS4 module
  (ABI spoof, `ENOEXEC`). The watcher avoids this by calling nexHEN IPC `SET_PLUGIN` when `PPSA14002` starts.

## 4. Reverse-engineering tools (`packages/ps5-mod-kit/tools`)

Python helpers built on `elfimg.py` (ELF segment reader) and capstone: find functions/strings/prologues/xrefs, dump
fields, decode immediates, etc. Point them at your own decrypted eboot; do not commit game binaries or code samples.
See `tools/*.py` docstrings and `docs/GATE1_FINDINGS.md` / `docs/PORT_STATUS.md` for worked examples (how the camera
offsets, hook sites and the camera query helper were located).

## 5. Versioning, pitfalls, and helping out

- **Pin your offsets** to a game version and log a clear `prologue mismatch` abort when they change (as the mod does).
- **Relaunch to unload:** the plugin loader injects one ELF per game process; a new build needs a game relaunch (or a
  fresh process). The overlay payload is injected into SceShellUI and can be unloaded/reloaded via the unload marker.
- **Test on a spare/fresh save first**; keep a crash log and rate-limit every log line (async I/O in the mod is a good
  pattern to copy: ring buffer in the game thread, write from a background thread).
- **Share fixes upstream:** issues/PRs welcome on the GitHub repo; if you build something with these packages, link
  back so others can find them.
- **Keep release notes short:** only list what changed in that version (a few user-facing bullets). Do not repeat
  requirements, install steps, controls, package lists or the feature summary — those live in the README/site;
  link to them instead.
- **Use one version number:** the plugin version, release/tag, docs and source archive all use the same version
  (for example `v1.14`). Do not add a separate docs revision number or a `docs rX.Y` suffix to titles, notes, logs or
  asset names.

*Questions / ideas: open an issue on the [project GitHub repo](https://github.com/nnnextra/true-third-person-camera-bg3-ps5).*
