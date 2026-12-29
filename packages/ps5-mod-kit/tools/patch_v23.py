import sys
p = '/work/ttpc-ps5/ps5/ttpc/main.cpp'
s = open(p).read()

# A) settings field/default/parse/save
old = "    int fps_overlay;               /* 1: send periodic FPS toasts (v0.22 debug/overlay aid) */"
assert s.count(old) == 1
s = s.replace(old, old + "\n    int frame_log;                 /* 1: write per-frame pacing CSV /data/ttpc/frames.csv */", 1)
old = "    s->fps_overlay = 0;"
assert s.count(old) == 1
s = s.replace(old, old + "\n    s->frame_log = 0;", 1)
old = '''            else if (key_is(k, klen, "fps_overlay")) s->fps_overlay = b ? 1 : 0;'''
assert s.count(old) == 1
s = s.replace(old, old + '''
            else if (key_is(k, klen, "frame_log")) s->frame_log = b ? 1 : 0;''', 1)
old = '''    fprintf(f, "fps_overlay=%d\\n", g_cfg.fps_overlay);'''
assert s.count(old) == 1
s = s.replace(old, old + '\n    fprintf(f, "frame_log=%d\\n", g_cfg.frame_log);', 1)

# B) vars block
old_vars = '''/* v0.22: FPS measurement (UpdateCamera call rate = rendered frame rate) + optional FPS toast overlay */
static double g_fps_t0 = 0.0;
static int g_fps_frames = 0;
static float g_fps = 0.f;
static float g_fps_ms = 0.f;
static double g_fps_last_toast = 0.0;
static int g_menu_active = 0;
'''
assert s.count(old_vars) == 1, s.count(old_vars)
new_vars = '''/* v0.22/v0.23: frame pacing telemetry (FPS = UpdateCamera call rate, one call per rendered frame).
 * Per 1 s window: frame-time histogram + max, and our own wrapper cost (pre / vanilla UpdateCamera / post).
 * Writes /data/ttpc/fps.txt (live readout for the local web UI) and optional per-frame CSV /data/ttpc/frames.csv. */
static double g_fps_t0 = 0.0;
static int g_fps_frames = 0;
static float g_fps = 0.f;
static float g_fps_ms = 0.f;
static float g_fps_max_ms = 0.f;
static unsigned g_fps_hist[5] = {0, 0, 0, 0, 0}; /* <14, <19, <25, <34, >=34 ms */
static double g_fps_last_toast = 0.0;
static double g_frame_last_t = 0.0;
static float g_frame_dt_ms = 0.f;
static float g_wrap_pre_us = 0.f, g_wrap_upd_us = 0.f, g_wrap_post_us = 0.f;
static float g_wrap_pre_avg = 0.f, g_wrap_upd_avg = 0.f, g_wrap_post_avg = 0.f;
static int g_wrap_hist_n = 0;
static float g_wrap_pre_acc = 0.f, g_wrap_upd_acc = 0.f, g_wrap_post_acc = 0.f;
static int g_fps_csv_fd = -1;
static int g_fps_csv_enabled = -1;
static char g_fps_csv_buf[3072];
static int g_fps_csv_len = 0;
static int g_menu_active = 0;
static double monotonic_us(void);
'''
s = s.replace(old_vars, new_vars, 1)

