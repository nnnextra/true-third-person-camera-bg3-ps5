/*
 * TTPC-PS5 nexload payload: asks the nexHEN daemon (local IPC 127.0.0.1:9030)
 * to load an ELF plugin into the currently running game (SET_PLUGIN).
 *
 * Sent from the Mac to the PS5 ELF loader (port 9021):
 *   nc -N <ps5-ip> 9021 < nexload.elf
 *
 * Reads the plugin path from /data/ttpc/plugin_to_load.txt (first line).
 * Logs the IPC reply to /data/ttpc/nexload.log and klog ([nexload]).
 *
 * nexHEN IPC wire format (from ItsJokerZz/nexHEN ipc_server.cpp):
 *   request: u32be command
 *            args:  u8 type (0=int,2=bool,3=string), then int: be32, bool: u8, string: be32 len + bytes
 *            SET_PLUGIN (5): i pid (-1 = open game), s path, b enabled(true)
 *   reply:   u32be status (0 = OK) + text (until close)
 */
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <ps5/klog.h>

static void put32be(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

static int read_line(const char *path, char *out, size_t cap)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) return -1;
    char buf[512];
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0) return -1;
    buf[n] = 0;
    ssize_t i = 0;
    while (i < n && buf[i] != '\n' && buf[i] != '\r' && buf[i] != 0) i++;
    if (i == 0 || (size_t)i >= cap) return -1;
    memcpy(out, buf, (size_t)i);
    out[i] = 0;
    return (int)i;
}

static void log_both(const char *fmt, ...)
{
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (n <= 0) return;
    klog_printf("[nexload] %s\n", line);
    int fd = open("/data/ttpc/nexload.log", O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd >= 0) { (void)write(fd, line, (size_t)n); (void)write(fd, "\n", 1); close(fd); }
}

int main(void)
{
    mkdir("/data/ttpc", 0777);
    char path[400];
    if (read_line("/data/ttpc/plugin_to_load.txt", path, sizeof(path)) < 0) {
        log_both("ERR cannot read /data/ttpc/plugin_to_load.txt");
        return 1;
    }
    log_both("loading '%s' via nexHEN IPC 127.0.0.1:9030", path);

    size_t plen = strlen(path);
    uint8_t req[512];
    size_t off = 0;
    put32be(req + off, 5); off += 4;              /* SET_PLUGIN */
    req[off++] = 0; put32be(req + off, (uint32_t)-1); off += 4;   /* int pid = -1 (open game) */
    req[off++] = 3; put32be(req + off, (uint32_t)plen); off += 4; /* string path */
    memcpy(req + off, path, plen); off += plen;
    req[off++] = 2; req[off++] = 1;               /* bool enabled = true */

    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) { log_both("ERR socket() failed"); return 1; }
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(9030);
    sa.sin_addr.s_addr = htonl(0x7F000001u);      /* 127.0.0.1 */
    if (connect(s, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
        log_both("ERR connect(127.0.0.1:9030) failed");
        close(s);
        return 1;
    }
    if (send(s, req, off, 0) != (ssize_t)off) { log_both("ERR send failed"); close(s); return 1; }

    uint8_t rep[1024];
    ssize_t total = 0, n;
    while (total < (ssize_t)sizeof(rep) - 1 && (n = recv(s, rep + total, sizeof(rep) - 1 - (size_t)total, 0)) > 0)
        total += n;
    close(s);
    if (total < 4) { log_both("ERR short reply (%d bytes)", (int)total); return 1; }
    uint32_t status = ((uint32_t)rep[0] << 24) | ((uint32_t)rep[1] << 16) | ((uint32_t)rep[2] << 8) | rep[3];
    rep[total] = 0;
    log_both("reply status=%u text='%s'", status, (char *)rep + 4);
    return status == 0 ? 0 : 1;
}
