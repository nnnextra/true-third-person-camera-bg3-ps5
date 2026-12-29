/*
 * Installer logging: implements overlay_log()/overlay_log_init() expected by
 * the reused ShellUI host-loader sources, writing to /data/ttpc/install.log,
 * klog and stdout.
 */
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <ps5/klog.h>

void overlay_log_init(void)
{
    mkdir("/data", 0777);
    mkdir("/data/ttpc", 0777);
    chmod("/data/ttpc", 0777);
}

void overlay_log(const char *level, const char *fmt, ...)
{
    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    int len = vsnprintf(msg, sizeof(msg) - 2, fmt, ap);
    va_end(ap);
    if (len < 0) return;
    if (len > (int)sizeof(msg) - 2) len = (int)sizeof(msg) - 2;
    if (len > 0 && msg[len - 1] == '\n') msg[--len] = 0;

    char line[1200];
    int line_len = snprintf(line, sizeof(line), "[INSTALL] [%s] %s\n", level, msg);
    if (line_len <= 0) return;
    if (line_len > (int)sizeof(line)) line_len = (int)sizeof(line);

    fputs(line, stdout);
    fflush(stdout);
    klog_printf("%s", line);

    int fd = open("/data/ttpc/install.log", O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd >= 0) {
        ssize_t off = 0;
        while (off < line_len) {
            ssize_t n = write(fd, line + off, (size_t)(line_len - off));
            if (n <= 0) break;
            off += n;
        }
        close(fd);
    }
}
