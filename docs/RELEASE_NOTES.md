# Release notes

## v1.08 (docs r1.10) — current release

Plugin version: `TTPC-PS5 v1.08`.

- Close over-the-shoulder camera, free look, combat camera, presets and in-game settings menu for Baldur's Gate 3 on
  PS5 (`PPSA14002 v01.800.905`).
- **One-payload install:** send `dist/ttpc_install.elf` with your ELF loader (or run `python3 scripts/install.py <ip>`
  from a PC). It writes the plugin, menu layout, presets and overlay, installs and starts the autoload watcher
  (`ttpc_watch.elf`), and injects the overlay. No manual FTP copying or per-launch scripts needed.
- The watcher starts at every console boot (`payloads.ini` `?autoload`) and loads the plugin into `PPSA14002` via
  nexHEN's `SET_PLUGIN` IPC, working around nexHEN v1.50's `plugins.ini` autoload bug for plain ELF plugins.
- Manual install remains available in the README. Player README covers requirements, install, controls, menu,
  troubleshooting and known limitations.
- Reusable packages published separately: shellui-mod-menu, ps5-mod-kit, bg3-ps5-camera.

Install and controls: https://github.com/nnnextra/true-third-person-camera-bg3-ps5#readme
