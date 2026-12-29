/*
 * TTPC-PS5 hello plugin (smoke test, Tier T0)
 *
 * Injected into the Baldur's Gate 3 PS5 process by ploader (or another PRX injector).
 * Proves that:
 *   1. a homebrew PRX can be mapped and executed inside the PPSA title on 14.42,
 *   2. the plugin can write a log file under /data/ttpc (requires ploader expose_data=true),
 *   3. kernel log lines reach dmesg / ps5debug-NG's klog forwarder.
 *
 * Entry symbol: ploader's manual mapper looks for the SCE NID of "module_start"
 * ("BaOKcng8g88") in .dynsym and calls it as entry(argc=0, argv=0, envp=module_start_ptr).
 * We therefore name our entry function with that asm label directly.
 *
 * License: GPL-3.0-or-later (same as the ported mod).
 */

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <ps5/klog.h>

#define TTC_DIR       "/data/ttpc"
#define TTC_LOG_FILE  "/data/ttpc/hello.log"
#define TTC_FALLBACK  "/data/hello.log"

static int g_log_fd = -1;
static const char *g_log_path = TTC_LOG_FILE;

static void write_all(int fd, const char *buf, size_t len)
{
    while (len > 0) {
        ssize_t n = write(fd, buf, len);
        if (n <= 0) {
            break;
        }
        buf += n;
        len -= (size_t)n;
    }
}

static void ttc_log(const char *fmt, ...)
{
    char line[512];
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (n <= 0) {
        return;
    }
    if ((size_t)n >= sizeof(line)) {
        n = (int)sizeof(line) - 1;
    }

    if (g_log_fd >= 0) {
        write_all(g_log_fd, line, (size_t)n);
        write_all(g_log_fd, "\n", 1);
    }
    /* Also mirror to the kernel log: visible via ps5debug-NG klog forwarder (port 3232). */
    klog_printf("[ttpc] %.*s\n", n, line);
}

static void open_log(void)
{
    int err;

    mkdir(TTC_DIR, 0777);
    g_log_fd = open(TTC_LOG_FILE, O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (g_log_fd >= 0) {
        g_log_path = TTC_LOG_FILE;
        return;
    }
    err = errno;
    klog_printf("[ttpc] open(%s) failed errno=%d; trying fallback\n", TTC_LOG_FILE, err);

    g_log_fd = open(TTC_FALLBACK, O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (g_log_fd >= 0) {
        g_log_path = TTC_FALLBACK;
        return;
    }
    klog_printf("[ttpc] open(%s) failed errno=%d; file logging disabled\n", TTC_FALLBACK, errno);
}

/*
 * Exported as "BaOKcng8g88" — the NID of module_start, which is what ploader's
 * manual loader searches for in the PRX dynamic symbol table.
 */
int ttc_module_start(unsigned long argc, void *argv, void *envp)
    __asm__("BaOKcng8g88");
int ttc_module_start(unsigned long argc, void *argv, void *envp)
{
    (void)argc;
    (void)argv;
    (void)envp;

    klog_puts("[ttpc] hello.prx: module_start entered\n");
    open_log();

    ttc_log("============================================================");
    ttc_log("TTPC-PS5 hello plugin running inside Baldur's Gate 3");
    ttc_log("pid=%d uid=%d log=%s fd=%d", (int)getpid(), (int)getuid(), g_log_path, g_log_fd);
    ttc_log("compiled %s %s", __DATE__, __TIME__);
    ttc_log("if you can read this from /data/ttpc/hello.log, Gate G0 is OPEN");
    ttc_log("============================================================");

    if (g_log_fd >= 0) {
        close(g_log_fd);
        g_log_fd = -1;
    }
    return 0;
}
