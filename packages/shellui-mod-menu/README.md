# shellui-mod-menu — in-game overlay settings menu for PS5 (no Script Extender)

Generic ShellUI overlay menu extracted from ttpc-ps5. It draws an MCM-style settings panel over the running game
via a payload injected into SceShellUI, reads/writes a JSON settings file, and captures the controller while open
through the file-based lease protocol.

- `overlay/` — payload source (`main.cpp`, `pui_overlay.*`, `overlay_model.*`), `rows.json` schema example,
  host test (`make host-test`). This is the menu itself; change `rows.json` to define your tabs/rows.
- `host_loader/` — ps5-new-overlay-derived ELF loader (GPL-3.0) that injects the embedded payload into SceShellUI
  (bootstrap Mono/libScePad resolution, `CheckRunningOnMainThread` patch).
- **Lease protocol (plugin side)**: while open the overlay creates `/data/ttpc/overlay_capture.txt` and waits for
  `/data/ttpc/overlay_capture_ack.txt`; the game plugin polls the request, neutralises the game's pad reads and writes
  the ack. The overlay heartbeats `/system_tmp/ttpc_overlay_ready` (~400 ms); the plugin treats the marker as alive only
  if its mtime is fresh and drops stale leases. Write `/system_tmp/ttpc_overlay_unload` to ask the overlay to exit
  cleanly (it consumes the marker, closes the model and releases the lease).

Build: see `scripts/overlay-build.sh` and the `Makefile` in `host_loader/` at the repo root (`scripts/`).
License: GPL-3.0-or-later (host loader derives from ps5-new-overlay by smoxa / John Tornblom, GPL-3.0).
