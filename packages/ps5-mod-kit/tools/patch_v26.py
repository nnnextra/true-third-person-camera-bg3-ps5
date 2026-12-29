p = '/work/ttpc-ps5/ps5/ttpc/main.cpp'
s = open(p).read()

# 1) menu mirror globals
old = "static volatile int g_fps_csv_dirty = 0;\n"
assert s.count(old) == 1
s = s.replace(old, old + "static char g_menu_mirror_buf[2048];\nstatic volatile int g_menu_mirror_lock = 0;\nstatic volatile int g_menu_mirror_dirty = 0;\n", 1)

# 2) async thread: write menu.txt when dirty
old = '''            if (n > 0 && fd >= 0) { ssize_t w = write(fd, cbuf, (size_t)n); (void)w; }
        }
    }
    return 0;
}'''
assert s.count(old) == 1
new = '''            if (n > 0 && fd >= 0) { ssize_t w = write(fd, cbuf, (size_t)n); (void)w; }
        }
        if (g_menu_mirror_dirty) {
            char msnap[2048];
            spin_lock(&g_menu_mirror_lock);
            memcpy(msnap, g_menu_mirror_buf, sizeof(msnap));
            g_menu_mirror_dirty = 0;
            spin_unlock(&g_menu_mirror_lock);
            int mfd = open("/data/ttpc/menu.txt", O_WRONLY | O_CREAT | O_TRUNC, 0666);
            if (mfd >= 0) { ssize_t w = write(mfd, msnap, strlen(msnap)); (void)w; close(mfd); }
        }
    }
    return 0;
}'''
s = s.replace(old, new, 1)

# 3) fps.txt write gated by fps_overlay
old = '''            (void)fl;
            spin_lock(&g_fps_txt_lock);
            memcpy(g_fps_txt_buf, fb, sizeof(fb) < sizeof(g_fps_txt_buf) ? sizeof(fb) : sizeof(g_fps_txt_buf));
            g_fps_txt_buf[sizeof(g_fps_txt_buf) - 1] = 0;
            g_fps_txt_dirty = 1;
            spin_unlock(&g_fps_txt_lock);'''
assert s.count(old) == 1
new = '''            if (g_cfg.fps_overlay) {
                (void)fl;
                spin_lock(&g_fps_txt_lock);
                memcpy(g_fps_txt_buf, fb, sizeof(fb) < sizeof(g_fps_txt_buf) ? sizeof(fb) : sizeof(g_fps_txt_buf));
                g_fps_txt_buf[sizeof(g_fps_txt_buf) - 1] = 0;
                g_fps_txt_dirty = 1;
                spin_unlock(&g_fps_txt_lock);
            }'''
s = s.replace(old, new, 1)

# 4) remove periodic FPS kernel toast (PS5 system notifications do not show in-game, confirmed by user test:
#    menu opened/navigated in the log while nothing appeared on screen)
old = '''            if (g_cfg.fps_overlay && g_fps > 1.f && now - g_fps_last_toast >= 2.0 && !g_menu_active) {
                g_fps_last_toast = now;
                char b[64], sub[64];
                snprintf(b, sizeof(b), "TTPC FPS %.0f  (%.1f ms)", (double)g_fps, (double)g_fps_ms);
                snprintf(sub, sizeof(sub), "UpdateCamera %.0f/s max %.1f ms", (double)g_fps, (double)g_fps_max_ms);
                send_toast(b, sub);
            }
'''
assert s.count(old) == 1
s = s.replace(old, "            /* v0.26: no periodic kernel toasts - they never display in-game on PS5 (v0.25 test);\n             * the FPS readout lives in /data/ttpc/fps.txt -> web panel http://127.0.0.1:8791 */\n", 1)