# C) replace fps_measure function
fn_start = s.find("static void fps_measure(void)\n{")
assert fn_start > 0
fn_end = s.find("\nstatic void pre_update(uint64_t a1, void *ctx)\n{", fn_start)
assert fn_end > fn_start
new_fn = r'''static void fps_csv_flush(void)
{
    if (g_fps_csv_fd >= 0 && g_fps_csv_len > 0) {
        ssize_t w = write(g_fps_csv_fd, g_fps_csv_buf, (size_t)g_fps_csv_len);
        (void)w;
        g_fps_csv_len = 0;
    }
}

static void fps_csv_sync(void)
{
    const int want = g_cfg.frame_log ? 1 : 0;
    if (want == g_fps_csv_enabled) return;
    g_fps_csv_enabled = want;
    if (want) {
        g_fps_csv_fd = open("/data/ttpc/frames.csv", O_WRONLY | O_CREAT | O_TRUNC, 0666);
        g_fps_csv_len = 0;
        if (g_fps_csv_fd >= 0) {
            const char *hdr = "t_ms,dt_ms,pre_us,upd_us,post_us,cam,flags,dz,pitch\n";
            ssize_t w = write(g_fps_csv_fd, hdr, strlen(hdr)); (void)w;
        }
        tlog("frame_log: csv -> /data/ttpc/frames.csv fd=%d", g_fps_csv_fd);
    } else if (g_fps_csv_fd >= 0) {
        fps_csv_flush();
        close(g_fps_csv_fd);
        g_fps_csv_fd = -1;
        tlog("frame_log: csv closed");
    }
}

static void fps_frame_begin(void)
{
    const double now = now_sec();
    if (g_frame_last_t > 0.0 && now > g_frame_last_t) {
        const double raw_ms = (now - g_frame_last_t) * 1000.0;
        g_frame_dt_ms = (raw_ms < 1000.0) ? (float)raw_ms : 0.f; /* ignore load/pause gaps */
    } else {
        g_frame_dt_ms = 0.f;
    }
    g_frame_last_t = now;
    if (g_fps_t0 <= 0.0) {
        g_fps_t0 = now;
        g_fps_frames = 0;
        for (int i = 0; i < 5; ++i) g_fps_hist[i] = 0;
        g_fps_max_ms = 0.f;
    }
    if (g_frame_dt_ms > 0.f) {
        ++g_fps_frames;
        const float d = g_frame_dt_ms;
        if (d < 14.f) ++g_fps_hist[0];
        else if (d < 19.f) ++g_fps_hist[1];
        else if (d < 25.f) ++g_fps_hist[2];
        else if (d < 34.f) ++g_fps_hist[3];
        else ++g_fps_hist[4];
        if (d > g_fps_max_ms) g_fps_max_ms = d;
    }
    const double dt = now - g_fps_t0;
    if (dt >= 1.0) {
        if (g_fps_frames > 0) {
            g_fps = (float)((double)g_fps_frames / dt);
            g_fps_ms = (float)(1000.0 * dt / (double)g_fps_frames);
            if (g_wrap_hist_n > 0) {
                g_wrap_pre_avg = g_wrap_pre_acc / (float)g_wrap_hist_n;
                g_wrap_upd_avg = g_wrap_upd_acc / (float)g_wrap_hist_n;
                g_wrap_post_avg = g_wrap_post_acc / (float)g_wrap_hist_n;
            }
            char fb[192];
            int fl = snprintf(fb, sizeof(fb), "fps=%.1f ms=%.2f max=%.1f hist=%u,%u,%u,%u,%u pre_us=%.0f upd_us=%.0f post_us=%.0f calls=%llu\n",
                              (double)g_fps, (double)g_fps_ms, (double)g_fps_max_ms, g_fps_hist[0], g_fps_hist[1], g_fps_hist[2], g_fps_hist[3], g_fps_hist[4],
                              (double)g_wrap_pre_avg, (double)g_wrap_upd_avg, (double)g_wrap_post_avg, (unsigned long long)g_calls);
            int ffd = open("/data/ttpc/fps.txt", O_WRONLY | O_CREAT | O_TRUNC, 0666);
            if (ffd >= 0) { ssize_t w = write(ffd, fb, (size_t)fl); (void)w; close(ffd); }
            tlog("frame stats: fps=%.1f mean=%.2fms max=%.2fms hist(<14/<19/<25/<34/>=34)=%u/%u/%u/%u/%u wrap_us pre=%.0f upd=%.0f post=%.0f",
                 (double)g_fps, (double)g_fps_ms, (double)g_fps_max_ms, g_fps_hist[0], g_fps_hist[1], g_fps_hist[2], g_fps_hist[3], g_fps_hist[4],
                 (double)g_wrap_pre_avg, (double)g_wrap_upd_avg, (double)g_wrap_post_avg);
            if (g_cfg.fps_overlay && g_fps > 1.f && now - g_fps_last_toast >= 2.0 && !g_menu_active) {
                g_fps_last_toast = now;
                char b[64], sub[64];
                snprintf(b, sizeof(b), "TTPC FPS %.0f  (%.1f ms)", (double)g_fps, (double)g_fps_ms);
                snprintf(sub, sizeof(sub), "UpdateCamera %.0f/s max %.1f ms", (double)g_fps, (double)g_fps_max_ms);
                send_toast(b, sub);
            }
        }
        g_fps_frames = 0;
        for (int i = 0; i < 5; ++i) g_fps_hist[i] = 0;
        g_fps_max_ms = 0.f;
        g_wrap_hist_n = 0; g_wrap_pre_acc = g_wrap_upd_acc = g_wrap_post_acc = 0.f;
        g_fps_t0 = now;
    }
    fps_csv_sync();
}
'''
s = s[:fn_start] + new_fn + s[fn_end:]

