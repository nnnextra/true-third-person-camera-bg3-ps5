/*
 * TTPC-PS5 hook test v3: safe multi-hook (asm stubs preserve args/return; relocated trampolines).
 *
 * Targets (eboot VAs):
 *   0 0x38b22d0  UpdateCamera candidate (L=12 prologue, pure pushes -> raw copy)
 *   1 0x38ab860  sibling vtable method (L=13 prologue, ends after sub rsp,0x18)
 *   2 0x38aa760  sibling vtable method (L=13 pure pushes)
 *   3 0x38bcd60  next vtable method      (L=13 pure pushes)
 *   4 0x38e1210  GetDefaultPitch helper  (L=12: cmp [rdi+0x1e4]; je rel8; test sil,sil -> je relocated to rel32)
 *
 * Entry patch: 48 B8 <stub> FF E0 (+ 90 pad when L=13).
 * Stub (asm, in our .bss made RWX): saves rdi,rsi,rdx,rcx,r8,r9,r10,r11 + xmm0-7, calls log_generic(idx, a1..a5),
 * restores everything, then `jmp [rip+0]` to the trampoline -> original function returns directly to caller.
 * Trampoline: saved prologue bytes + absolute jmp to entry+L.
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
#include <signal.h>
#include <ucontext.h>

#include <ps5/kernel.h>
#include <ps5/klog.h>

#define NHOOKS 5
static const uint64_t kOff[NHOOKS] = {0x38B22D0ULL, 0x38AB860ULL, 0x38AA760ULL, 0x38BCD60ULL, 0x38E1210ULL};
static const char *kName[NHOOKS] = {"38b22d0(UpdateCam?)", "38ab860", "38aa760", "38bcd60", "38e1210(pitch)"};
static const int kLen[NHOOKS] = {12, 13, 13, 13, 12};
static const unsigned char kExpect[NHOOKS][13] = {
    {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0},
    {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56, 0x53, 0x48, 0x83, 0xec, 0x18},
    {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x53},
    {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x53},
    {0x80, 0xbf, 0xe4, 0x01, 0x00, 0x00, 0x00, 0x74, 0x0e, 0x40, 0x84, 0xf6, 0},
};

static int g_fd = -1;
static uint64_t g_base = 0;
static volatile uint64_t g_calls[NHOOKS];
static unsigned char g_tramp[NHOOKS][64] __attribute__((aligned(64)));
#define STUB_SLOT 256 /* must be >= actual stub length (205 with imm32 stack fix); 192 overlapped! */
static unsigned char g_stubs[NHOOKS][STUB_SLOT] __attribute__((aligned(64)));

static void hlog(const char *fmt, ...)
{
    char line[640];
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (n <= 0) return;
    if ((size_t)n >= sizeof(line)) n = (int)sizeof(line) - 1;
    klog_printf("[ttpc-hook] %.*s\n", n, line);
    if (g_fd >= 0) {
        (void)write(g_fd, line, (size_t)n);
        (void)write(g_fd, "\n", 1);
    }
}

static int plausible(uint64_t p) { return p >= 0x10000ULL && p < 0x7FFF00000000ULL && (p & 3) == 0; }

