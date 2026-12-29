/*
 * ps5-mod-kit minimal example: hook UpdateCamera (PPSA14002 v01.800.905) and log the camera root height.
 *
 * What it demonstrates:
 *   - resolving the eboot base with the SDK kernel API
 *   - making the target code page writable (kernel_set_vmem_protection)
 *   - the trampoline pattern with ps5kit_hook.h:
 *       1. verify the 12-byte prologue we are about to overwrite (never patch blindly)
 *       2. copy those 12 bytes into a trampoline buffer + append a jump back to entry+12
 *       3. overwrite the entry with a 12-byte absolute jump to our wrapper
 *       4. wrapper calls the trampoline so the original function still runs
 *   - camera object = *(void**)((char*)ctx + 0x30); desired root Y = *(float*)(cam + 0x24 + 4)
 *
 * Build (from the repo root, inside the SDK container):
 *   ./scripts/sdk-build.sh make -C packages/ps5-mod-kit/examples/updatecamera_log
 * Deploy:
 *   ./scripts/ps5.sh put <console-ip> packages/ps5-mod-kit/examples/updatecamera_log/out/example_updatecamera.elf /data/example_updatecamera.elf
 *   python3 scripts/ps5ctl.py inject /data/example_updatecamera.elf   # game must be running; relaunch to unload
 * Log: /data/ttpc_example.log (FTP)
 *
 * GPL-3.0-or-later. Offsets are for PPSA14002 v01.800.905 ONLY — re-verify after any game update.
 */
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <ps5/kernel.h>

#include "ps5kit_hook.h"
#include "ps5kit_mem.h"

/* Offsets used by this example (the full camera offset table lives in the sibling bg3-ps5-camera package).
 * PPSA14002 v01.800.905 ONLY — re-verify after any game update. */
#define EXAMPLE_OFF_UPDATE_CAMERA 0x38B22D0ULL
#define EXAMPLE_CAM_DESIRED_ROOT  0x24ULL /* CameraObject: Vector3 desiredCameraRootPos */
#define EXAMPLE_CAM_DESIRED_ZOOM  0x5CULL /* CameraObject: float desiredZoom */

static int g_log_fd = -1;
static void elog(const char *fmt, ...)
{
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (n > 0 && g_log_fd >= 0) { ssize_t w = write(g_log_fd, line, (size_t)n); (void)w; }
}

typedef void (*updatecam_fn)(uint64_t a1, uint64_t a2, uint64_t a3, void *ctx);
static updatecam_fn g_tramp_update = 0;
static unsigned char g_tramp_buf[32] __attribute__((aligned(64)));
static volatile uint64_t g_calls = 0;

static void hook_update_camera(uint64_t a1, uint64_t a2, uint64_t a3, void *ctx)
{
    const uint64_t n = __sync_add_and_fetch(&g_calls, 1);
    if ((n % 120) == 1) { /* ~2x per second at 60 fps */
        uint64_t cam = 0;
        if (ctx) memcpy(&cam, (const char *)ctx + 0x30, 8);
        elog("UpdateCamera #%llu: cam=%#llx desiredRoot=(%.2f,%.2f,%.2f) desiredZoom=%.2f\n",
             (unsigned long long)n, (unsigned long long)cam,
             (double)(cam ? rdf(cam + EXAMPLE_CAM_DESIRED_ROOT) : 0.f),
             (double)(cam ? rdf(cam + EXAMPLE_CAM_DESIRED_ROOT + 4) : 0.f),
             (double)(cam ? rdf(cam + EXAMPLE_CAM_DESIRED_ROOT + 8) : 0.f),
             (double)(cam ? rdf(cam + EXAMPLE_CAM_DESIRED_ZOOM) : 0.f));
    }
    g_tramp_update(a1, a2, a3, ctx); /* always run the original function */
}

int main(void)
{
    const int pid = (int)getpid();
    g_log_fd = open("/data/ttpc_example.log", O_WRONLY | O_CREAT | O_APPEND, 0666);
    elog("=== example_updatecamera start pid=%d\n", pid);

    uint32_t handle = 0;
    if (kernel_dynlib_handle(pid, "eboot.bin", &handle) != 0) { elog("eboot not found\n"); return 1; }
    const uint64_t base = (uint64_t)kernel_dynlib_mapbase_addr(pid, handle);
    if (base < 0x10000ULL) { elog("bad eboot base\n"); return 1; }

    const uint64_t entry = base + EXAMPLE_OFF_UPDATE_CAMERA;
    const uint64_t page = entry & ~0xFFFULL;
    const int prot0 = kernel_get_vmem_protection(pid, (intptr_t)page, 0x1000);
    if (prot0 != 7) kernel_set_vmem_protection(pid, (intptr_t)page, 0x1000, 7);

    /* UpdateCamera prologue (12 bytes): push rbp; mov rbp,rsp; push r15; push r14; push r13; push r12 */
    static const unsigned char expect[12] = {0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54};
    if (memcmp((const void *)entry, expect, 12) != 0) {
        elog("prologue mismatch at %#llx — wrong game version? aborting without patching.\n", (unsigned long long)entry);
        return 1;
    }

    memcpy(g_tramp_buf, (const void *)entry, 12);          /* 1. copy overwritten bytes */
    ps5kit_emit_abs_jmp(g_tramp_buf + 12, entry + 12);     /*    ...and jump back to entry+12 */
    g_tramp_update = (updatecam_fn)g_tramp_buf;
    __builtin___clear_cache((char *)g_tramp_buf, (char *)g_tramp_buf + 32);

    unsigned char patch[12];
    ps5kit_emit_abs_jmp(patch, (uint64_t)&hook_update_camera); /* 2. jump from entry to our wrapper */
    memcpy((void *)entry, patch, 12);
    __builtin___clear_cache((char *)entry, (char *)entry + 12);

    elog("UpdateCamera hooked: entry=%#llx tramp=%p wrapper=%p prot %d->7\n",
         (unsigned long long)entry, (void *)g_tramp_buf, (void *)&hook_update_camera, prot0);
    return 0;
}
