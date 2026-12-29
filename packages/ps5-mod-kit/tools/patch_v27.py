p = '/work/ttpc-ps5/ps5/ttpc/main.cpp'
s = open(p).read()

# 1) cave globals
old = "unsigned long long g_cave_back = 0;\n}\nextern \"C\" void ttpc_input_cave(void);"
assert s.count(old) == 1
new = """unsigned long long g_cave_back = 0;
/* v0.27: upstream HandleToggleInputMode skip-toggle parity. Armed in the camera-input cave when a native
 * ZoomIn/ZoomOut event arrives with L3 held and raw value > 0.65 while we own zoom/pitch (L3+triggers = zoom);
 * the following ToggleInputMode (action 0xC0) event is consumed once at the input dispatcher entry (0xf2e430). */
volatile unsigned char g_cave_l3_down = 0;
volatile unsigned char g_skip_toggle_on = 0;
volatile unsigned int g_toggle_arm_hits = 0;
volatile unsigned int g_toggle_skip_hits = 0;
volatile unsigned int g_toggle_c0_seen = 0;
volatile int g_toggle_c0_pressed = -1;
volatile unsigned int g_toggle_calls = 0;
volatile int g_toggle_last_id = -1;
unsigned long long g_toggle_slot_ptr = 0;
unsigned long long g_toggle_back = 0;
}
extern "C" void ttpc_input_cave(void);
extern "C" void ttpc_toggle_cave(void);"""
s = s.replace(old, new, 1)

# 2) arm skip flag in the zero-zoom branch of the input cave
old = '''    "  incl g_cave_zoomzero_hits(%rip)\\n"
    "  vmovss %xmm1, g_cave_zoom_vin(%rip)\\n"
    "  vxorps %xmm1, %xmm1, %xmm1\\n"'''
assert s.count(old) == 1
new = '''    "  incl g_cave_zoomzero_hits(%rip)\\n"
    "  vmovss %xmm1, g_cave_zoom_vin(%rip)\\n"
    "  cmpb $0, g_cave_l3_down(%rip)\\n"
    "  je 4f\\n"
    "  vmovss g_yaw_floor(%rip), %xmm0\\n"
    "  vucomiss %xmm0, %xmm1\\n"
    "  jbe 4f\\n"
    "  movb $1, g_skip_toggle_on(%rip)\\n"
    "  incl g_toggle_arm_hits(%rip)\\n"
    "4:\\n"
    "  vxorps %xmm1, %xmm1, %xmm1\\n"'''
s = s.replace(old, new, 1)

# 3) toggle dispatcher entry cave (insert after ttpc_input_cave asm block)
anchor = '''    "  movzbl 0x1c(%rax), %eax\\n"
    "  jmp *g_cave_back(%rip)\\n"
    ".previous\\n"
);
'''
assert s.count(anchor) == 1
cave = r'''
/* v0.27: entry hook for 0xf2e430 (input event dispatcher): replays the 14-byte prologue
 * (push rbp; mov rbp,rsp; push r14; push rbx; mov rax,[0x8a6e668]) then jumps back to 0xf2e43e.
 * While skip flag is armed, swallow the next ToggleInputMode (0xC0) event by returning 1 ("handled"). */
__asm__(
    ".text\n"
    ".globl ttpc_toggle_cave\n"
    ".type ttpc_toggle_cave,@function\n"
    "ttpc_toggle_cave:\n"
    "  test %rsi, %rsi\n"
    "  je 8f\n"
    "  movl (%rsi), %eax\n"
    "  movl %eax, g_toggle_last_id(%rip)\n"
    "  incl g_toggle_calls(%rip)\n"
    "  cmpl $0xC0, %eax\n"
    "  jne 8f\n"
    "  movzbl 0x1c(%rsi), %eax\n"
    "  movl %eax, g_toggle_c0_pressed(%rip)\n"
    "  incl g_toggle_c0_seen(%rip)\n"
    "  cmpb $0, g_skip_toggle_on(%rip)\n"
    "  je 8f\n"
    "  movb $0, g_skip_toggle_on(%rip)\n"
    "  incl g_toggle_skip_hits(%rip)\n"
    "  movl $1, %eax\n"
    "  ret\n"
    "8:\n"
    "  push %rbp\n"
    "  mov %rsp, %rbp\n"
    "  push %r14\n"
    "  push %rbx\n"
    "  mov g_toggle_slot_ptr(%rip), %rax\n"
    "  mov (%rax), %rax\n"
    "  jmp *g_toggle_back(%rip)\n"
    ".previous\n"
);
'''
s = s.replace(anchor, anchor + cave, 1)

