# Release notes

## v1.10 — documentation update

Plugin binary unchanged (reports `TTPC-PS5 v1.08`).

- Player-first README: what it does, requirements, install, controls, in-game menu, troubleshooting and known limitations.
- Reusable packages published separately: shellui-mod-menu, ps5-mod-kit, bg3-ps5-camera.

## v1.09 — developer resources

Plugin binary unchanged (reports `TTPC-PS5 v1.08`).

- `docs/DEVELOPER_GUIDE.md` and two small examples: a buildable camera-logging plugin and a minimal menu layout.

## v1.08 — package cleanup

- Extracted shared helpers and the BG3 camera module (`bg3-ps5-camera`) into reusable packages. No behaviour change.

## v1.07 — renamed to ttpс-ps5

- Renamed files and folders to `ttpc` (`ttpc.elf`, `/data/ttpc`, overlay files).
- Existing `/data/ttc` config, settings and presets are migrated automatically on first start.