# D) pre_update call
old = "    const uint64_t n = __sync_add_and_fetch(&g_calls, 1);\n    fps_measure();\n"
assert s.count(old) == 1
s = s.replace(old, "    const uint64_t n = __sync_add_and_fetch(&g_calls, 1);\n    fps_frame_begin();\n", 1)

# E) hook_update_camera replace
old = '''static void hook_update_camera(uint64_t a1, uint64_t a2, uint64_t a3, void *ctx)
{
    pre_update(a1, ctx);
    ((updatecam_fn)g_tramp_update_addr)(a1, a2, a3, ctx);
    post_update(ctx);
}'''
assert s.count(old) == 1
new = '''static double monotonic_us(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0.0;
    return (double)ts.tv_sec * 1e6 + (double)ts.tv_nsec * 1e-3;
}
static void hook_update_camera(uint64_t a1, uint64_t a2, uint64_t a3, void *ctx)
{
    const double t0 = monotonic_us();
    pre_update(a1, ctx);
    const double t1 = monotonic_us();
    ((updatecam_fn)g_tramp_update_addr)(a1, a2, a3, ctx);
    const double t2 = monotonic_us();
    post_update(ctx);
    const double t3 = monotonic_us();
    const float pre = (float)(t1 - t0), upd = (float)(t2 - t1), post = (float)(t3 - t2);
    g_wrap_pre_us = pre; g_wrap_upd_us = upd; g_wrap_post_us = post;
    if (pre < 50000.f && upd < 200000.f && post < 50000.f) {
        ++g_wrap_hist_n;
        g_wrap_pre_acc += pre; g_wrap_upd_acc += upd; g_wrap_post_acc += post;
    }
    if (g_fps_csv_fd >= 0 && g_frame_dt_ms > 0.f) {
        uint64_t cam = 0;
        if (ctx) memcpy(&cam, (const char *)ctx + 0x30, 8);
        const uint32_t fl = MAX_PLAUSIBLE_PTR(cam) ? rdu32(cam + CAM_FLAGS) : 0;
        const float dz = MAX_PLAUSIBLE_PTR(cam) ? rdf(cam + CAM_DESIRED_ZOOM) : 0.f;
        const float pp = MAX_PLAUSIBLE_PTR(cam) ? rdf(cam + CAM_CURRENT_PITCH) : 0.f;
        const double tms = monotonic_us() / 1000.0;
        char line[160];
        int ll = snprintf(line, sizeof(line), "%.3f,%.2f,%.0f,%.0f,%.0f,0x%llx,0x%x,%.2f,%.2f\\n",
                          tms, (double)g_frame_dt_ms, (double)pre, (double)upd, (double)post,
                          (unsigned long long)cam, fl, (double)dz, (double)pp);
        if (ll > 0 && g_fps_csv_len + ll < (int)sizeof(g_fps_csv_buf)) {
            memcpy(g_fps_csv_buf + g_fps_csv_len, line, (size_t)ll);
            g_fps_csv_len += ll;
            if (g_fps_csv_len > (int)sizeof(g_fps_csv_buf) - 200) fps_csv_flush();
        } else {
            fps_csv_flush();
        }
    }
}'''
s = s.replace(old, new, 1)

# F) status log fps fields
old = '''z64=%.2f z68=%.2f fps=%.1f ms=%.1f",'''
assert s.count(old) == 1
s = s.replace(old, '''z64=%.2f z68=%.2f fps=%.1f ms=%.2f fmax=%.1f",''', 1)

# G) version bump
s = s.replace("=== TTPC-PS5 v0.22 start pid=", "=== TTPC-PS5 v0.23 start pid=")
s = s.replace("=== TTPC-PS5 v0.22 installed (waiting for UpdateCamera)", "=== TTPC-PS5 v0.23 installed (waiting for UpdateCamera)")
open(p, 'w').write(s)
q = '/work/ttpc-ps5/scripts/rp_ready.py'
t = open(q).read().replace('MARK = "=== TTPC-PS5 v0.22 start"', 'MARK = "=== TTPC-PS5 v0.23 start"')
open(q, 'w').write(t)
print("patched ok")
