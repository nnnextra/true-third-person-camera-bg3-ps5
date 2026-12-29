/* padprobe: test whether an injected ELF plugin can resolve and call libScePad functions
 * (scePadInit/scePadOpen/scePadGetHandle/scePadReadState) to read the real controller directly. */
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <ps5/kernel.h>
#include <ps5/klog.h>

static int g_fd = -1;
static void plog(const char *fmt, ...)
{
    char line[512]; va_list ap; va_start(ap, fmt); int n = vsnprintf(line, sizeof(line), fmt, ap); va_end(ap);
    if (n <= 0) return;
    if ((size_t)n >= sizeof(line)) n = (int)sizeof(line) - 1;
    klog_printf("[padprobe] %.*s\n", n, line);
    if (g_fd >= 0) { ssize_t r = write(g_fd, line, (size_t)n); (void)r; r = write(g_fd, "\n", 1); (void)r; }
}

typedef int (*fn_init)(void);
typedef int (*fn_open)(int user_id, int type, int index, const void *param);
typedef int (*fn_gethandle)(int user_id, int type, int index);
typedef int (*fn_readstate)(int handle, void *data);
typedef int (*fn_read)(int handle, void *data, int num);

struct pad_data_s {
    uint32_t buttons;
    uint8_t lx, ly, rx, ry;
    uint8_t l2, r2;
    uint8_t pad[2];
    uint8_t rest[240];
};

int main(void)
{
    mkdir("/data/ttpc", 0777);
    g_fd = open("/data/ttpc/padprobe.log", O_WRONLY | O_CREAT | O_APPEND, 0666);
    const int pid = (int)getpid();
    plog("=== padprobe start pid=%d", pid);
    const char *modnames[] = {"libScePad", "libScePad.prx", "libScePad.sprx", "libScePad.elf"};
    uint32_t h = 0; const char *mod = 0;
    for (int i = 0; i < 4; ++i) {
        uint32_t hh = 0;
        int rc = kernel_dynlib_handle(pid, modnames[i], &hh);
        plog("dynlib_handle(%s) rc=%d handle=%#x", modnames[i], rc, hh);
        if (rc == 0 && hh) { h = hh; mod = modnames[i]; break; }
    }
    if (!h) { plog("no libScePad handle - abort"); return 1; }
    plog("using module %s handle=%#x", mod, h);

    const char *syms[] = {"scePadInit", "scePadOpen", "scePadGetHandle", "scePadReadState", "scePadRead", "scePadClose", "scePadGetControllerInformation"};
    void *fn[7] = {0};
    for (int i = 0; i < 7; ++i) {
        intptr_t a = kernel_dynlib_dlsym(pid, h, syms[i]);
        fn[i] = (void *)a;
        plog("dlsym(%s) -> %#llx", syms[i], (unsigned long long)a);
    }
    if (!fn[0] || !fn[2] || !fn[3]) { plog("missing symbols - abort"); return 1; }

    ((fn_init)fn[0])();
    plog("scePadInit called");

    /* try handles for several user ids / pad indexes */
    int handles[16]; int nh = 0;
    int users[] = {0, 1, 0x10000000, 0x10000001, 442210007};
    for (int u = 0; u < 5; ++u) {
        for (int idx = 0; idx < 2; ++idx) {
            int hh = ((fn_gethandle)fn[2])(users[u], 0, idx);
            plog("scePadGetHandle(user=%#x, type=0, idx=%d) = %d", users[u], idx, hh);
            if (hh >= 0 && nh < 16) handles[nh++] = hh;
        }
    }
    if (fn[1]) {
        for (int u = 0; u < 5; ++u) {
            int hh = ((fn_open)fn[1])(users[u], 0, 0, 0);
            plog("scePadOpen(user=%#x, type=0, idx=0, NULL) = %d", users[u], hh);
            if (hh >= 0 && nh < 16) handles[nh++] = hh;
        }
    }
    /* dedupe handles */
    int uniq[16]; int nu = 0;
    for (int i = 0; i < nh; ++i) {
        int seen = 0;
        for (int j = 0; j < nu; ++j) if (uniq[j] == handles[i]) seen = 1;
        if (!seen) uniq[nu++] = handles[i];
    }
    plog("unique handles: %d", nu);

    /* poll for 12 seconds, log state changes */
    uint32_t last_b[16] = {0}; uint8_t last_ax[16][6]; memset(last_ax, 0xFF, sizeof(last_ax));
    for (int iter = 0; iter < 240; ++iter) {
        for (int i = 0; i < nu; ++i) {
            struct pad_data_s d; memset(&d, 0, sizeof(d));
            int rc = ((fn_readstate)fn[3])(uniq[i], &d);
            if (rc == 0) {
                if (d.buttons != last_b[i] || memcmp(last_ax[i], &d.lx, 6) != 0) {
                    plog("h=%d buttons=%#x lx=%d ly=%d rx=%d ry=%d l2=%d r2=%d", uniq[i], d.buttons, d.lx, d.ly, d.rx, d.ry, d.l2, d.r2);
                    last_b[i] = d.buttons; memcpy(last_ax[i], &d.lx, 6);
                }
            } else if (iter == 0) {
                plog("h=%d readstate rc=%d", uniq[i], rc);
            }
        }
        usleep(50000);
    }
    plog("=== padprobe done");
    return 0;
}
