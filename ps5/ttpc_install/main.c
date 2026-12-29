/*
 * TTPC-PS5 one-file installer payload (GPL-3.0-or-later).
 *
 * Sent to the PS5 ELF loader (port 9021). It embeds the plugin, the autoload
 * watcher, the ShellUI overlay host, rows.json and the presets, then:
 *   1. writes them to /data/nexHEN/plugins, /data/nexHEN/payloads and /data/ttpc
 *   2. adds ttpс_watch.elf?autoload and ttpс_overlay_host.elf?autoload to
 *      /data/nexHEN/payloads.ini (so both start at every console boot)
 *   3. removes any stale ttpс.elf?autoload line from plugins.ini (nexHEN v1.50
 *      misclassifies plain ELF plugins there; the watcher uses SET_PLUGIN IPC)
 *   4. starts the watcher and overlay host now via nexHEN IPC, unless alive
 *   5. shows a toast; results are logged to /data/ttpc/install.log
 *
 * After install, starting Baldur's Gate 3 (or waiting a few seconds if it is
 * already running) loads the plugin automatically. No further steps after a
 * reboot: nexHEN starts the watcher and overlay host at boot.
 */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include "ucred.h"
#include "notify.h"
#include "log.h"
#include "autoload_ini.h"

#define INSTALLER_VERSION "1.6"

#define PLUGIN_PATH   "/data/nexHEN/plugins/ttpc.elf"
#define WATCH_PATH    "/data/nexHEN/payloads/ttpc_watch.elf"
#define WATCH_NAME    "ttpc_watch.elf"
#define HOST_PATH     "/data/nexHEN/payloads/ttpc_overlay_host.elf"
#define HOST_NAME     "ttpc_overlay_host.elf"
#define PLUGINS_INI   "/data/nexHEN/plugins.ini"
#define PLUGINS_BAK   "/data/ttpc/plugins.ini.bak"
#define PAYLOADS_INI  "/data/nexHEN/payloads.ini"
#define PAYLOADS_BAK  "/data/ttpc/payloads.ini.bak"
#define ROWS_PATH     "/data/ttpc/overlay/rows.json"
#define PRESETS_DIR   "/data/ttpc/presets"
#define OVERLAY_READY "/system_tmp/ttpc_overlay_ready"
#define WATCH_READY   "/system_tmp/ttpc_watch_ready"
#define AUTOLOAD_LINE "/data/nexHEN/plugins/ttpc.elf?autoload"

extern const unsigned char emb_plugin_start[], emb_plugin_end[];
extern const unsigned char emb_watch_start[], emb_watch_end[];
extern const unsigned char emb_overlay_host_start[], emb_overlay_host_end[];
extern const unsigned char emb_rows_start[], emb_rows_end[];
extern const unsigned char emb_preset_arkham_knight_start[], emb_preset_arkham_knight_end[];
extern const unsigned char emb_preset_avatar_start[], emb_preset_avatar_end[];
extern const unsigned char emb_preset_elden_ring_start[], emb_preset_elden_ring_end[];
extern const unsigned char emb_preset_hellblade_start[], emb_preset_hellblade_end[];
extern const unsigned char emb_preset_rdr2_start[], emb_preset_rdr2_end[];
extern const unsigned char emb_preset_relysia_default_start[], emb_preset_relysia_default_end[];
extern const unsigned char emb_preset_split_screen_start[], emb_preset_split_screen_end[];
extern const unsigned char emb_preset_witcher3_start[], emb_preset_witcher3_end[];

typedef struct {
    const char *path;
    const unsigned char *start;
    const unsigned char *end;
} embed_t;

static const embed_t g_presets[] = {
    { PRESETS_DIR "/arkham_knight.json", emb_preset_arkham_knight_start, emb_preset_arkham_knight_end },
    { PRESETS_DIR "/avatar.json",        emb_preset_avatar_start,        emb_preset_avatar_end },
    { PRESETS_DIR "/elden_ring.json",    emb_preset_elden_ring_start,    emb_preset_elden_ring_end },
    { PRESETS_DIR "/hellblade.json",     emb_preset_hellblade_start,     emb_preset_hellblade_end },
    { PRESETS_DIR "/rdr2.json",          emb_preset_rdr2_start,          emb_preset_rdr2_end },
    { PRESETS_DIR "/relysia_default.json", emb_preset_relysia_default_start, emb_preset_relysia_default_end },
    { PRESETS_DIR "/split_screen.json",  emb_preset_split_screen_start,  emb_preset_split_screen_end },
    { PRESETS_DIR "/witcher3.json",      emb_preset_witcher3_start,      emb_preset_witcher3_end },
};

