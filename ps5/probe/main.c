/*
 * TTPC-PS5 probe v5: kernel_set_vmem_protection(7) on text pages, then guarded READ / WRITE tests.
 * v4 proved: text pages report prot=4 (XO) even on the FSELF launch, and kernel_set_vmem_protection(page -> 7)
 * succeeds (ret=0, prot_after=7). Now test whether access actually becomes allowed.
 */
#include <errno.h>
#include <fcntl.h>
#include <setjmp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <ps5/kernel.h>
#include <ps5/klog.h>

static int g_fd = -1;
static void plog(const char *fmt, ...)
{
    char line[640]; va_list ap; int n;
    va_start(ap, fmt); n = vsnprintf(line, sizeof(line), fmt, ap); va_end(ap);
    if (n <= 0) return;
    if ((size_t)n >= sizeof(line)) n = (int)sizeof(line) - 1;
    klog_printf("[ttpc-probe] %.*s\n", n, line);
    if (g_fd >= 0) { (void)write(g_fd, line, (size_t)n); (void)write(g_fd, "\n", 1); }
}
static void hexstr(char *out, const uint8_t *b, int n)
{
    static const char h[] = "0123456789abcdef";
    for (int i = 0; i < n; ++i) { out[i*2] = h[b[i] >> 4]; out[i*2+1] = h[b[i] & 15]; }
    out[n*2] = 0;
}
static volatile sig_atomic_t g_can_jump = 0;
static sigjmp_buf g_jmp;
static void fault_handler(int sig) { if (g_can_jump) { g_can_jump = 0; siglongjmp(g_jmp, sig); } _exit(139); }

int main(void)
{
    const int pid = (int)getpid();
    mkdir("/data/ttpc", 0777);
    g_fd = open("/data/ttpc/probe5.log", O_WRONLY | O_CREAT | O_APPEND, 0666);
    plog("=== ttpc_probe v5 start pid=%d", pid);

    uint32_t handle = 0; uint64_t base = 0;
    if (kernel_dynlib_handle(pid, "eboot.bin", &handle) == 0)
        base = (uint64_t)kernel_dynlib_mapbase_addr(pid, handle);
    plog("eboot base=%#llx", (unsigned long long)base);
    if (base < 0x10000ULL) return 1;

    struct sigaction sa, oldsegv, oldbus;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = fault_handler; sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, &oldsegv); sigaction(SIGBUS, &sa, &oldbus);

    const uint64_t test_vas[2] = {0xEA19BEULL, 0x38B22D0ULL};
    for (int i = 0; i < 2; ++i) {
        uint64_t va = base + test_vas[i];
        uint64_t page = va & ~0xFFFULL;
        int prot_before = kernel_get_vmem_protection(pid, (intptr_t)page, 0x1000);
        int kr = kernel_set_vmem_protection(pid, (intptr_t)page, 0x1000, 7);
        int ke = errno;
        int prot_after = kernel_get_vmem_protection(pid, (intptr_t)page, 0x1000);
        plog("+%#llx page %#llx: prot %d -> set(7) ret=%d errno=%d prot_after=%d", (unsigned long long)test_vas[i], (unsigned long long)page, prot_before, kr, ke, prot_after);

        const volatile uint8_t *tp = (const volatile uint8_t *)va;
        uint8_t b[16];
        int sig = sigsetjmp(g_jmp, 1);
        if (sig == 0) {
            g_can_jump = 1;
            for (int k = 0; k < 16; ++k) b[k] = tp[k];
            g_can_jump = 0;
            char hs[40]; hexstr(hs, b, 16);
            plog("  READ @ +%#llx OK: %s", (unsigned long long)test_vas[i], hs);
            if (i == 1) {
                int dfd = open("/data/ttpc/code_sample.bin", O_WRONLY | O_CREAT | O_TRUNC, 0666);
                if (dfd >= 0) { char buf[64]; memcpy(buf, (const void *)va, 64); (void)write(dfd, buf, 64); close(dfd); }
                plog("  wrote code_sample.bin (64 bytes @ +0x38b22d0)");
            }
        } else {
            g_can_jump = 0;
            plog("  READ @ +%#llx FAULTED (signal %d)", (unsigned long long)test_vas[i], sig);
        }
    }

    /* write test: same bytes at +0x38b22d0 */
    {
        const uint64_t wva = base + 0x38B22D0ULL;
        uint64_t wpage = wva & ~0xFFFULL;
        kernel_set_vmem_protection(pid, (intptr_t)wpage, 0x1000, 7);
        uint8_t orig[8];
        int sig = sigsetjmp(g_jmp, 1);
        if (sig == 0) {
            g_can_jump = 1;
            for (int k = 0; k < 8; ++k) orig[k] = ((const volatile uint8_t *)wva)[k];
            volatile uint8_t *wp = (volatile uint8_t *)wva;
            for (int k = 0; k < 8; ++k) wp[k] = orig[k];
            g_can_jump = 0;
            uint8_t back[8];
            for (int k = 0; k < 8; ++k) back[k] = ((const volatile uint8_t *)wva)[k];
            char h1[24], h2[24]; hexstr(h1, orig, 8); hexstr(h2, back, 8);
            plog("  WRITE (same bytes) @ +0x38b22d0 OK: %s -> %s match=%d", h1, h2, memcmp(orig, back, 8) == 0);
        } else {
            g_can_jump = 0;
            plog("  WRITE @ +0x38b22d0 FAULTED (signal %d)", sig);
        }
        /* put protection back to 4 (XO) as before */
        kernel_set_vmem_protection(pid, (intptr_t)wpage, 0x1000, 4);
    }

    sigaction(SIGSEGV, &oldsegv, NULL); sigaction(SIGBUS, &oldbus, NULL);
    plog("=== ttpc_probe v5 done");
    if (g_fd >= 0) close(g_fd);
    return 0;
}
