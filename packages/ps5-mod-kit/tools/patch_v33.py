p = '/work/ttpc-ps5/ps5/ttpc/main.cpp'
s = open(p).read()

# 1) asm-visible blocking flag + counter
old = "unsigned long long g_toggle_slot_ptr = 0;\nunsigned long long g_toggle_back = 0;\n}\n"
assert s.count(old) == 1
new = """unsigned long long g_toggle_slot_ptr = 0;
unsigned long long g_toggle_back = 0;
/* v0.33: modal R3 menu - while the menu is open (and until menu buttons are released after close)
 * ALL game input events are swallowed at the dispatcher entry 0xf2e430 and camera input values are zeroed
 * in the UpdateCamera input cave, so D-pad / Circle / R3 navigation only drives the TTPC menu. */
volatile unsigned char g_menu_block_asm = 0;
volatile unsigned int g_menu_blocked_events = 0;
}
"""
s = s.replace(old, new, 1)

# 2) toggle cave: swallow all events while menu input is blocked
old = '''    "  test %rsi, %rsi\\n"
    "  je 8f\\n"
    "  movl (%rsi), %eax\\n"
    "  movl %eax, g_toggle_last_id(%rip)\\n"'''
assert s.count(old) == 1
new = '''    "  test %rsi, %rsi\\n"
    "  je 8f\\n"
    "  cmpb $0, g_menu_block_asm(%rip)\\n"
    "  je 7f\\n"
    "  incl g_menu_blocked_events(%rip)\\n"
    "  movl $0x101, %eax\\n"
    "  ret\\n"
    "7:\\n"
    "  movl (%rsi), %eax\\n"
    "  movl %eax, g_toggle_last_id(%rip)\\n"'''
s = s.replace(old, new, 1)

# 3) input cave: zero camera input values (xmm1/xmm2) while menu input is blocked, then return early
old = '''    "ttpc_input_cave:\\n"
    "  vmovss 0x14(%rax), %xmm2\\n"
    "  vmovss 0x18(%rax), %xmm1\\n"
    "  cmpb $0, g_yaw_remap_on(%rip)\\n"'''
assert s.count(old) == 1
new = '''    "ttpc_input_cave:\\n"
    "  vmovss 0x14(%rax), %xmm2\\n"
    "  vmovss 0x18(%rax), %xmm1\\n"
    "  cmpb $0, g_menu_block_asm(%rip)\\n"
    "  je 5f\\n"
    "  vxorps %xmm1, %xmm1, %xmm1\\n"
    "  vxorps %xmm2, %xmm2, %xmm2\\n"
    "  jmp 1f\\n"
    "5:\\n"
    "  cmpb $0, g_yaw_remap_on(%rip)\\n"'''
s = s.replace(old, new, 1)

# 4) menu block state helper + updates
old = '''static void menu_handle_input(void)
{
    const uint32_t b = (uint32_t)g_cur->pad_buttons;
    const double now = now_sec();
    const int r3 = (b & 0x4u) != 0;'''
assert s.count(old) == 1
new = '''static int g_menu_block_hold = 0;
static void menu_update_block(void)
{
    const uint32_t b = (uint32_t)g_cur->pad_buttons;
    if (g_menu_active) g_menu_block_hold = 1;
    else if ((b & (0x4u | 0x10u | 0x20u | 0x40u | 0x80u | 0x2000u)) == 0) g_menu_block_hold = 0;
    g_menu_block_asm = (g_menu_active || g_menu_block_hold) ? 1 : 0;
}

static void menu_handle_input(void)
{
    const uint32_t b = (uint32_t)g_cur->pad_buttons;
    const double now = now_sec();
    const int r3 = (b & 0x4u) != 0;'''
s = s.replace(old, new, 1)
old = '''    if (!g_menu_active) { g_menu_prev_btns = (int)b; return; }'''
assert s.count(old) == 1
s = s.replace(old, '''    if (!g_menu_active) { g_menu_prev_btns = (int)b; menu_update_block(); return; }''', 1)
old = '''    if (changed && g_menu_active && now - g_menu_last_toast_t >= 0.12) {
        g_menu_last_toast_t = now;
        menu_feedback(0);
    }
}'''
assert s.count(old) == 1
s = s.replace(old, '''    if (changed && g_menu_active && now - g_menu_last_toast_t >= 0.12) {
        g_menu_last_toast_t = now;
        menu_feedback(0);
    }
    menu_update_block();
}''', 1)

# 5) our own Square/Triangle hold toggles must not fire while the menu is open
old = '        if (btns & (uint32_t)g_cfg.toggle_button) {'
assert s.count(old) == 1
s = s.replace(old, '        if (!g_menu_active && (btns & (uint32_t)g_cfg.toggle_button)) {', 1)
old = '        if (btns & (uint32_t)g_cfg.flip_button) {'
assert s.count(old) == 1
s = s.replace(old, '        if (!g_menu_active && (btns & (uint32_t)g_cfg.flip_button)) {', 1)

# 6) status: mb= blocked event count
old = '''fmax=%.1f tc=%u tid=%d c0=%u c0p=%d th=%u ta=%u",'''
assert s.count(old) == 1
s = s.replace(old, '''fmax=%.1f tc=%u tid=%d c0=%u c0p=%d th=%u ta=%u mb=%u",''', 1)
old = '''             (unsigned)g_toggle_c0_seen, (int)g_toggle_c0_pressed, (unsigned)g_toggle_skip_hits, (unsigned)g_toggle_arm_hits);'''
assert s.count(old) == 1
s = s.replace(old, '''             (unsigned)g_toggle_c0_seen, (int)g_toggle_c0_pressed, (unsigned)g_toggle_skip_hits, (unsigned)g_toggle_arm_hits,
             (unsigned)g_menu_blocked_events);''', 1)

# 7) version bump
s = s.replace("=== TTPC-PS5 v0.32 start pid=", "=== TTPC-PS5 v0.33 start pid=")
s = s.replace("=== TTPC-PS5 v0.32 installed (waiting for UpdateCamera)", "=== TTPC-PS5 v0.33 installed (waiting for UpdateCamera)")
s = s.replace('send_toast("v0.32 loaded", "hold R3 0.5s for menu");', 'send_toast("v0.33 loaded", "hold R3 0.5s for menu");')
open(p, 'w').write(s)

q = '/work/ttpc-ps5/scripts/rp_ready.py'
t = open(q).read().replace('MARK = "=== TTPC-PS5 v0.32 start"', 'MARK = "=== TTPC-PS5 v0.33 start"')
open(q, 'w').write(t)
print("patched v0.33 ok")
