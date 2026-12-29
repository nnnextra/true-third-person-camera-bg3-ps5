import sys
p = '/work/ttpc-ps5/ps5/ttpc/main.cpp'
s = open(p).read()

# 1) include pthread.h
old = "#include <ps5/kernel.h>"
assert s.count(old) == 1
s = s.replace(old, "#include <pthread.h>\n#include <ps5/kernel.h>", 1)

# 2) async logger: ring + fps txt + csv offload. Replace tlog() implementation.
old_tlog = '''static void tlog(const char *fmt, ...)
{
    char line[768];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (n <= 0) return;
    if ((size_t)n >= sizeof(line)) n = (int)sizeof(line) - 1;
    klog_printf("[ttpc] %.*s\\n", n, line);
    if (g_fd >= 0) {
        ssize_t r = write(g_fd, line, (size_t)n);
        (void)r;
        r = write(g_fd, "\\n", 1);
        (void)r;
    }
}
'''
assert s.count(old_tlog) == 1
new_tlog = r'''/* ---- v0.24 async I/O: the game thread only formats + enqueues; a background thread writes
 * ttpc.log / fps.txt / frames.csv. Direct write()/klog_printf from UpdateCamera cost 12-20 ms per call
 * (measured in v0.23 frames.csv: post_us ~20 ms every status log, pre_us ~12-20 ms every frame-stats
 * line -> periodic 24 ms frame hitches / lowered fps). */
static char g_ring[65536];
static volatile int g_ring_lock = 0;
static volatile unsigned g_ring_head = 0, g_ring_tail = 0;
static char g_fps_txt_buf[256];
static volatile int g_fps_txt_lock = 0;
static volatile int g_fps_txt_dirty = 0;
static char g_fps_csv_buf[32768];
static volatile int g_csv_lock = 0;
static int g_fps_csv_len = 0;
static volatile int g_fps_csv_dirty = 0;
static int g_async_io_started = 0;

static void spin_lock(volatile int *l) { while (__sync_lock_test_and_set(l, 1)) { } }
static void spin_unlock(volatile int *l) { __sync_lock_release(l); }

static void *async_io_thread(void *arg)
{
    (void)arg;
    char buf[4096];
    char cbuf[8192];
    for (;;) {
        usleep(8000);
        for (;;) {
            spin_lock(&g_ring_lock);
            const unsigned used = g_ring_head - g_ring_tail;
            if (used == 0) { spin_unlock(&g_ring_lock); break; }
            unsigned take = used < sizeof(buf) ? used : (unsigned)sizeof(buf);
            const unsigned t = g_ring_tail;
            const unsigned off = t & (unsigned)(sizeof(g_ring) - 1);
            unsigned first = (unsigned)sizeof(g_ring) - off;
            if (first > take) first = take;
            memcpy(buf, g_ring + off, first);
            if (take > first) memcpy(buf + first, g_ring, take - first);
            g_ring_tail = t + take;
            spin_unlock(&g_ring_lock);
            if (g_fd >= 0) { ssize_t w = write(g_fd, buf, take); (void)w; }
        }
        if (g_fps_txt_dirty) {
            char snap[256];
            spin_lock(&g_fps_txt_lock);
            memcpy(snap, g_fps_txt_buf, sizeof(snap));
            g_fps_txt_dirty = 0;
            spin_unlock(&g_fps_txt_lock);
            int ffd = open("/data/ttpc/fps.txt", O_WRONLY | O_CREAT | O_TRUNC, 0666);
            if (ffd >= 0) { ssize_t w = write(ffd, snap, strlen(snap)); (void)w; close(ffd); }
        }
        if (g_fps_csv_dirty) {
            spin_lock(&g_csv_lock);
            int fd = g_fps_csv_fd;
            int n = g_fps_csv_len;
            if (n > (int)sizeof(cbuf)) n = (int)sizeof(cbuf);
            if (n > 0) {
                memcpy(cbuf, g_fps_csv_buf, (size_t)n);
                memmove(g_fps_csv_buf, g_fps_csv_buf + n, (size_t)(g_fps_csv_len - n));
                g_fps_csv_len -= n;
            }
            if (g_fps_csv_len == 0) g_fps_csv_dirty = 0;
            spin_unlock(&g_csv_lock);
            if (n > 0 && fd >= 0) { ssize_t w = write(fd, cbuf, (size_t)n); (void)w; }
        }
    }
    return 0;
}

static void async_io_start(void)
{
    if (g_async_io_started) return;
    g_async_io_started = 1;
    pthread_t th;
    if (pthread_create(&th, 0, async_io_thread, 0) == 0) pthread_detach(th);
}

static void tlog(const char *fmt, ...)
{
    char line[768];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof(line) - 1, fmt, ap);
    va_end(ap);
    if (n <= 0) return;
    if (n > 760) n = 760;
    line[n++] = '\n';
    spin_lock(&g_ring_lock);
    const unsigned used = g_ring_head - g_ring_tail;
    if (used + (unsigned)n <= (unsigned)sizeof(g_ring)) {
        const unsigned h = g_ring_head;
        const unsigned off = h & (unsigned)(sizeof(g_ring) - 1);
        unsigned first = (unsigned)sizeof(g_ring) - off;
        if (first > (unsigned)n) first = (unsigned)n;
        memcpy(g_ring + off, line, first);
        if ((unsigned)n > first) memcpy(g_ring, line + first, (unsigned)n - first);
        g_ring_head = h + (unsigned)n;
    }
    spin_unlock(&g_ring_lock);
    if (!g_async_io_started) {
        /* very early startup (before main opens the log): fall back to direct write */
        if (g_fd >= 0) { ssize_t w = write(g_fd, line, (size_t)n); (void)w; }
    }
}
'''
s = s.replace(old_tlog, new_tlog, 1)