/* called from the asm stub (SysV): rdi=idx, rsi=a1, rdx=a2, rcx=a3, r8=a4, r9=a5 */
void log_generic(int idx, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5)
{
    uint64_t n = __sync_add_and_fetch(&g_calls[idx], 1);
    uint64_t period = (idx == 0) ? 120 : 600;
    if (n > 4 && (n % period) != 0) return;
    if (idx == 0 && plausible(a4)) {
        /* UpdateCamera(rdi, rsi, rdx, rcx = cameraContext): rcx saved as a4 */
        uint64_t ctx = a4, player = 0, cam = 0;
        memcpy(&player, (const void *)(ctx + 0x10), 8);
        memcpy(&cam, (const void *)(ctx + 0x30), 8);
        if (plausible(cam)) {
            uint32_t flags = 0, mode13c = 0; uint8_t b1e4 = 0;
            float dz = 0, z160 = 0, p164 = 0, u1e0 = 0, u58 = 0, u60 = 0;
            float root[3] = {0}, droot[3] = {0}, rot[3] = {0}, prot[3] = {0}, cpos[3] = {0};
            memcpy(&flags, (const void *)(cam + 0xA8), 4);
            memcpy(&dz, (const void *)(cam + 0x5C), 4);
            memcpy(&z160, (const void *)(cam + 0x160), 4);
            memcpy(&p164, (const void *)(cam + 0x164), 4);
            memcpy(&mode13c, (const void *)(cam + 0x13C), 4);
            memcpy(&u1e0, (const void *)(cam + 0x1E0), 4);
            memcpy(&b1e4, (const void *)(cam + 0x1E4), 1);
            memcpy(&u58, (const void *)(cam + 0x58), 4);
            memcpy(&u60, (const void *)(cam + 0x60), 4);
            memcpy(root, (const void *)(cam + 0x18), 12);
            memcpy(droot, (const void *)(cam + 0x24), 12);
            memcpy(rot, (const void *)(cam + 0x70), 12);
            memcpy(prot, (const void *)(cam + 0x7C), 12);
            memcpy(cpos, (const void *)(cam + 0xC0), 12);
            hlog("[%s] call #%llu ctx=%#llx player=%#llx cam=%#llx flags=%#x dz=%.2f z58=%.2f z60=%.2f z160=%.2f pitch164=%.2f root=(%.1f,%.1f,%.1f) droot=(%.1f,%.1f,%.1f) rot=(%.3f,%.3f,%.3f) prot=(%.3f,%.3f,%.3f) cpos=(%.1f,%.1f,%.1f) mode13c=%u u1e0=%.2f b1e4=%u",
                 kName[idx], (unsigned long long)n, (unsigned long long)ctx, (unsigned long long)player, (unsigned long long)cam,
                 flags, dz, u58, u60, z160, p164, root[0], root[1], root[2], droot[0], droot[1], droot[2],
                 rot[0], rot[1], rot[2], prot[0], prot[1], prot[2], cpos[0], cpos[1], cpos[2], mode13c, u1e0, (unsigned)b1e4);
        } else {
            hlog("[%s] call #%llu ctx=%#llx player=%#llx cam=%#llx (cam not plausible)", kName[idx], (unsigned long long)n,
                 (unsigned long long)ctx, (unsigned long long)player, (unsigned long long)cam);
        }
    } else if (idx == 0) {
        hlog("[%s] call #%llu a1=%#llx a2=%#llx a3=%#llx a4=%#llx a5=%#llx", kName[idx], (unsigned long long)n,
             (unsigned long long)a1, (unsigned long long)a2, (unsigned long long)a3, (unsigned long long)a4, (unsigned long long)a5);
    } else if (idx == 4 && plausible(a1)) {
        uint32_t flags = 0, mode13c = 0;
        float z = 0, p = 0, dz = 0, z58 = 0;
        memcpy(&flags, (const void *)(a1 + 0xA8), 4);
        memcpy(&z, (const void *)(a1 + 0x160), 4);
        memcpy(&p, (const void *)(a1 + 0x164), 4);
        memcpy(&dz, (const void *)(a1 + 0x5C), 4);
        memcpy(&z58, (const void *)(a1 + 0x58), 4);
        memcpy(&mode13c, (const void *)(a1 + 0x13C), 4);
        hlog("[%s] call #%llu obj=%#llx sil=%#llx dl=%#llx flags@a8=%#x zoom58=%.3f zoom160=%.3f pitch164=%.3f desiredZoom=%.3f mode13c=%u",
             kName[idx], (unsigned long long)n, (unsigned long long)a1, (unsigned long long)a2, (unsigned long long)a3,
             flags, z58, z, p, dz, mode13c);
    } else {
        hlog("[%s] call #%llu a1=%#llx a2=%#llx a3=%#llx a4=%#llx a5=%#llx",
             kName[idx], (unsigned long long)n, (unsigned long long)a1, (unsigned long long)a2, (unsigned long long)a3,
             (unsigned long long)a4, (unsigned long long)a5);
    }
}

static void w32(unsigned char *p, uint32_t v) { memcpy(p, &v, 4); }
static void w64(unsigned char *p, uint64_t v) { memcpy(p, &v, 8); }

/* 48 B8 <imm64> FF E0 : mov rax, target ; jmp rax  (clobbers rax only) */
static void emit_abs_jmp(unsigned char *p, uint64_t target)
{
    p[0] = 0x48; p[1] = 0xB8; w64(p + 2, target); p[10] = 0xFF; p[11] = 0xE0;
}