# 5) menu item 17 label/value
old = '        case 17: snprintf(out, cap, "%s", g_cfg.fps_overlay ? "ON (2s toast)" : "OFF"); break;'
assert s.count(old) == 1
s = s.replace(old, '        case 17: snprintf(out, cap, "%s", g_cfg.fps_overlay ? "ON" : "OFF"); break;', 1)
old = '''    "Invert pitch", "Horiz flip", "Pitch center", "Pitch far", "Pitch sensitivity",
    "Yaw sensitivity", "Preset", "FPS overlay"
};'''
assert s.count(old) == 1
s = s.replace(old, '''    "Invert pitch", "Horiz flip", "Pitch center", "Pitch far", "Pitch sensitivity",
    "Yaw sensitivity", "Preset", "FPS panel"
};''', 1)

# 6) menu_mirror_update() after menu_value_str()
anchor = "\nstatic void menu_clamp(float *v, float lo, float hi) { if (*v < lo) *v = lo; if (*v > hi) *v = hi; }\n"
assert s.count(anchor) == 1
mirror = r'''
/* v0.26: mirror the controller menu to /data/ttpc/menu.txt (written by the async I/O thread) so the web panel
 * at http://127.0.0.1:8791 shows the live menu selection/values (PS5 system notifications never show in-game). */
static void menu_mirror_update(void)
{
    char buf[2048];
    int off = 0;
    char val[48];
    menu_value_str(g_menu_sel, val, sizeof(val));
    off += snprintf(buf + off, sizeof(buf) - (size_t)off, "active=%d\nsel=%d\ncount=%d\nitem=%s\nvalue=%s\nitems=",
                    g_menu_active, g_menu_sel, TTPC_MENU_ITEMS, g_menu_names2[g_menu_sel], val);
    for (int i = 0; i < TTPC_MENU_ITEMS && off < (int)sizeof(buf) - 80; ++i) {
        char v2[48];
        menu_value_str(i, v2, sizeof(v2));
        off += snprintf(buf + off, sizeof(buf) - (size_t)off, "%s%s=%s", i ? "|" : "", g_menu_names2[i], v2);
    }
    if (off < 0) off = 0;
    if (off > (int)sizeof(buf) - 2) off = (int)sizeof(buf) - 2;
    buf[off++] = '\n';
    buf[off] = 0;
    spin_lock(&g_menu_mirror_lock);
    memcpy(g_menu_mirror_buf, buf, (size_t)off + 1);
    g_menu_mirror_dirty = 1;
    spin_unlock(&g_menu_mirror_lock);
}
'''
s = s.replace(anchor, mirror + anchor, 1)

# 7) call mirror on open/close/change
old = '''            } else {
                save_config_file();
                send_toast("Menu closed", "TTPC settings saved");
            }
        }
    } else g_menu_r3_state = 0;'''
assert s.count(old) == 1
new = '''            } else {
                save_config_file();
                send_toast("Menu closed", "TTPC settings saved");
            }
            menu_mirror_update();
        }
    } else g_menu_r3_state = 0;'''
s = s.replace(old, new, 1)

old = '''    if (pressed & 0x2000u) { g_menu_active = 0; save_config_file(); changed = 0; send_toast("Menu closed", "TTPC settings saved"); }
    if (changed && g_menu_active && now - g_menu_last_toast_t >= 0.12) {'''
assert s.count(old) == 1
new = '''    if (pressed & 0x2000u) { g_menu_active = 0; save_config_file(); changed = 0; send_toast("Menu closed", "TTPC settings saved"); menu_mirror_update(); }
    if (changed && g_menu_active) menu_mirror_update();
    if (changed && g_menu_active && now - g_menu_last_toast_t >= 0.12) {'''
s = s.replace(old, new, 1)

# 8) version bump
s = s.replace("=== TTPC-PS5 v0.25 start pid=", "=== TTPC-PS5 v0.26 start pid=")
s = s.replace("=== TTPC-PS5 v0.25 installed (waiting for UpdateCamera)", "=== TTPC-PS5 v0.26 installed (waiting for UpdateCamera)")
open(p, 'w').write(s)

q = '/work/ttpc-ps5/scripts/rp_ready.py'
t = open(q).read().replace('MARK = "=== TTPC-PS5 v0.25 start"', 'MARK = "=== TTPC-PS5 v0.26 start"')
open(q, 'w').write(t)
print("patched v0.26 ok")
