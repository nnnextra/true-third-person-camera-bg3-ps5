/*
 * TTPC-PS5 one-file installer payload (GPL-3.0-or-later).
 *
 * Sent to the PS5 ELF loader (port 9021). It embeds the plugin, the ShellUI
 * overlay payload, rows.json and the presets, then:
 *   1. writes everything to /data/nexHEN/plugins/ttpc.elf and /data/ttpc/...
 *   2. adds ttpc.elf?autoload under [PPSA14002] in /data/nexHEN/plugins.ini
 *   3. injects the overlay payload into SceShellUI (unless already running)
 *   4. shows a toast; results are logged to /data/ttpc/install.log
 *
 * It does NOT inject the game plugin into an already running game: restart
 * Baldur's Gate 3 after installing so nexHEN loads the plugin at launch.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include "proc.h"
#include "ucred.h"
#include "injector.h"
#include "notify.h"
#include "log.h"
#include "autoload_ini.h"

#define INSTALLER_VERSION "1.0"

#define PLUGIN_PATH   "/data/nexHEN/plugins/ttpc.elf"
#define PLUGINS_INI   "/data/nexHEN/plugins.ini"
#define PLUGINS_BAK   "/data/ttpc/plugins.ini.bak"
#define ROWS_PATH     "/data/ttpc/overlay/rows.json"
#define PRESETS_DIR   "/data/ttpc/presets"
#define OVERLAY_READY "/system_tmp/ttpc_overlay_ready"
#define AUTOLOAD_LINE "/data/nexHEN/plugins/ttpc.elf?autoload"

extern const unsigned char emb_plugin_start[], emb_plugin_end[];
extern const unsigned char emb_overlay_payload_start[], emb_overlay_payload_end[];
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

static int install_autoload(int *changed_out)
{
    size_t in_len = 0;
    char *orig = read_file_all(PLUGINS_INI, &in_len);
    size_t out_len = 0;
    int changed = 0;
    char *updated = ttpc_ini_add_autoload(orig, in_len, PLUGIN_PATH, AUTOLOAD_LINE, &out_len, &changed);
    int rc = -1;
    *changed_out = changed;
    if (!updated) {
        LOG_ERROR("could not build updated plugins.ini");
        free(orig);
        return -1;
    }
    if (!changed) {
        LOG_INFO("autoload entry already present in %s", PLUGINS_INI);
        rc = 0;
    } else {
        if (orig && in_len > 0) {
            if (write_file_atomic(PLUGINS_BAK, orig, in_len) != 0)
                LOG_WARN("could not write backup %s", PLUGINS_BAK);
        }
        if (write_file_atomic(PLUGINS_INI, updated, out_len) == 0) {
            LOG_INFO("updated %s (%zu -> %zu bytes): added autoload entry for PPSA14002",
                     PLUGINS_INI, in_len, out_len);
            rc = 0;
        } else {
            LOG_ERROR("failed to write %s", PLUGINS_INI);
        }
    }
    free(orig);
    free(updated);
    return rc;
}

/* ---------------- overlay injection ---------------- */

static int overlay_ready_fresh(void)
{
    struct stat st;
    if (stat(OVERLAY_READY, &st) != 0) return 0;
    time_t now = time(NULL);
    return (now >= st.st_mtime - 5) && (now - st.st_mtime <= 6);
}

int main(int argc, char const *argv[])
{
    (void)argc;
    (void)argv;

    overlay_log_init();
    pid_t self = getpid();
    jailbreak_process(self);
    uintptr_t orig_authid = set_ucred_to_ptrace();

    /* start a fresh install log */
    unlink("/data/ttpc/install.log");
    overlay_log_init();
    LOG_INFO("TTPC installer %s (plugin TTPC-PS5 v1.08, docs r1.10)", INSTALLER_VERSION);
    LOG_INFO("pid=%d embedded: plugin=%zu overlay_payload=%zu rows=%zu presets=%zu",
             (int)self, emb_size(emb_plugin_start, emb_plugin_end),
             emb_size(emb_overlay_payload_start, emb_overlay_payload_end),
             emb_size(emb_rows_start, emb_rows_end),
             sizeof(g_presets) / sizeof(g_presets[0]));

    make_dir("/data", 0);
    make_dir("/data/ttpc", 1);
    make_dir("/data/ttpc/overlay", 1);
    make_dir("/data/ttpc/presets", 1);
    make_dir("/data/nexHEN", 0);
    make_dir("/data/nexHEN/plugins", 0);

    int core_ok = 1;

    embed_t files[2 + sizeof(g_presets) / sizeof(g_presets[0])];
    size_t nfiles = 0;
    files[nfiles++] = (embed_t){ PLUGIN_PATH, emb_plugin_start, emb_plugin_end };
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

    int ini_changed = 0;
    if (install_autoload(&ini_changed) != 0) core_ok = 0;

    int overlay_ok = 0;
    if (overlay_ready_fresh()) {
        LOG_INFO("overlay host is already running (heartbeat %s is fresh) - skipped injection", OVERLAY_READY);
        overlay_ok = 1;
    } else {
        pid_t shellui_pid = find_process_by_name("SceShellUI");
        if (shellui_pid <= 0) {
            LOG_ERROR("SceShellUI process not found; overlay not injected");
        } else {
            LOG_INFO("injecting overlay payload into SceShellUI PID %d...", (int)shellui_pid);
            if (inject_elf_into_pid(shellui_pid, (void *)emb_overlay_payload_start)) {
                LOG_INFO("overlay payload injected into SceShellUI");
                overlay_ok = 1;
            } else {
                LOG_ERROR("overlay payload injection failed");
            }
        }
    }

    restore_authid(orig_authid);

    if (core_ok && overlay_ok) {
        LOG_INFO("RESULT: OK - start Baldur's Gate 3 (the plugin loads automatically)");
        usleep(300000);
        notify_send("TTPC installed. Start Baldur's Gate 3.");
    } else if (core_ok) {
        LOG_INFO("RESULT: OK (overlay failed; hold R3 fallback menu works) - start Baldur's Gate 3");
        usleep(300000);
        notify_send("TTPC installed; menu overlay failed - see /data/ttpc/install.log");
    } else {
        LOG_ERROR("RESULT: FAILED - see /data/ttpc/install.log");
        notify_send("TTPC install failed - see /data/ttpc/install.log");
    }
    return core_ok ? 0 : 1;
}