/* build the register-preserving asm stub; returns length */
static int build_stub(unsigned char *p, uint32_t idx, uint64_t logger, uint64_t tramp)
{
    int o = 0;
    /* push rdi, rsi, rdx, rcx, r8, r9, r10, r11 */
    p[o++] = 0x57; p[o++] = 0x56; p[o++] = 0x52; p[o++] = 0x51;
    p[o++] = 0x41; p[o++] = 0x50; p[o++] = 0x41; p[o++] = 0x51; p[o++] = 0x41; p[o++] = 0x52; p[o++] = 0x41; p[o++] = 0x53;
    /* sub rsp, 136  (imm32: imm8 0x88 would sign-extend to -120!) */
    p[o++] = 0x48; p[o++] = 0x81; p[o++] = 0xEC; p[o++] = 0x88; p[o++] = 0x00; p[o++] = 0x00; p[o++] = 0x00;
    /* movdqu [rsp + i*16], xmm_i : F3 0F 7F 44 24 disp8 */
    for (int i = 0; i < 8; ++i) {
        p[o++] = 0xF3; p[o++] = 0x0F; p[o++] = 0x7F; p[o++] = (unsigned char)(0x44 + (i << 3)); p[o++] = 0x24; p[o++] = (unsigned char)(i * 16);
    }
    /* mov edi, idx */
    p[o++] = 0xBF; w32(p + o, idx); o += 4;
    /* rsi = [rsp+192] (saved rdi) */
    p[o++] = 0x48; p[o++] = 0x8B; p[o++] = 0xB4; p[o++] = 0x24; w32(p + o, 192); o += 4;
    /* rdx = [rsp+184] (saved rsi) */
    p[o++] = 0x48; p[o++] = 0x8B; p[o++] = 0x94; p[o++] = 0x24; w32(p + o, 184); o += 4;
    /* rcx = [rsp+176] (saved rdx) */
    p[o++] = 0x48; p[o++] = 0x8B; p[o++] = 0x8C; p[o++] = 0x24; w32(p + o, 176); o += 4;
    /* r8  = [rsp+168] (saved rcx) */
    p[o++] = 0x4C; p[o++] = 0x8B; p[o++] = 0x84; p[o++] = 0x24; w32(p + o, 168); o += 4;
    /* r9  = [rsp+160] (saved r8) */
    p[o++] = 0x4C; p[o++] = 0x8B; p[o++] = 0x8C; p[o++] = 0x24; w32(p + o, 160); o += 4;
    /* mov rax, logger ; call rax */
    p[o++] = 0x48; p[o++] = 0xB8; w64(p + o, logger); o += 8; p[o++] = 0xFF; p[o++] = 0xD0;
    /* movdqu xmm_i, [rsp + i*16] : F3 0F 6F 44 24 disp8 */
    for (int i = 0; i < 8; ++i) {
        p[o++] = 0xF3; p[o++] = 0x0F; p[o++] = 0x6F; p[o++] = (unsigned char)(0x44 + (i << 3)); p[o++] = 0x24; p[o++] = (unsigned char)(i * 16);
    }
    /* add rsp, 136  (imm32 for the same reason) */
    p[o++] = 0x48; p[o++] = 0x81; p[o++] = 0xC4; p[o++] = 0x88; p[o++] = 0x00; p[o++] = 0x00; p[o++] = 0x00;
    /* pop r11, r10, r9, r8, rcx, rdx, rsi, rdi */
    p[o++] = 0x41; p[o++] = 0x5B; p[o++] = 0x41; p[o++] = 0x5A; p[o++] = 0x41; p[o++] = 0x59; p[o++] = 0x41; p[o++] = 0x58;
    p[o++] = 0x59; p[o++] = 0x5A; p[o++] = 0x5E; p[o++] = 0x5F;
    /* jmp [rip+0] ; dq tramp */
    p[o++] = 0xFF; p[o++] = 0x25; w32(p + o, 0); o += 4; w64(p + o, tramp); o += 8;
    return o;
}


static int g_crash_fd = -1;
static volatile int g_in_hook_stub = 0;