static size_t emb_size(const unsigned char *start, const unsigned char *end)
{
    return (size_t)(end - start);
}

static void make_dir(const char *path, int chmod_it)
{
    if (mkdir(path, 0777) == 0 && chmod_it) chmod(path, 0777);
}

static int write_all(int fd, const void *buf, size_t len)
{
    const char *p = (const char *)buf;
    while (len > 0) {
        ssize_t n = write(fd, p, len);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        p += (size_t)n;
        len -= (size_t)n;
    }
    return 0;
}

static int write_file_atomic(const char *path, const void *data, size_t len)
{
    char tmp[512];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) {
        LOG_ERROR("open %s failed: %s", tmp, strerror(errno));
        return -1;
    }
    int rc = write_all(fd, data, len);
    if (rc == 0) (void)fchmod(fd, 0666);
    close(fd);
    if (rc != 0) {
        LOG_ERROR("write %s failed: %s", tmp, strerror(errno));
        unlink(tmp);
        return -1;
    }
    if (rename(tmp, path) != 0) {
        /* some filesystems do not replace an existing file with rename() */
        unlink(path);
        if (rename(tmp, path) != 0) {
            LOG_ERROR("rename %s -> %s failed: %s", tmp, path, strerror(errno));
            unlink(tmp);
            return -1;
        }
    }
    return 0;
}

static char *read_file_all(const char *path, size_t *out_len)
{
    *out_len = 0;
    int fd = open(path, O_RDONLY);
    if (fd < 0) return NULL;
    size_t cap = 4096, len = 0;
    char *buf = malloc(cap + 2);
    if (!buf) { close(fd); return NULL; }
    for (;;) {
        if (len + 4096 + 2 > cap) {
            size_t ncap = cap * 2;
            if (ncap > 1024 * 1024) ncap = 1024 * 1024;
            if (ncap <= cap) break;
            char *nb = realloc(buf, ncap + 2);
            if (!nb) { free(buf); close(fd); return NULL; }
            buf = nb; cap = ncap;
        }
        ssize_t n = read(fd, buf + len, cap - len);
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (n == 0) break;
        len += (size_t)n;
        if (len >= 1024 * 1024) break;
    }
    close(fd);
    buf[len] = 0;
    *out_len = len;
    return buf;
}

static int file_fresh(const char *path, int max_age_s)
{
    struct stat st;
    if (stat(path, &st) != 0) return 0;
    time_t now = time(NULL);
    return (now >= st.st_mtime - 5) && (now - st.st_mtime <= max_age_s);
}

/* Remove the stale ttpс.elf?autoload line from plugins.ini (not used with the watcher). */
static int cleanup_plugin_ini(void)
{
    size_t in_len = 0;
    char *orig = read_file_all(PLUGINS_INI, &in_len);
    size_t out_len = 0;
    int changed = 0;
    char *updated = ttpc_ini_remove_autoload(orig ? orig : "", orig ? in_len : 0, AUTOLOAD_LINE,
                                             &out_len, &changed);
    int rc = 0;
    if (!updated) {
        LOG_ERROR("could not process %s", PLUGINS_INI);
        rc = -1;
    } else if (!changed) {
        LOG_INFO("%s: no stale plugin autoload entry (watcher handles loading)", PLUGINS_INI);
    } else {
        if (orig && in_len > 0 && write_file_atomic(PLUGINS_BAK, orig, in_len) != 0)
            LOG_WARN("could not write backup %s", PLUGINS_BAK);
        if (write_file_atomic(PLUGINS_INI, updated, out_len) == 0)
            LOG_INFO("removed stale plugin autoload entry from %s (backup %s)", PLUGINS_INI, PLUGINS_BAK);
        else
            rc = -1;
    }
    free(orig);
    free(updated);
    return rc;
}

