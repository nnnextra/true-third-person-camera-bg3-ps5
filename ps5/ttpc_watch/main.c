/*
 * TTPC-PS5 autoload watcher payload (GPL-3.0-or-later).
 *
 * Runs in the background as a nexHEN payload. When Baldur's Gate 3 on PS5
 * (PPSA14002) starts, it asks nexHEN (local IPC 127.0.0.1:9030, SET_PLUGIN)
 * to inject /data/nexHEN/plugins/ttpc.elf into the game, once per game process.
 *
 * Why this exists: nexHEN v1.50's plugins.ini autoload misclassifies this plain
 * ELF plugin as a PS4 module and fails. Loading it through nexHEN's SET_PLUGIN
 * IPC works, so the watcher does that at each game launch instead.
 *
 * Heartbeat: /system_tmp/ttpc_watch_ready (fresh < 6 s) so the installer does
 * not start a second watcher. Log: /data/ttpc/watch.log.
 */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#include <sys/user.h>
#include <time.h>
#include <unistd.h>

#define GAME_TID     "PPSA14002"
#define PLUGIN_PATH  "/data/nexHEN/plugins/ttpc.elf"
#define HEARTBEAT    "/system_tmp/ttpc_watch_ready"
#define WATCH_LOG    "/data/ttpc/watch.log"
#define IPC_PORT     9030

/* PS5 app_info layout (128 bytes; matches nexHEN's sdk_defs.h). */
typedef struct {
    int32_t  app_id;
    uint8_t  pad0[12];
    char     title_id[10];
    uint8_t  pad1[102];
} app_info_t;

extern int sceKernelGetAppInfo(pid_t pid, app_info_t *info);

static void watch_log(const char *fmt, ...)
{
    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    struct tm tm;
    localtime_r(&ts.tv_sec, &tm);
    char line[700];
    int n = snprintf(line, sizeof(line), "%04d-%02d-%02d %02d:%02d:%02d [watch] %s\n",
                     tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                     tm.tm_hour, tm.tm_min, tm.tm_sec, msg);
    if (n <= 0) return;

    int fd = open(WATCH_LOG, O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd >= 0) {
        ssize_t off = 0;
        while (off < n) {
            ssize_t w = write(fd, line + off, (size_t)(n - off));
            if (w <= 0) break;
            off += w;
        }
        close(fd);
    }
}

static void heartbeat_write(void)
{
    int fd = open(HEARTBEAT, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd >= 0) {
        (void)write(fd, "1", 1);
        close(fd);
    }
}

static int heartbeat_fresh(void)
{
    struct stat st;
    if (stat(HEARTBEAT, &st) != 0) return 0;
    time_t now = time(NULL);
    return now >= st.st_mtime - 5 && now - st.st_mtime <= 6;
}

static pid_t find_game_pid(void)
{
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0};
    size_t size = 0;
    if (sysctl(mib, 4, NULL, &size, NULL, 0) != 0 || size == 0) return -1;
    void *buf = malloc(size);
    if (!buf) return -1;
    if (sysctl(mib, 4, buf, &size, NULL, 0) != 0) { free(buf); return -1; }

    pid_t found = -1;
    for (char *ptr = (char *)buf; ptr < (char *)buf + size; ) {
        struct kinfo_proc *ki = (struct kinfo_proc *)ptr;
        if (ki->ki_structsize <= 0) break;
        ptr += ki->ki_structsize;
        if (ki->ki_pid <= 1 || ki->ki_pid == getpid()) continue;
        app_info_t info;
        memset(&info, 0, sizeof(info));
        if (sceKernelGetAppInfo(ki->ki_pid, &info) == 0 &&
            strncmp(info.title_id, GAME_TID, 9) == 0) {
            found = ki->ki_pid;
            break;
        }
    }
    free(buf);
    return found;
}

static void put32be(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);  p[3] = (uint8_t)v;
}

/* nexHEN IPC SET_PLUGIN (command 5): int pid, string path, bool enabled. 0 = OK, -1 = IPC error. */
static int nexhen_set_plugin(pid_t pid, const char *path)
{
    uint8_t req[512];
    size_t off = 0, plen = strlen(path);
    if (plen > sizeof(req) - 32) return -1;
    put32be(req + off, 5); off += 4;
    req[off++] = 0; put32be(req + off, (uint32_t)pid); off += 4;
    req[off++] = 3; put32be(req + off, (uint32_t)plen); off += 4;
    memcpy(req + off, path, plen); off += plen;
    req[off++] = 2; req[off++] = 1;

    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return -1;
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(IPC_PORT);
    sa.sin_addr.s_addr = htonl(0x7F000001u);
    if (connect(s, (struct sockaddr *)&sa, sizeof(sa)) != 0) { close(s); return -1; }
    if (send(s, req, off, 0) != (ssize_t)off) { close(s); return -1; }

    uint8_t rep[512];
    ssize_t total = 0, n;
    while (total < (ssize_t)sizeof(rep) - 1 &&
           (n = recv(s, rep + total, sizeof(rep) - 1 - (size_t)total, 0)) > 0)
        total += n;
    close(s);
    if (total < 4) return -1;
    return (int)(((uint32_t)rep[0] << 24) | ((uint32_t)rep[1] << 16) |
                 ((uint32_t)rep[2] << 8) | rep[3]);
}

int main(void)
{
    signal(SIGPIPE, SIG_IGN);
    mkdir("/data", 0777);
    mkdir("/data/ttpc", 0777);
    chmod("/data/ttpc", 0777);

    if (heartbeat_fresh()) {
        watch_log("another watcher is already running (heartbeat is fresh) - exiting");
        return 0;
    }
    unlink(WATCH_LOG);
    watch_log("watcher started (pid %d) - waiting for %s", (int)getpid(), GAME_TID);
    heartbeat_write();
    time_t last_beat = time(NULL);

    pid_t tracked = -1;
    time_t seen_at = 0, last_try = 0;
    int attempts = 0, loaded = 0;

    for (;;) {
        time_t now = time(NULL);
        if (now - last_beat >= 2) {
            heartbeat_write();
            last_beat = now;
        }

        pid_t gpid = find_game_pid();
        if (gpid <= 0) {
            if (tracked > 0) watch_log("%s closed (pid %d)", GAME_TID, (int)tracked);
            tracked = -1; loaded = 0; attempts = 0; seen_at = 0; last_try = 0;
        } else if (gpid != tracked) {
            tracked = gpid; seen_at = now; last_try = 0; attempts = 0; loaded = 0;
            watch_log("%s detected (pid %d) - waiting 5 s before loading the plugin",
                      GAME_TID, (int)gpid);
        } else if (!loaded && attempts < 6 && now - seen_at >= 5 && now - last_try >= 3) {
            attempts++;
            last_try = now;
            int st = nexhen_set_plugin(tracked, PLUGIN_PATH);
            if (st == 0) {
                loaded = 1;
                watch_log("plugin loaded into %s (pid %d) on attempt %d", GAME_TID, (int)tracked, attempts);
            } else if (st < 0) {
                watch_log("nexHEN IPC unavailable on attempt %d", attempts);
            } else {
                watch_log("nexHEN SET_PLUGIN failed with status %d on attempt %d", st, attempts);
            }
        }
        sleep(2);
    }
    return 0;
}