static void crash_handler(int sig, siginfo_t *si, void *ucv)
{
    ucontext_t *uc = (ucontext_t *)ucv;
    mcontext_t *mc = &uc->uc_mcontext;
    char buf[512];
    int o = 0;
    const char *pfx = "=== CRASH sig=";
    while (*pfx) buf[o++] = *pfx++;
    buf[o++] = (char)('0' + sig / 10); buf[o++] = (char)('0' + sig % 10);
    struct { const char *name; uint64_t val; } regs[] = {
        {" addr=", (uint64_t)(uintptr_t)si->si_addr},
        {" rip=", (uint64_t)mc->mc_rip}, {" rsp=", (uint64_t)mc->mc_rsp},
        {" rax=", (uint64_t)mc->mc_rax}, {" rdi=", (uint64_t)mc->mc_rdi},
        {" rsi=", (uint64_t)mc->mc_rsi}, {" rdx=", (uint64_t)mc->mc_rdx},
        {" rcx=", (uint64_t)mc->mc_rcx}, {" r8=", (uint64_t)mc->mc_r8},
        {" r9=", (uint64_t)mc->mc_r9}, {" rbp=", (uint64_t)mc->mc_rbp},
        {" rflags=", (uint64_t)mc->mc_rflags}, {" err=", (uint64_t)mc->mc_err},
    };
    for (unsigned k = 0; k < sizeof(regs) / sizeof(regs[0]); ++k) {
        const char *n = regs[k].name;
        while (*n) buf[o++] = *n++;
        buf[o++] = '0'; buf[o++] = 'x';
        uint64_t v = regs[k].val;
        int started = 0;
        for (int sh = 60; sh >= 0; sh -= 4) {
            int d = (int)((v >> sh) & 0xF);
            if (d || started || sh == 0) { buf[o++] = (char)(d < 10 ? '0' + d : 'a' + d - 10); started = 1; }
        }
    }
    buf[o++] = '\n';
    if (g_crash_fd >= 0) {
        ssize_t r = write(g_crash_fd, buf, (size_t)o); (void)r;
        /* raw ucontext dump (hex, 32 bytes per line) so we can derive the PS5 mcontext layout */
        const unsigned char *ucb = (const unsigned char *)ucv;
        for (int off = 0; off < 768; off += 32) {
            int p = 0;
            buf[p++] = 'U'; buf[p++] = 'C'; buf[p++] = '+';
            static const char hx[] = "0123456789abcdef";
            buf[p++] = hx[(off >> 8) & 0xF]; buf[p++] = hx[(off >> 4) & 0xF]; buf[p++] = hx[off & 0xF]; buf[p++] = ':'; buf[p++] = ' ';
            for (int k = 0; k < 32; ++k) {
                unsigned char b = ucb[off + k];
                buf[p++] = hx[b >> 4]; buf[p++] = hx[b & 0xF]; buf[p++] = ' ';
                if (k == 15) buf[p++] = ' ';
            }
            buf[p++] = '\n';
            ssize_t w = write(g_crash_fd, buf, (size_t)p); (void)w;
        }
    }
    _exit(128 + sig);
}

static void install_crash_handler(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = crash_handler;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&sa.sa_mask);
    int sigs[] = {SIGSEGV, SIGBUS, SIGILL, SIGTRAP, SIGFPE, SIGABRT};
    for (unsigned i = 0; i < sizeof(sigs) / sizeof(sigs[0]); ++i) sigaction(sigs[i], &sa, NULL);
}