# 3) fps_csv_sync: lock around fd management; no direct flush
old_sync_start = s.find("static void fps_csv_flush(void)\n{")
assert old_sync_start > 0
old_sync_end = s.find("\nstatic void fps_frame_begin(void)\n{", old_sync_start)
assert old_sync_end > old_sync_start
new_sync = r'''static void fps_csv_sync(void)
{
    const int want = g_cfg.frame_log ? 1 : 0;
    if (want == g_fps_csv_enabled) return;
    g_fps_csv_enabled = want;
    spin_lock(&g_csv_lock);
    if (want) {
        g_fps_csv_buf[0] = 0;
        g_fps_csv_len = 0;
        g_fps_csv_dirty = 0;
        g_fps_csv_fd = open("/data/ttpc/frames.csv", O_WRONLY | O_CREAT | O_TRUNC, 0666);
        if (g_fps_csv_fd >= 0) {
            const char *hdr = "t_ms,dt_ms,pre_us,upd_us,post_us,cam,flags,dz,pitch\n";
            ssize_t w = write(g_fps_csv_fd, hdr, strlen(hdr)); (void)w;
        }
    } else if (g_fps_csv_fd >= 0) {
        close(g_fps_csv_fd);
        g_fps_csv_fd = -1;
    }
    spin_unlock(&g_csv_lock);
    tlog("frame_log: %s", want ? "csv -> /data/ttpc/frames.csv" : "csv closed");
}
'''
s = s[:old_sync_start] + new_sync + s[old_sync_end:]

# 4) fps_frame_begin: fps.txt via pending buffer (no direct open/write)
old = '''            int ffd = open("/data/ttpc/fps.txt", O_WRONLY | O_CREAT | O_TRUNC, 0666);
            if (ffd >= 0) { ssize_t w = write(ffd, fb, (size_t)fl); (void)w; close(ffd); }'''
assert s.count(old) == 1
new = '''            (void)fl;
            spin_lock(&g_fps_txt_lock);
            memcpy(g_fps_txt_buf, fb, sizeof(fb) < sizeof(g_fps_txt_buf) ? sizeof(fb) : sizeof(g_fps_txt_buf));
            g_fps_txt_buf[sizeof(g_fps_txt_buf) - 1] = 0;
            g_fps_txt_dirty = 1;
            spin_unlock(&g_fps_txt_lock);'''
s = s.replace(old, new, 1)

# 5) hook CSV append: use lock; remove direct flush
old_hook_start = s.find("    if (g_fps_csv_fd >= 0 && g_frame_dt_ms > 0.f) {")
assert old_hook_start > 0
old_hook_end = s.find("\n}\n", s.find("fps_csv_flush();", old_hook_start))
# find the end of the if-block precisely: locate the closing of the else { fps_csv_flush(); } block
seg_anchor = "        } else {\n            fps_csv_flush();\n        }\n    }\n}"
idx = s.find(seg_anchor, old_hook_start)
assert idx > 0
idx_end = idx + len(seg_anchor)
new_hook_block = '''    if (g_frame_dt_ms > 0.f) {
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
        if (ll > 0 && g_fps_csv_enabled) {
            spin_lock(&g_csv_lock);
            if (g_fps_csv_len + ll < (int)sizeof(g_fps_csv_buf)) {
                memcpy(g_fps_csv_buf + g_fps_csv_len, line, (size_t)ll);
                g_fps_csv_len += ll;
                g_fps_csv_dirty = 1;
            }
            spin_unlock(&g_csv_lock);
        }
    }
}'''
s = s[:old_hook_start] + new_hook_block + s[idx_end:]

# 6) start async io in main after g_fd open
old = '''    g_fd = open("/data/ttpc/ttpc.log", O_WRONLY | O_CREAT | O_APPEND, 0666);'''
assert s.count(old) == 1
s = s.replace(old, old + "\n    async_io_start();", 1)

# 7) version bump
s = s.replace("=== TTPC-PS5 v0.23 start pid=", "=== TTPC-PS5 v0.24 start pid=")
s = s.replace("=== TTPC-PS5 v0.23 installed (waiting for UpdateCamera)", "=== TTPC-PS5 v0.24 installed (waiting for UpdateCamera)")
open(p, 'w').write(s)
q = '/work/ttpc-ps5/scripts/rp_ready.py'
t = open(q).read().replace('MARK = "=== TTPC-PS5 v0.23 start"', 'MARK = "=== TTPC-PS5 v0.24 start"')
open(q, 'w').write(t)
print("patched ok")