# 4) pre_update: publish L3 state for the cave
old = "    g_zero_zoom_on = (g_cur->close_view || ttpc::IsPitchUnlockedForMode(flags, g_cfg.immersive_mode != 0, g_cfg.pitch_unlock != 0)) ? 1 : 0;\n"
assert s.count(old) == 1
s = s.replace(old, old + "    g_cave_l3_down = (g_pad_buttons & 0x2) ? 1 : 0;\n", 1)

# 5) status line fields
old = '''z64=%.2f z68=%.2f fps=%.1f ms=%.2f fmax=%.1f",'''
assert s.count(old) == 1
s = s.replace(old, '''z64=%.2f z68=%.2f fps=%.1f ms=%.2f fmax=%.1f tc=%u tid=%d c0=%u c0p=%d th=%u ta=%u",''', 1)
old = '''             (double)g_fps, (double)g_fps_ms);'''
assert s.count(old) == 1
s = s.replace(old, '''             (double)g_fps, (double)g_fps_ms, (unsigned)g_toggle_calls, (int)g_toggle_last_id,
             (unsigned)g_toggle_c0_seen, (int)g_toggle_c0_pressed, (unsigned)g_toggle_skip_hits, (unsigned)g_toggle_arm_hits);''', 1)

# 6) install hook 3 after the camera input remap hook
anchor = '''            tlog("camera input remap hook: site=%#llx cave=%#llx back=%#llx prot %d->7", (unsigned long long)site,
                 (unsigned long long)cave, (unsigned long long)g_cave_back, pr0);
        }
    }
'''
assert s.count(anchor) == 1
hook = r'''
    /* ---- hook 3: input event dispatcher entry 0xf2e430 (upstream HandleToggleInputMode skip-toggle parity) ---- */
    {
        uint64_t entry = g_base + 0xF2E430ULL;
        uint64_t page = entry & ~0xFFFULL;
        int pr0 = kernel_get_vmem_protection(pid, (intptr_t)page, 0x1000);
        if (pr0 != 7) kernel_set_vmem_protection(pid, (intptr_t)page, 0x1000, 7);
        static const unsigned char expect[14] = {0x55,0x48,0x89,0xe5,0x41,0x56,0x53,0x48,0x8b,0x05,0x2a,0x02,0xb4,0x07};
        unsigned char orig[14];
        memcpy(orig, (const void *)entry, 14);
        if (memcmp(orig, expect, 14) != 0) {
            tlog("toggle-input-mode hook site mismatch at %#llx - skip", (unsigned long long)entry);
        } else {
            g_toggle_back = entry + 14;
            g_toggle_slot_ptr = g_base + 0x8A6E668ULL;
            unsigned char patch[14] = {0xff, 0x25, 0x00, 0x00, 0x00, 0x00, 0, 0, 0, 0, 0, 0, 0, 0};
            uint64_t cave = (uint64_t)&ttpc_toggle_cave;
            memcpy(patch + 6, &cave, 8);
            memcpy((void *)entry, patch, 14);
            __builtin___clear_cache((char *)entry, (char *)entry + 14);
            tlog("toggle-input-mode hook: entry=%#llx cave=%#llx back=%#llx slot=%#llx prot %d->7", (unsigned long long)entry,
                 (unsigned long long)cave, (unsigned long long)g_toggle_back, (unsigned long long)g_toggle_slot_ptr, pr0);
        }
    }
'''
s = s.replace(anchor, anchor + hook, 1)

# 7) version bump
s = s.replace("=== TTPC-PS5 v0.26 start pid=", "=== TTPC-PS5 v0.27 start pid=")
s = s.replace("=== TTPC-PS5 v0.26 installed (waiting for UpdateCamera)", "=== TTPC-PS5 v0.27 installed (waiting for UpdateCamera)")
open(p, 'w').write(s)

q = '/work/ttpc-ps5/scripts/rp_ready.py'
t = open(q).read().replace('MARK = "=== TTPC-PS5 v0.26 start"', 'MARK = "=== TTPC-PS5 v0.27 start"')
open(q, 'w').write(t)
print("patched v0.27 ok")
