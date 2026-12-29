p = '/work/ttpc-ps5/ps5/ttpc/main.cpp'
s = open(p).read()

# 1) config.txt parser: immersive_mode (was JSON/preset-only, web UI checkbox ignored it)
old = '            if (key_is(k, klen, "close_view")) s->close_view = b ? 1 : 0;\n'
assert s.count(old) == 1
s = s.replace(old, old + '            else if (key_is(k, klen, "immersive_mode")) s->immersive_mode = b ? 1 : 0;\n', 1)
old = '    fprintf(f, "close_view=%d\\n", g_cur->close_view ? 1 : 0);\n'
assert s.count(old) == 1
s = s.replace(old, old + '    fprintf(f, "immersive_mode=%d\\n", g_cfg.immersive_mode);\n', 1)

# 2) SlotState: native selector flag (inputController+0x20 = game cursor / selector mode)
old = '    int selector_mode, selector_reliable;\n'
assert s.count(old) == 1
s = s.replace(old, old + '    int native_selector; /* v0.30: inputController+0x20 (game cursor / selector mode active) */\n', 1)
old = '#define g_selector_reliable (g_cur->selector_reliable)\n'
assert s.count(old) == 1
s = s.replace(old, old + '#define g_native_selector (g_cur->native_selector)\n', 1)
s = s.replace('#define g_native_selector (g_cur->native_selector)\n', '#define g_native_selector (g_cur->native_selector)\nstatic int g_pitch_passthrough = 0; /* v0.30: cursor/selector mode -> leave pitch to vanilla */\n', 1)

# 3) update_action_mode: record selector_bool
old = '''        g_prev_exploration_selector_mode = 0; g_exploration_selector_pitch_init = 0;
        g_selector_mode = 0; g_selector_reliable = 0;
        return;
    }
    const int raw_combat = (flags & 1u) != 0;'''
assert s.count(old) == 1
s = s.replace(old, '''        g_prev_exploration_selector_mode = 0; g_exploration_selector_pitch_init = 0;
        g_selector_mode = 0; g_selector_reliable = 0;
        g_native_selector = 0;
        return;
    }
    g_native_selector = 0;
    const int raw_combat = (flags & 1u) != 0;''', 1)
old = '''        const int selector_bool = (rdu32(ic + 0x20) & 0xFF) != 0;
        if (selector_bool) action = 1;'''
assert s.count(old) == 1
s = s.replace(old, '''        const int selector_bool = (rdu32(ic + 0x20) & 0xFF) != 0;
        g_native_selector = selector_bool;
        if (selector_bool) action = 1;''', 1)

# 4) pre_update: cursor mode -> suspend close view framing (vanilla far cursor camera), restore on exit
old = '''    /* close-view framing active? (upstream ShouldApplyCloseViewFraming) */
    const int want_view = g_active && should_apply_close_view_framing(flags);
    if (want_view != g_view_applied) {'''
assert s.count(old) == 1
new = '''    /* v0.30: native cursor/selector mode (L3 toggle-input-mode in exploration, inputController+0x20) is
     * incompatible with our selector close framing on PS5: forcing desiredZoom 5.0 + pitch 40 + close FOV/offsets
     * on the native cursor camera put the camera inside the character / geometry (black screen). Mirror vanilla
     * cursor mode instead: suspend close-view framing (default defs, far_zoom, vanilla pitch, native root) until
     * the cursor mode exits, then resume close view. */
    const int cursor_selector_mode = g_active && g_native_selector && !raw_combat_or_tb(flags);
    g_pitch_passthrough = cursor_selector_mode;
    /* close-view framing active? (upstream ShouldApplyCloseViewFraming) */
    const int want_view = g_active && should_apply_close_view_framing(flags) && !cursor_selector_mode;
    if (want_view != g_view_applied) {'''
s = s.replace(old, new, 1)
old = '''            tlog("close-view framing RESUMED (flags=%#x)", flags);
        } else {
            restore_baselines(singleton);'''
assert s.count(old) == 1
new = '''            tlog("close-view framing RESUMED (flags=%#x)", flags);
        } else if (cursor_selector_mode) {
            restore_baselines(singleton);
            if (cam_ok) {
                wrf(cam + CAM_DESIRED_ZOOM, g_cfg.far_zoom);
                wrf(cam + CAM_CURRENT_ZOOM, g_cfg.far_zoom);
            }
            g_pitch_valid = 0;
            g_pitch_has_target = 0;
            tlog("close-view framing SUSPENDED (cursor/selector mode, flags=%#x)", flags);
        } else {
            restore_baselines(singleton);'''
s = s.replace(old, new, 1)

# 5) selector zoom/pitch block: skip while cursor mode (we want vanilla far cursor camera)
old = '''    g_selector_mode = 0; g_selector_reliable = 0;
    if (cam_ok && g_active && !is_combat_tb_tactical(flags)) {'''
assert s.count(old) == 1
s = s.replace(old, '''    g_selector_mode = 0; g_selector_reliable = 0;
    if (cam_ok && g_active && !is_combat_tb_tactical(flags) && !cursor_selector_mode) {''', 1)

# 6) pitch passthrough in pitch_control
old = '''static float pitch_control(void *camv, float vanilla)
{
    const uint64_t cam = (uint64_t)camv;
    const uint32_t flags = rdu32(cam + CAM_FLAGS);
    if (is_vanilla_far_active()) {'''
