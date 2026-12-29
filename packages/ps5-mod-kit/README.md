# ps5-mod-kit — generic PS5 in-game plugin infrastructure

Reusable pieces for injected PS5 ELF plugins, extracted from ttpc-ps5. GPL-3.0-or-later.

- `include/ps5kit_mem.h` — inline memory read/write helpers (`rd64`, `wr64`, `rdf`, `wrf`, `rdu32`, `rdvec3`, `wrvec3`,
  `valid_entity_handle`, ...).
- `include/ps5kit_hook.h` — hook/trampoline code emission helpers (`ps5kit_emit_abs_jmp`: mov rax, imm64; jmp rax,
  plus `ps5kit_w32/64`). Pair with `kernel_get/set_vmem_protection` (see `docs/RUNBOOK.md`) to make the target page RWX,
  copy the overwritten prologue into a trampoline buffer, append the jump back, then patch the entry with a jump to
  the wrapper + NOP padding.
- `tools/` — PS5 ELF / reverse-engineering helper scripts (ELF image reader + capstone xref/pattern/function finders,
  disassembly dumps, field scanners, `jxr/` decoder used by screenshot tooling). No game data.
- Still in the mod tree (next extraction pass): async ring-buffer logger, crash handler, `libScePad` poll + GOT patch +
  pad-neutralise helper, config hot-reload helpers, and the deploy scripts (`scripts/sdk-build.sh`, `ps5.sh`,
  `ps5ctl.py`, `load-plugin.sh`).
