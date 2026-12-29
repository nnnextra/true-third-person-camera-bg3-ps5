/*
 * Host test (x86-64 Linux, run in the SDK container) for the register-preserving
 * asm stub built by ttpc_hook's build_stub(). Verifies:
 *   - stub calls the logger with idx and a1..a5 (rdi..r8) intact
 *   - logger observes correct SysV stack alignment (rsp % 16 == 8 on entry)
 *   - all six integer args (rdi..r9), xmm0 and xmm1 arrive at the original function intact
 *   - the original function's return value (int + float/xmm0) comes back to the caller
 *   - repeated calls work (stack balanced, no accumulation)
 * The target's prologue matches the 12 bytes at eboot 0x38b22d0.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static void w32(unsigned char *p, uint32_t v) { memcpy(p, &v, 4); }
static void w64(unsigned char *p, uint64_t v) { memcpy(p, &v, 8); }

static int build_stub(unsigned char *p, uint32_t idx, uint64_t logger, uint64_t tramp)
{
    int o = 0;
    p[o++] = 0x57; p[o++] = 0x56; p[o++] = 0x52; p[o++] = 0x51;
    p[o++] = 0x41; p[o++] = 0x50; p[o++] = 0x41; p[o++] = 0x51; p[o++] = 0x41; p[o++] = 0x52; p[o++] = 0x41; p[o++] = 0x53;
    /* sub rsp, 136 */
    p[o++] = 0x48; p[o++] = 0x81; p[o++] = 0xEC; p[o++] = 0x88; p[o++] = 0x00; p[o++] = 0x00; p[o++] = 0x00;
    for (int i = 0; i < 8; ++i) {
        p[o++] = 0xF3; p[o++] = 0x0F; p[o++] = 0x7F; p[o++] = (unsigned char)(0x44 + (i << 3)); p[o++] = 0x24; p[o++] = (unsigned char)(i * 16);
    }
    p[o++] = 0xBF; w32(p + o, idx); o += 4;
    p[o++] = 0x48; p[o++] = 0x8B; p[o++] = 0xB4; p[o++] = 0x24; w32(p + o, 192); o += 4;
    p[o++] = 0x48; p[o++] = 0x8B; p[o++] = 0x94; p[o++] = 0x24; w32(p + o, 184); o += 4;
    p[o++] = 0x48; p[o++] = 0x8B; p[o++] = 0x8C; p[o++] = 0x24; w32(p + o, 176); o += 4;
    p[o++] = 0x4C; p[o++] = 0x8B; p[o++] = 0x84; p[o++] = 0x24; w32(p + o, 168); o += 4;
    p[o++] = 0x4C; p[o++] = 0x8B; p[o++] = 0x8C; p[o++] = 0x24; w32(p + o, 160); o += 4;
    p[o++] = 0x48; p[o++] = 0xB8; w64(p + o, logger); o += 8; p[o++] = 0xFF; p[o++] = 0xD0;
    for (int i = 0; i < 8; ++i) {
        p[o++] = 0xF3; p[o++] = 0x0F; p[o++] = 0x6F; p[o++] = (unsigned char)(0x44 + (i << 3)); p[o++] = 0x24; p[o++] = (unsigned char)(i * 16);
    }
    p[o++] = 0x48; p[o++] = 0x81; p[o++] = 0xC4; p[o++] = 0x88; p[o++] = 0x00; p[o++] = 0x00; p[o++] = 0x00;
    p[o++] = 0x41; p[o++] = 0x5B; p[o++] = 0x41; p[o++] = 0x5A; p[o++] = 0x41; p[o++] = 0x59; p[o++] = 0x41; p[o++] = 0x58;
    p[o++] = 0x59; p[o++] = 0x5A; p[o++] = 0x5E; p[o++] = 0x5F;
    p[o++] = 0xFF; p[o++] = 0x25; w32(p + o, 0); o += 4; w64(p + o, tramp); o += 8;
    return o;
}

static void emit_abs_jmp(unsigned char *p, uint64_t target)
{
    p[0] = 0x48; p[1] = 0xB8; w64(p + 2, target); p[10] = 0xFF; p[11] = 0xE0;
}

