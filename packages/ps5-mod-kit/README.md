# ps5-mod-kit — generic PS5 in-game plugin infrastructure

Reusable pieces for injected PS5 ELF plugins, extracted from ttpc-ps5.

- `tools/` — PS5 ELF / PS4-style reverse-engineering helper scripts (ELF image reader + capstone xref/pattern/function
  finders, disassembly dumps, xref/field scanners, `jxr/` JPEG-XR decoder used by screenshot tooling). No game data.
- Planned extraction from `ps5/ttpc/main.cpp` and root `scripts/` (not done yet; keep the mod working first):
  hook/trampoline emitter + `kernel_set_vmem_protection` helpers, crash handler, async ring-buffer logger, config
  hot-reload helper, `libScePad` polling + GOT patch (`readState`/`read`) + pad-neutralise helper, and the build/deploy
  scripts (`sdk-build.sh`, `ps5.sh`, `ps5ctl.py`, `load-plugin.sh`).

License: GPL-3.0-or-later.