static int install_payload_autoload(void)
{
    size_t in_len = 0;
    char *orig = read_file_all(PAYLOADS_INI, &in_len);
    char *cur = orig;
    size_t cur_len = in_len;
    int changed_any = 0, failed = 0;
    const char *names[2] = { WATCH_NAME, HOST_NAME };

    for (int i = 0; i < 2; ++i) {
        size_t out_len = 0;
        int changed = 0;
        char *updated = ttpc_payloads_ini_add_autoload(cur ? cur : "", cur ? cur_len : 0, names[i],
                                                       &out_len, &changed);
        if (!updated) {
            LOG_ERROR("could not build updated %s for %s", PAYLOADS_INI, names[i]);
            failed = 1;
            break;
        }
        if (cur && cur != orig) free(cur);
        cur = updated;
        cur_len = out_len;
        changed_any |= changed;
    }
    int rc = -1;
    if (!failed && cur) {
        if (!changed_any) {
            LOG_INFO("%s already autoloads %s and %s", PAYLOADS_INI, WATCH_NAME, HOST_NAME);
            rc = 0;
        } else {
            if (orig && in_len > 0 && write_file_atomic(PAYLOADS_BAK, orig, in_len) != 0)
                LOG_WARN("could not write backup %s", PAYLOADS_BAK);
            if (write_file_atomic(PAYLOADS_INI, cur, cur_len) == 0) {
                LOG_INFO("updated %s (%zu -> %zu bytes): %s?autoload, %s?autoload",
                         PAYLOADS_INI, in_len, cur_len, WATCH_NAME, HOST_NAME);
                rc = 0;
            } else {
                LOG_ERROR("failed to write %s", PAYLOADS_INI);
            }
        }
    }
    if (cur && cur != orig) free(cur);
    free(orig);
    return rc;
}

/* ---------------- nexHEN local IPC (127.0.0.1:9030) ---------------- */

static int ipc_call(const uint8_t *req, size_t req_len, char *reply, size_t reply_cap)
{
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return -1;
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(9030);
    sa.sin_addr.s_addr = htonl(0x7F000001u);
    if (connect(s, (struct sockaddr *)&sa, sizeof(sa)) != 0) { close(s); return -1; }
    if (send(s, req, req_len, 0) != (ssize_t)req_len) { close(s); return -1; }
    uint8_t rep[1024];
    ssize_t total = 0, n;
    while (total < (ssize_t)sizeof(rep) - 1 &&
           (n = recv(s, rep + total, sizeof(rep) - 1 - (size_t)total, 0)) > 0)
        total += n;
    close(s);
    if (reply && reply_cap > 0) {
        size_t tl = total > 4 ? (size_t)total - 4 : 0;
        if (tl >= reply_cap) tl = reply_cap - 1;
        if (tl > 0) memcpy(reply, rep + 4, tl);
        reply[tl] = 0;
    }
    if (total < 4) return -1;
    return (int)(((uint32_t)rep[0] << 24) | ((uint32_t)rep[1] << 16) |
                 ((uint32_t)rep[2] << 8) | rep[3]);
}

static void ipc_put32be(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);  p[3] = (uint8_t)v;
}

static int nexhen_ipc_available(void)
{
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return 0;
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(9030);
    sa.sin_addr.s_addr = htonl(0x7F000001u);
    int ok = connect(s, (struct sockaddr *)&sa, sizeof(sa)) == 0;
    close(s);
    return ok;
}

/* ACTION (0), action kind 8 (ACTION_LAUNCH_PAYLOAD), string name, string path */
static int nexhen_launch_payload(const char *name, const char *path, char *reply, size_t reply_cap)
{
    uint8_t req[1024];
    size_t off = 0, nl = strlen(name), pl = strlen(path);
    if (nl > 200 || pl > 500) return -1;
    ipc_put32be(req + off, 0); off += 4;              /* IPC command ACTION */
    req[off++] = 0; ipc_put32be(req + off, 8); off += 4;   /* int kind = ACTION_LAUNCH_PAYLOAD */
    req[off++] = 3; ipc_put32be(req + off, (uint32_t)nl); off += 4;
    memcpy(req + off, name, nl); off += nl;
    req[off++] = 3; ipc_put32be(req + off, (uint32_t)pl); off += 4;
    memcpy(req + off, path, pl); off += pl;
    return ipc_call(req, off, reply, reply_cap);
}

/* ---------------- overlay injection ---------------- */

