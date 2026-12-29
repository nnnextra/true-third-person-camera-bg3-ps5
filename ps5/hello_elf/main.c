/*
 * TTPC-PS5 hello plugin — plain ELF flavour (ps5-payload-sdk), for nexHEN's
 * "ELF plugins started inside the game" loader.
 *
 * Same Gate G0 evidence as ttpc_hello.prx:
 *   1. PS5 toast notification
 *   2. /data/ttpc/hello.log (fallback /data/hello.log)
 *   3. klog lines ([ttpc] ...)
 *   4. a few heartbeats so we can see the injected thread stay alive
 *
 * License: GPL-3.0-or-later
 */

#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <ps5/klog.h>

/* Same layout as ps5-payload-sdk samples/hello_world/main.c */
typedef struct notify_request {
    char useless1[45];
    char message[3075];
} notify_request_t;

extern int sceKernelSendNotificationRequest(int, notify_request_t *, size_t, int);

static void notify(const char *msg)
{
    notify_request_t req;
    memset(&req, 0, sizeof(req));
    snprintf(req.message, sizeof(req.message), "%s", msg);
    (void)sceKernelSendNotificationRequest(0, &req, sizeof(req), 0);
}

static void log_line(const char *fmt, ...)
{
    char line[512];
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (n <= 0)
        return;
    if ((size_t)n >= sizeof(line))
        n = (int)sizeof(line) - 1;

    klog_printf("%.*s\n", n, line);

    int fd = open("/data/ttpc/hello.log", O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd < 0)
        fd = open("/data/hello.log", O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd >= 0) {
        (void)write(fd, line, (size_t)n);
        (void)write(fd, "\n", 1);
        close(fd);
    }
}

int main(void)
{
    const int pid = (int)getpid();
    char msg[192];

    mkdir("/data/ttpc", 0777);

    snprintf(msg, sizeof(msg), "TTPC-PS5 hello ELF plugin loaded!\nPID: %d", pid);
    notify(msg);

    log_line("[ttpc] ============================================================");
    log_line("[ttpc] hello ELF plugin main() running inside pid=%d (ELF plugin route)", pid);
    log_line("[ttpc] build %s %s", __DATE__, __TIME__);
    log_line("[ttpc] if you can read this in /data/ttpc/hello.log, Gate G0 is OPEN");
    log_line("[ttpc] ============================================================");

    for (int i = 1; i <= 3; ++i) {
        sleep(5);
        log_line("[ttpc] heartbeat #%d pid=%d", i, pid);
    }

    log_line("[ttpc] hello ELF plugin main() returning");
    return 0;
}