assert s.count(old) == 1
s = s.replace(old, '''static float pitch_control(void *camv, float vanilla)
{
    const uint64_t cam = (uint64_t)camv;
    const uint32_t flags = rdu32(cam + CAM_FLAGS);
    if (g_pitch_passthrough) { g_pitch_valid = 0; g_pitch_has_target = 0; return vanilla; }
    if (is_vanilla_far_active()) {''', 1)

# 7) post_update anchor/floor block only while close-view framing is actually applied
old = '''            const int close_view_mode = g_active && !g_action_suspend && !is_combat_tb_tactical(fl_a);
            const int allow_floor_clip = close_view_mode || g_selector_active;'''
assert s.count(old) == 1
s = s.replace(old, '''            const int close_view_mode = g_active && !g_action_suspend && !is_combat_tb_tactical(fl_a);
            const int allow_floor_clip = close_view_mode || (g_selector_active && g_view_applied);''', 1)
old = '''            const int anchor_action_mode = g_selector_active;'''
assert s.count(old) == 1
s = s.replace(old, '''            const int anchor_action_mode = g_selector_active && g_view_applied;''', 1)

# 8) status line: add the missing fmax argument (v0.27+ fields were shifted by one vararg slot)
old = '''             (double)g_fps, (double)g_fps_ms, (unsigned)g_toggle_calls, (int)g_toggle_last_id,'''
assert s.count(old) == 1
s = s.replace(old, '''             (double)g_fps, (double)g_fps_ms, (double)g_fps_max_ms, (unsigned)g_toggle_calls, (int)g_toggle_last_id,''', 1)

# 9) toast text formatting: omit " - " when no subtitle; menu feedback = full menu on open + one-liners on change
old = '''        ttpc_knotify_t req;
        memset(&req, 0, sizeof(req));
        snprintf(req.message, sizeof(req.message), "TTPC %s - %s", body, sub ? sub : "");
        int krc = sceKernelSendNotificationRequest(0, &req, sizeof(req), 0);'''
assert s.count(old) == 1
new = '''        ttpc_knotify_t req;
        memset(&req, 0, sizeof(req));
        if (sub && sub[0]) snprintf(req.message, sizeof(req.message), "TTPC %s - %s", body, sub);
        else snprintf(req.message, sizeof(req.message), "TTPC %s", body);
        int krc = sceKernelSendNotificationRequest(0, &req, sizeof(req), 0);'''
s = s.replace(old, new, 1)

old = '''static void menu_feedback(const char *prefix)
{
    char val[48]; menu_value_str(g_menu_sel, val, sizeof(val));
    char body[96], sub[96];
    snprintf(body, sizeof(body), "%s: %s", prefix ? prefix : g_menu_names2[g_menu_sel], val);
    snprintf(sub, sizeof(sub), "TTPC menu %d/%d  D-pad: select/adjust  Circle: close", g_menu_sel + 1, TTPC_MENU_ITEMS);
    send_toast(body, sub);
}
'''
assert s.count(old) == 1
new = '''/* v0.30: PS5 shows kernel notifications as stacked "Debug:" boxes at the top-left (readable in-game on TV).
 * Menu open = one multi-line notification with the whole 18-item list (selected row marked ">"); every
 * selection/adjust = one short one-line notification (newest appears at the top of the stack). */
static void menu_feedback_open(void)
{
    char buf[1024];
    int off = snprintf(buf, sizeof(buf), "menu %d/%d  D-pad: select/adjust, Circle: close", g_menu_sel + 1, TTPC_MENU_ITEMS);
    for (int i = 0; i < TTPC_MENU_ITEMS && off > 0 && off < (int)sizeof(buf) - 56; ++i) {
        char v2[48]; menu_value_str(i, v2, sizeof(v2));
        off += snprintf(buf + off, sizeof(buf) - (size_t)off, "\\n%s %2d. %s = %s", i == g_menu_sel ? ">" : " ", i + 1, g_menu_names2[i], v2);
    }
    send_toast(buf, 0);
}

static void menu_feedback(const char *prefix)
{
    char val[48]; menu_value_str(g_menu_sel, val, sizeof(val));
    char body[96];
    if (prefix) snprintf(body, sizeof(body), "%s: %d/%d", prefix, g_menu_sel + 1, TTPC_MENU_ITEMS);
    else snprintf(body, sizeof(body), "%d/%d %s = %s", g_menu_sel + 1, TTPC_MENU_ITEMS, g_menu_names2[g_menu_sel], val);
    send_toast(body, 0);
}
'''
s = s.replace(old, new, 1)
old = '                menu_feedback("Menu open");'
assert s.count(old) == 1
s = s.replace(old, '                menu_feedback_open();', 1)
s = s.replace('send_toast("Menu closed", "TTPC settings saved")', 'send_toast("Menu closed", 0)')

# 10) version bump
s = s.replace("=== TTPC-PS5 v0.29 start pid=", "=== TTPC-PS5 v0.30 start pid=")
s = s.replace("=== TTPC-PS5 v0.29 installed (waiting for UpdateCamera)", "=== TTPC-PS5 v0.30 installed (waiting for UpdateCamera)")
s = s.replace('send_toast("v0.29 loaded", "hold R3 0.5s for menu");', 'send_toast("v0.30 loaded", "hold R3 0.5s for menu");')
open(p, 'w').write(s)

q = '/work/ttpc-ps5/scripts/rp_ready.py'
t = open(q).read().replace('MARK = "=== TTPC-PS5 v0.29 start"', 'MARK = "=== TTPC-PS5 v0.30 start"')
open(q, 'w').write(t)
print("patched v0.30 ok")