int main(void)
{
    const int pid = (int)getpid();
    mkdir("/data/ttpc", 0777);
    g_fd = open("/data/ttpc/hook.log", O_WRONLY | O_CREAT | O_APPEND, 0666);
    g_crash_fd = open("/data/ttpc/crash.log", O_WRONLY | O_CREAT | O_APPEND, 0666);
    install_crash_handler();

    uint32_t handle = 0;
    if (kernel_dynlib_handle(pid, "eboot.bin", &handle) == 0)
        g_base = (uint64_t)kernel_dynlib_mapbase_addr(pid, handle);
    hlog("=== ttpc_hook v3 (safe multihook) start pid=%d base=%#llx", pid, (unsigned long long)g_base);
    if (g_base < 0x10000ULL) return 1;

    /* optional selection: /data/ttpc/hook_mask.txt with indices like "0" or "0,4" (default: all) */
    int sel[NHOOKS];
    for (int i = 0; i < NHOOKS; ++i) sel[i] = 1;
    {
        int mfd = open("/data/ttpc/hook_mask.txt", O_RDONLY);
        if (mfd >= 0) {
            char mb[64]; ssize_t mn = read(mfd, mb, sizeof(mb) - 1); close(mfd);
            if (mn > 0) {
                mb[mn] = 0;
                for (int i = 0; i < NHOOKS; ++i) sel[i] = 0;
                for (ssize_t k = 0; k < mn; ++k) {
                    if (mb[k] >= '0' && mb[k] < '0' + NHOOKS) sel[mb[k] - '0'] = 1;
                }
                hlog("hook_mask: %s -> sel %d%d%d%d%d", mb, sel[0], sel[1], sel[2], sel[3], sel[4]);
            }
        }
    }

    /* make our own stubs/trampoline pages executable */
    uint64_t sp0 = (uint64_t)g_stubs & ~0xFFFULL;
    uint64_t sp1 = ((uint64_t)g_stubs + sizeof(g_stubs) - 1) & ~0xFFFULL;
    for (uint64_t pg = sp0; pg <= sp1; pg += 0x1000)
        kernel_set_vmem_protection(pid, (intptr_t)pg, 0x1000, 7);

    for (int i = 0; i < NHOOKS; ++i) {
        if (!sel[i]) { hlog("[%s] skipped (mask)", kName[i]); continue; }
        uint64_t entry = g_base + kOff[i];
        uint64_t page = entry & ~0xFFFULL;
        int L = kLen[i];
        int p0 = kernel_get_vmem_protection(pid, (intptr_t)page, 0x1000);
        if (p0 != 7) kernel_set_vmem_protection(pid, (intptr_t)page, 0x1000, 7);
        int p1 = kernel_get_vmem_protection(pid, (intptr_t)page, 0x1000);

        unsigned char orig[13];
        memcpy(orig, (const void *)entry, (size_t)L);
        if (memcmp(orig, kExpect[i], (size_t)L) != 0) {
            hlog("[%s] unexpected bytes at %#llx (%02x %02x %02x %02x..) - skip", kName[i], (unsigned long long)entry,
                 orig[0], orig[1], orig[2], orig[3]);
            continue;
        }

        /* trampoline */
        unsigned char *t = g_tramp[i];
        int tl = 0;
        if (i == 4) {
            /* cmp byte [rdi+0x1e4],0 ; je entry+0x17 ; test sil,sil ; jne entry+0x17 ; (entry+12: jne +9) ; ...
             * The trampoline lives ~20 GB away from the eboot (> +-2 GB!), so NO rel32 jumps:
             *   cmp [rdi+0x1e4], 0
             *   jne .notzero            ; 75 0c  (skip the 12-byte abs jmp)
             *   mov rax, entry+0x17 ; jmp rax   (je taken path: flags not needed there)
             * .notzero:
             *   test sil, sil
             *   mov rax, entry+12 ; jmp rax     (flags preserved; entry+12 = jne +9 uses them) */
            memcpy(t, orig, 7); tl = 7;
            t[tl++] = 0x75; t[tl++] = 0x0C;
            emit_abs_jmp(t + tl, entry + 0x17); tl += 12;
            t[tl++] = 0x40; t[tl++] = 0x84; t[tl++] = 0xF6;
            emit_abs_jmp(t + tl, entry + 12); tl += 12;
        } else {
            memcpy(t, orig, (size_t)L); tl = L;
            emit_abs_jmp(t + tl, entry + (uint64_t)L); tl += 12;
        }
        uint64_t tpage = (uint64_t)t & ~0xFFFULL;
        kernel_set_vmem_protection(pid, (intptr_t)tpage, 0x1000, 7);
        __builtin___clear_cache((char *)t, (char *)t + tl);

        /* stub */
        unsigned char *s = g_stubs[i];
        int sl = build_stub(s, (uint32_t)i, (uint64_t)&log_generic, (uint64_t)t);
        if (sl > STUB_SLOT) { hlog("[%s] stub size %d > slot %d - abort", kName[i], sl, STUB_SLOT); return 1; }
        __builtin___clear_cache((char *)s, (char *)s + sl);

        /* patch entry */
        unsigned char patch[13];
        emit_abs_jmp(patch, (uint64_t)s);
        for (int k = 12; k < L; ++k) patch[k] = 0x90;
        memcpy((void *)entry, patch, (size_t)L);
        __builtin___clear_cache((char *)entry, (char *)entry + L);
        hlog("[%s] entry %#llx prot %d->%d L=%d -> stub %#llx tramp %#llx (tlen %d slen %d)",
             kName[i], (unsigned long long)entry, p0, p1, L, (unsigned long long)s, (unsigned long long)t, tl, sl);
    }
    hlog("=== ttpc_hook v3 installed");
    return 0;
}
