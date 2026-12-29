// ps5-mod-kit: hook/trampoline code-emission helpers (GPL-3.0-or-later).
// Usage: copy the overwritten prologue bytes into a trampoline buffer, append ps5kit_emit_abs_jmp(tramp + n, entry + n),
// then overwrite `entry` with ps5kit_emit_abs_jmp(patch, (uint64_t)&wrapper) + NOP padding (needs the page RWX via
// kernel_set_vmem_protection; see docs/RUNBOOK.md).
#pragma once
#include <stdint.h>
#include <string.h>

static inline void ps5kit_w32(unsigned char *p, uint32_t v) { memcpy(p, &v, 4); }
static inline void ps5kit_w64(unsigned char *p, uint64_t v) { memcpy(p, &v, 8); }
/* 12-byte absolute jump: mov rax, imm64 ; jmp rax  (caller pads the rest of the overwritten prologue with NOPs) */
static inline void ps5kit_emit_abs_jmp(unsigned char *p, uint64_t target)
{
    p[0] = 0x48; p[1] = 0xB8; ps5kit_w64(p + 2, target); p[10] = 0xFF; p[11] = 0xE0;
}
