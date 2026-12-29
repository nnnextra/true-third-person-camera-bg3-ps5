# Release notes

## v1.11 (docs r1.13) — current release

Plugin version: `TTPC-PS5 v1.11`.

- **New far-view zoom controls:** tap **R3** in far view to toggle zoom mode, then use **right stick up/down** to zoom; tap R3 again to return to free look. **L3 + L2/R2** still works and no longer opens the cursor mode or the Manage Party / Shortcut menus while held. A quick L3 tap still opens the game cursor, and both zoom methods work with **Use Vanilla Camera in Far View**.
- **Far view → close view transition:** zoom, pitch and the horizontal/vertical shoulder framing offsets all ease in
  together, so the camera glides from the centered far view into the over-the-shoulder close view without snapping
  sideways. Close-view → far-view remains the native smooth zoom-out.
- **Free look in far view:** the right stick tilts the camera up/down in far view, including with **Use Vanilla Camera
  in Far View** enabled. That option still uses the stock far-camera framing and zoom, and returns to the stock pitch
  when you switch back to far view.
- Close over-the-shoulder camera, free look, combat camera, presets and in-game settings menu for Baldur's Gate 3 on
  PS5 (`PPSA14002 v01.800.905`).
- **Requirements:** a jailbroken PS5 with **nexHEN running** — specifically nexHEN, tested with **v1.50 build 240**;
  other HENs are not supported — plus a payload sender (Payload Manager, elfldr or `install.py`). ElNino + Payload
  Manager alone is not enough; autoload/start nexHEN first. The installer stops with a clear error if nexHEN is not
  running.
- **One-payload install:** download `ttpc_install.elf` (also attached to this release) and send it with your ELF
  loader, or run `python3 scripts/install.py <ip>` from a PC. It writes the plugin, menu layout, presets and overlay,
  installs and starts the autoload watcher (`ttpc_watch.elf`) and the overlay host (`ttpc_overlay_host.elf`), and
  injects the menu. No manual FTP copying or per-launch scripts needed.
- Both helpers are registered in `/data/nexHEN/payloads.ini` (`?autoload`) and start at every console boot: the
  watcher loads the plugin into `PPSA14002` via nexHEN's `SET_PLUGIN` IPC (working around nexHEN v1.50's `plugins.ini`
  autoload bug for plain ELF plugins), and the overlay host retries until `SceShellUI` is ready and injects the menu
  unless it is already running. **Nothing needs to be re-run after a reboot.**
- Manual install remains available in the README, including a short guide for using the mod with another HEN (manual
  injection only; the one-payload installer and autoload require nexHEN). Player README covers requirements, install,
  controls, menu, troubleshooting and known limitations.
- Reusable packages published separately: shellui-mod-menu, ps5-mod-kit, bg3-ps5-camera.

Install and controls: https://github.com/nnnextra/true-third-person-camera-bg3-ps5#readme