/* ---- captured state ---- */
volatile uint64_t g_logger_rsp = 0;
volatile int64_t g_log_idx = -1;
volatile uint64_t g_log_args[5];
volatile uint64_t g_tgt_args[6];
volatile uint8_t g_tgt_xmm[32];
volatile int g_target_calls = 0;
volatile int g_logger_calls = 0;

__attribute__((used)) void real_logger(int idx, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5)
{
    g_log_idx = idx;
    g_log_args[0] = a1; g_log_args[1] = a2; g_log_args[2] = a3; g_log_args[3] = a4; g_log_args[4] = a5;
    g_logger_calls++;
}

__attribute__((naked)) void logger_entry(void)
{
    __asm__ volatile(
        "mov %rsp, g_logger_rsp(%rip)\n"
        "jmp real_logger\n");
}

__attribute__((naked)) void target_fn(void)
{
    __asm__ volatile(
        "push %rbp\n mov %rsp,%rbp\n push %r15\n push %r14\n push %r13\n push %r12\n"
        "mov %rdi, g_tgt_args+0(%rip)\n"
        "mov %rsi, g_tgt_args+8(%rip)\n"
        "mov %rdx, g_tgt_args+16(%rip)\n"
        "mov %rcx, g_tgt_args+24(%rip)\n"
        "mov %r8,  g_tgt_args+32(%rip)\n"
        "mov %r9,  g_tgt_args+40(%rip)\n"
        "movdqu %xmm0, g_tgt_xmm+0(%rip)\n"
        "movdqu %xmm1, g_tgt_xmm+16(%rip)\n"
        "mov %rdi, %rax\n add %rsi, %rax\n add %rdx, %rax\n add %rcx, %rax\n add %r8, %rax\n add %r9, %rax\n"
        "mov $0x40490fdb, %r10d\n movd %r10d, %xmm0\n" /* float pi in xmm0 return */
        "lea -32(%rbp), %rsp\n pop %r12\n pop %r13\n pop %r14\n pop %r15\n pop %rbp\n ret\n");
}

static volatile uint64_t g_stub_ptr = 0;
static volatile uint64_t g_ret_rax = 0;
static volatile uint32_t g_ret_xmm = 0;

/* Called as C fn with 6 ints + 2 doubles -> rdi..r9, xmm0, xmm1; forwards untouched to the stub. */
__attribute__((naked)) uint64_t call_capture(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, uint64_t a6, double d0, double d1)
{
    __asm__ volatile(
        "sub $8, %%rsp\n"
        "mov g_stub_ptr(%%rip), %%rax\n"
        "call *%%rax\n"
        "mov %%rax, g_ret_rax(%%rip)\n"
        "movd %%xmm0, g_ret_xmm(%%rip)\n"
        "add $8, %%rsp\n"
        "xor %%eax, %%eax\n"
        "ret\n" ::: "memory");
}

static int fails = 0;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

#define NH 5
#define STUB_SLOT 256