int main(int argc, char const *argv[])
{
    (void)argc;
    (void)argv;

    overlay_log_init();
    pid_t self = getpid();
    jailbreak_process(self);

    /* start a fresh install log */
    unlink("/data/ttpc/install.log");
    overlay_log_init();
    LOG_INFO("TTPC installer %s (plugin TTPC-PS5 v1.14)", INSTALLER_VERSION);
    LOG_INFO("pid=%d embedded: plugin=%zu watch=%zu overlay_host=%zu rows=%zu presets=%zu",
             (int)self, emb_size(emb_plugin_start, emb_plugin_end),
             emb_size(emb_watch_start, emb_watch_end),
             emb_size(emb_overlay_host_start, emb_overlay_host_end),
             emb_size(emb_rows_start, emb_rows_end),
             sizeof(g_presets) / sizeof(g_presets[0]));

    if (!nexhen_ipc_available()) {
        LOG_ERROR("nexHEN IPC 127.0.0.1:9030 is not reachable");
        LOG_ERROR("RESULT: FAILED - nexHEN is not running. Start nexHEN (HEN) and send the installer again.");
        notify_send("TTPC install failed: start nexHEN first.");
        return 1;
    }
    LOG_INFO("nexHEN IPC is reachable");

    make_dir("/data", 0);
    make_dir("/data/ttpc", 1);
    make_dir("/data/ttpc/overlay", 1);
    make_dir("/data/ttpc/presets", 1);
    make_dir("/data/nexHEN", 0);
    make_dir("/data/nexHEN/plugins", 0);
    make_dir("/data/nexHEN/payloads", 0);

    int core_ok = 1;

    embed_t files[4 + sizeof(g_presets) / sizeof(g_presets[0])];
    size_t nfiles = 0;
    files[nfiles++] = (embed_t){ PLUGIN_PATH, emb_plugin_start, emb_plugin_end };
    files[nfiles++] = (embed_t){ WATCH_PATH, emb_watch_start, emb_watch_end };
    files[nfiles++] = (embed_t){ HOST_PATH, emb_overlay_host_start, emb_overlay_host_end };
    files[nfiles++] = (embed_t){ ROWS_PATH, emb_rows_start, emb_rows_end };
    for (size_t i = 0; i < sizeof(g_presets) / sizeof(g_presets[0]); ++i) files[nfiles++] = g_presets[i];

    for (size_t i = 0; i < nfiles; ++i) {
        size_t n = emb_size(files[i].start, files[i].end);
        if (write_file_atomic(files[i].path, files[i].start, n) == 0) {
            LOG_INFO("wrote %s (%zu bytes)", files[i].path, n);
        } else {
            core_ok = 0;
        }
    }

    if (cleanup_plugin_ini() != 0) core_ok = 0;
    if (install_payload_autoload() != 0) core_ok = 0;

    int watch_ok = 0;
    if (file_fresh(WATCH_READY, 6)) {
        LOG_INFO("autoload watcher is already running (heartbeat %s is fresh)", WATCH_READY);
        watch_ok = 1;
    } else {
        char reply[256] = {0};
        int st = nexhen_launch_payload(WATCH_NAME, WATCH_PATH, reply, sizeof(reply));
        if (st == 0) {
            LOG_INFO("started autoload watcher via nexHEN IPC (reply '%s')", reply);
            watch_ok = 1;
        } else {
            LOG_WARN("could not start autoload watcher now (IPC status %d%s%s); it starts at the next boot via %s",
                     st, st == 0 ? "" : " reply ", st == 0 ? "" : reply, PAYLOADS_INI);
        }
    }

    int overlay_ok = 0;
    if (file_fresh(OVERLAY_READY, 6)) {
        LOG_INFO("overlay is already running (heartbeat %s is fresh)", OVERLAY_READY);
        overlay_ok = 1;
    } else {
        char reply[256] = {0};
        int st = nexhen_launch_payload(HOST_NAME, HOST_PATH, reply, sizeof(reply));
        if (st == 0) {
            LOG_INFO("started overlay host via nexHEN IPC (reply '%s'); waiting for overlay heartbeat...", reply);
            for (int i = 0; i < 50 && !overlay_ok; ++i) {
                usleep(200000);
                if (file_fresh(OVERLAY_READY, 6)) overlay_ok = 1;
            }
            if (overlay_ok) LOG_INFO("overlay payload injected into SceShellUI (heartbeat present)");
            else LOG_ERROR("overlay host started but no overlay heartbeat appeared within 10 s");
        } else {
            LOG_WARN("could not start overlay host now (IPC status %d reply '%s'); it starts at the next boot via %s",
                     st, reply, PAYLOADS_INI);
        }
    }

    if (core_ok && overlay_ok && watch_ok) {
        LOG_INFO("RESULT: OK - start Baldur's Gate 3 (plugin and menu load automatically, including after reboots)");
        usleep(300000);
        notify_send("TTPC installed. Start Baldur's Gate 3.");
    } else if (core_ok && watch_ok) {
        LOG_INFO("RESULT: OK (overlay will start at the next boot) - start Baldur's Gate 3; hold L3 + D-pad Up until then");
        usleep(300000);
        notify_send("TTPC installed. Overlay starts at next boot; hold L3 + D-pad Up until then.");
    } else if (core_ok) {
        LOG_INFO("RESULT: OK (autoload starts at next boot) - reboot the PS5 once, then start Baldur's Gate 3");
        usleep(300000);
        notify_send("TTPC installed. Reboot the PS5 once to enable autoload.");
    } else {
        LOG_ERROR("RESULT: FAILED - see /data/ttpc/install.log");
        notify_send("TTPC install failed - see /data/ttpc/install.log");
    }
    return core_ok ? 0 : 1;
}
