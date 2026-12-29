/*
 * Host harness: run the REAL eboot function 0x38e1210 (GetDefaultPitch) from a
 * fixed-address mapping, call it directly, then call it through the exact
 * ttcp_hook entry-patch + trampoline + asm-stub used for hook index 4.
 * Verifies the hook path returns the same float as the direct call.
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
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
    p[o++] = 0x48; p[o++] = 0x81; p[o++] = 0xEC; p[o++] = 0x88; p[o++] = 0x00; p[o++] = 0x00; p[o++] = 0x00;
    for (int i = 0; i < 8; ++i) { p[o++] = 0xF3; p[o++] = 0x0F; p[o++] = 0x7F; p[o++] = (unsigned char)(0x44 + (i << 3)); p[o++] = 0x24; p[o++] = (unsigned char)(i * 16); }
    p[o++] = 0xBF; w32(p + o, idx); o += 4;
    p[o++] = 0x48; p[o++] = 0x8B; p[o++] = 0xB4; p[o++] = 0x24; w32(p + o, 192); o += 4;
    p[o++] = 0x48; p[o++] = 0x8B; p[o++] = 0x94; p[o++] = 0x24; w32(p + o, 184); o += 4;
    p[o++] = 0x48; p[o++] = 0x8B; p[o++] = 0x8C; p[o++] = 0x24; w32(p + o, 176); o += 4;
    p[o++] = 0x4C; p[o++] = 0x8B; p[o++] = 0x84; p[o++] = 0x24; w32(p + o, 168); o += 4;
    p[o++] = 0x4C; p[o++] = 0x8B; p[o++] = 0x8C; p[o++] = 0x24; w32(p + o, 160); o += 4;
    p[o++] = 0x48; p[o++] = 0xB8; w64(p + o, logger); o += 8; p[o++] = 0xFF; p[o++] = 0xD0;
    for (int i = 0; i < 8; ++i) { p[o++] = 0xF3; p[o++] = 0x0F; p[o++] = 0x6F; p[o++] = (unsigned char)(0x44 + (i << 3)); p[o++] = 0x24; p[o++] = (unsigned char)(i * 16); }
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

static void *map_fixed(uint64_t addr, size_t len)
{
    void *m = mmap((void *)addr, len, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    if (m == MAP_FAILED) { perror("mmap fixed"); fprintf(stderr, "addr %#lx len %#zx\n", (unsigned long)addr, len); exit(2); }
    return m;
}

static void setf(void *base, size_t off, float v) { memcpy((char *)base + off, &v, 4); }

volatile int g_logger_calls = 0;
__attribute__((used)) void log_generic(int idx, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5)
{
    g_logger_calls++;
    printf("  [logger] idx=%d a1=%#llx a2=%#llx a3=%#llx a4=%#llx a5=%#llx\n", idx,
           (unsigned long long)a1, (unsigned long long)a2, (unsigned long long)a3, (unsigned long long)a4, (unsigned long long)a5);
}

typedef float (*fn3_t)(void *rdi, uint8_t sil, uint8_t dl);

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    /* 1. map and load the real function bytes at their file VA */
    unsigned char *code = map_fixed(0x38e1000, 0x1000);
    int fd = open("fn_38e1000.bin", O_RDONLY);
    if (fd < 0) { perror("open fn_38e1000.bin"); return 2; }
    ssize_t n = read(fd, code, 0x1000); close(fd);
    if (n != 0x1000) { fprintf(stderr, "short read %zd\n", n); return 2; }
    uint64_t entry = 0x38e1210;
    printf("entry bytes: ");
    for (int i = 0; i < 16; ++i) printf("%02x ", code[0x210 + i]);
    printf("\n");

    /* 2. globals the function reads via RIP-relative addressing */
    unsigned char *g1 = map_fixed(0x8bf0000, 0x1000);
    unsigned char *g2 = map_fixed(0x8a6a000, 0x1000);
    void *singleton = calloc(1, 0x1600);
    void *settings = calloc(1, 0x40);
    setf(settings, 0x20, 100.0f);
    memcpy(g1 + 0x98, &singleton, 8);        /* [0x8bf0098] = singleton */
    memcpy(g2 + 0x5d0, &settings, 8);        /* [0x8a6a5d0] = settings */
    g1[0x128] = 0;                            /* [0x8bf0128] = 0 */
    setf(singleton, 0x834 + 0x160, 40.71f); setf(singleton, 0x834 + 0x164, 19.05f);
    setf(singleton, 0x834 + 0x28, 32.0f);   setf(singleton, 0x834 + 0x2c, 3.5f);
    setf(singleton, 0xcf0 + 0x160, 45.80f); setf(singleton, 0xcf0 + 0x164, -3.67f);
    setf(singleton, 0xcf0 + 0x28, 19.0f);   setf(singleton, 0xcf0 + 0x2c, 17.0f);
    setf(singleton, 0xcf0 + 0x30, 19.0f);   setf(singleton, 0xcf0 + 0x34, 17.0f);
    setf(singleton, 0x9c8 + 0x160, 40.71f); setf(singleton, 0x9c8 + 0x164, 25.43f);
    setf(singleton, 0x9c8 + 0x28, 32.0f);   setf(singleton, 0x9c8 + 0x2c, 3.5f);

    /* 3. fake CameraObject (same values as the live log line) */
    unsigned char *obj = calloc(1, 0x300);
    uint32_t flags = 0x67303408; memcpy(obj + 0xA8, &flags, 4);
    setf(obj, 0x13C, 0.0f); /* mode13c = 0 (as in the crashing run) */
    setf(obj, 0x160, 10.0f); setf(obj, 0x164, 31.716f); setf(obj, 0x5C, 10.0f); setf(obj, 0x58, 10.0f);
    setf(obj, 0x1E0, 0.0f); obj[0x1E4] = 0;

    fn3_t fn = (fn3_t)entry;
    float direct = fn(obj, 1, 0);
    printf("direct call result: %.6f\n", direct);
    float direct2 = fn(obj, 0, 0);
    printf("direct call (sil=0) result: %.6f\n", direct2);

    /* 4. build the hook exactly like ttcp_hook (L=12, i==4 trampoline) */
    unsigned char *page = mmap(NULL, 0x2000, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); /* far from entry, like the plugin */
    unsigned char *tramp = page;
    unsigned char *stub = page + 0x200;
    unsigned char orig[12]; memcpy(orig, (const void *)entry, 12);
    static const unsigned char expect[12] = {0x80, 0xbf, 0xe4, 0x01, 0x00, 0x00, 0x00, 0x74, 0x0e, 0x40, 0x84, 0xf6};
    printf("orig prologue matches expect: %d\n", memcmp(orig, expect, 12) == 0);
    unsigned char *t = tramp; int tl = 0;
    memcpy(t, orig, 7); tl = 7;
    t[tl++] = 0x75; t[tl++] = 0x0C;
    emit_abs_jmp(t + tl, entry + 0x17); tl += 12;
    t[tl++] = 0x40; t[tl++] = 0x84; t[tl++] = 0xF6;
    emit_abs_jmp(t + tl, entry + 12); tl += 12;
    printf("tramp @ %p len %d (no rel32; position independent)\n", (void *)t, tl);
    printf("tramp bytes: ");
    for (int i = 0; i < tl; ++i) printf("%02x ", t[i]);
    printf("\n");
    int sl = build_stub(stub, 4, (uint64_t)&log_generic, (uint64_t)tramp);
    printf("stub @ %p len %d\n", (void *)stub, sl);
    __builtin___clear_cache((char *)page, (char *)page + 0x2000);

    unsigned char patch[12]; emit_abs_jmp(patch, (uint64_t)stub);
    memcpy((void *)entry, patch, 12);
    __builtin___clear_cache((char *)entry, (char *)entry + 12);

    g_logger_calls = 0;
    float hooked = fn(obj, 1, 0);
    printf("hooked call result: %.6f (logger calls %d, direct %.6f)\n", hooked, g_logger_calls, direct);
    float hooked2 = fn(obj, 0, 0);
    printf("hooked call (sil=0) result: %.6f (logger calls %d, direct %.6f)\n", hooked2, g_logger_calls, direct2);

    int ok = (g_logger_calls == 2) && hooked == direct && hooked2 == direct2;
    printf(ok ? "RESULT: PASS\n" : "RESULT: FAIL\n");
    return ok ? 0 : 1;
}