int main(void)
{
    unsigned char *page = mmap(NULL, 0x4000, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (page == MAP_FAILED) { perror("mmap"); return 2; }
    static const unsigned char expect[12] = {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54};
    CHECK(memcmp((const void *)target_fn, expect, 12) == 0, "target prologue mismatch");

    unsigned char *tramps[NH], *stubs[NH];
    for (int i = 0; i < NH; ++i) {
        tramps[i] = page + i * 64;            /* 64-byte slots like g_tramp[NHOOKS][64] */
        stubs[i]  = page + 0x400 + i * STUB_SLOT; /* 256-byte slots like g_stubs[NHOOKS][STUB_SLOT] */
        memcpy(tramps[i], (const void *)target_fn, 12);
        emit_abs_jmp(tramps[i] + 12, (uint64_t)target_fn + 12);
        int slen = build_stub(stubs[i], (uint32_t)i, (uint64_t)&logger_entry, (uint64_t)tramps[i]);
        CHECK(slen <= STUB_SLOT, "stub %d length %d > slot %d", i, slen, STUB_SLOT);
        printf("stub[%d] @ %p len=%d (slot %d) tramp=%p\n", i, (void *)stubs[i], slen, STUB_SLOT, (void *)tramps[i]);
    }
    __builtin___clear_cache((char *)page, (char *)page + 0x4000);

    for (int iter = 0; iter < NH; ++iter) {
        for (int which = 0; which < NH; ++which) {
            g_stub_ptr = (uint64_t)stubs[which];
            uint64_t a1 = 0x1111111111111111ULL + (uint64_t)iter * 16 + (uint64_t)which;
            uint64_t a2 = 0x2222222222222222ULL + (uint64_t)which;
            uint64_t a3 = 0x3333333333333333ULL + (uint64_t)which;
            uint64_t a4 = 0x4444444444444444ULL + (uint64_t)which;
            uint64_t a5 = 0x5555555555555555ULL + (uint64_t)which;
            uint64_t a6 = 0x6666666666666666ULL + (uint64_t)which;
            g_logger_rsp = 0; g_log_idx = -1;
            g_ret_rax = 0; g_ret_xmm = 0;
            int lc0 = g_logger_calls;
            call_capture(a1, a2, a3, a4, a5, a6, 1.5, 2.5);
            uint64_t ret = g_ret_rax; uint32_t fb = g_ret_xmm;
            CHECK(g_log_idx == which, "iter %d stub %d: logger idx=%ld", iter, which, (long)g_log_idx);
            CHECK(g_logger_calls == lc0 + 1, "iter %d stub %d: logger not called exactly once", iter, which);
            CHECK((g_logger_rsp & 0xF) == 8, "iter %d stub %d: logger rsp%%16=%llu (want 8)", iter, which, (unsigned long long)(g_logger_rsp & 0xF));
            CHECK(g_tgt_xmm[0] == 0 && g_tgt_xmm[6] == 0xf8 && g_tgt_xmm[7] == 0x3f, "iter %d stub %d: xmm0 not 1.5", iter, which);
            CHECK(g_tgt_xmm[16] == 0 && g_tgt_xmm[22] == 0x04 && g_tgt_xmm[23] == 0x40, "iter %d stub %d: xmm1 not 2.5", iter, which);
            CHECK(g_tgt_args[0] == a1 && g_tgt_args[1] == a2 && g_tgt_args[2] == a3 && g_tgt_args[3] == a4,
                  "iter %d stub %d: target rdi..rcx mismatch", iter, which);
            CHECK(g_log_args[0] == a1 && g_log_args[1] == a2 && g_log_args[2] == a3 && g_log_args[3] == a4,
                  "iter %d stub %d: logger a1..a4 mismatch", iter, which);
            CHECK(g_tgt_args[4] == a5 && g_tgt_args[5] == a6, "iter %d stub %d: target r8/r9 mismatch", iter, which);
            CHECK(g_log_args[4] == a5, "iter %d stub %d: logger a5(%#llx) != r8(%#llx)", iter, which,
                  (unsigned long long)g_log_args[4], (unsigned long long)g_tgt_args[4]);
            uint64_t want_sum = a1 + a2 + a3 + a4 + a5 + a6;
            CHECK(ret == want_sum, "iter %d stub %d: int return %#llx != %#llx", iter, which, (unsigned long long)ret, (unsigned long long)want_sum);
            float fret; memcpy(&fret, &fb, 4);
            CHECK(fret > 3.14159f && fret < 3.14160f, "iter %d stub %d: float return %.6f (want pi)", iter, which, fret);
            if (iter == 0)
                printf("iter %d stub %d: idx=%ld a1=%#llx a5=%#llx a6=%#llx log5=%#llx ret=%#llx float=%.5f logger_rsp%%16=%llu -> OK\n",
                       iter, which, (long)g_log_idx, (unsigned long long)a1, (unsigned long long)a5, (unsigned long long)a6,
                       (unsigned long long)g_log_args[4], (unsigned long long)ret, fret, (unsigned long long)(g_logger_rsp & 0xF));
        }
    }
    printf(fails ? "RESULT: %d FAILURES\n" : "RESULT: ALL PASS (%d stubs x %d rounds)\n", fails, NH, NH);
    return fails ? 1 : 0;
}
