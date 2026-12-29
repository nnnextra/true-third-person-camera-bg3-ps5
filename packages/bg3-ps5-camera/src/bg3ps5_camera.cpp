// bg3-ps5-camera: implementation (GPL-3.0-or-later).
#include "bg3ps5_camera.h"
#include "ps5kit_mem.h"
#include "../../../core/camera_math.h"

typedef void *(*ttpc_cam_query_fn)(void *out, void *a2, void *a3, const float *p_from, const float *p_to, uint8_t flag, float radius);
static uint64_t g_cam_query_tramp = 0;
static void *g_cam_query_a2 = 0;
static void *g_cam_query_a3 = 0;

extern "C" void ttpc_cam_set_query_trampoline(void *tramp) { g_cam_query_tramp = (uint64_t)tramp; }

extern "C" void *ttpc_cam_hook_query(void *out, void *a2, void *a3, const float *p_from, const float *p_to, uint8_t flag, float radius)
{
    if (MAX_PLAUSIBLE_PTR((uint64_t)a2) && MAX_PLAUSIBLE_PTR((uint64_t)a3)) { g_cam_query_a2 = a2; g_cam_query_a3 = a3; }
    return ((ttpc_cam_query_fn)g_cam_query_tramp)(out, a2, a3, p_from, p_to, flag, radius);
}

extern "C" int ttpc_cam_floor_query(float x, float y_top, float z, float depth, float radius, float *out_floor_y)
{
    if (!g_cam_query_tramp || !g_cam_query_a2 || !g_cam_query_a3) return 0;
    if (!(x > -100000.f && x < 100000.f) || !(z > -100000.f && z < 100000.f)) return 0;
    if (!(y_top > -10000.f && y_top < 10000.f)) return 0;
    if (!(depth > 0.1f && depth < 500.f)) return 0;
    const float from[3] = { x, y_top, z };
    const float to[3] = { 0.f, -depth, 0.f };
    unsigned char out[0x40];
    memset(out, 0, sizeof(out));
    ((ttpc_cam_query_fn)g_cam_query_tramp)(out, g_cam_query_a2, g_cam_query_a3, from, to, 1, radius);
    float o[8];
    memcpy(o, out, sizeof(o));
    if (!(o[6] >= 0.f && o[6] <= 1.0001f)) return 0; /* no hit (0x7f7fffff) */
    if (!(o[1] > 0.2f)) return 0;                    /* require an upward-facing surface */
    if (fabsf(o[3] - x) > 0.6f || fabsf(o[5] - z) > 0.6f) return 0; /* hit must be on the swept column */
    if (!(o[4] > y_top - depth - 0.5f && o[4] <= y_top + 0.5f)) return 0;
    *out_floor_y = o[4];
    return 1;
}

extern "C" void ttpc_cam_floor_clip_at(uint64_t cam, float z0, ttpc_cam_floor_clip_t *res)
{
    const float minZoom = 0.5f, floorOffset = 0.1f, step = 0.01f;
    res->z = z0; res->floor_y = 0.f; res->src = 0; res->iters = 0; res->clipped = 0;
    if (!(z0 > 0.05f && z0 < 500.f)) return;
    float root[3], rot[3];
    rdvec3(cam + CAM_UNK_ROOT_B, root);
    rdvec3(cam + 0x70ULL, rot);
    if (!(root[0] > -100000.f && root[0] < 100000.f) || !(root[1] > -10000.f && root[1] < 10000.f) ||
        !(root[2] > -100000.f && root[2] < 100000.f)) return;
    /* validate the rotation vector by its L2 norm */
    const float rl2 = rot[0] * rot[0] + rot[1] * rot[1] + rot[2] * rot[2];
    if (!(rl2 > 0.25f && rl2 < 2.25f)) return;
    float z = z0;
    int used = 0, src = 0;
    float floorY = 0.f;
    for (int iter = 0; iter < 950; ++iter) {
        used = iter + 1;
        const float cx = root[0] + rot[0] * z;
        const float cy = root[1] + rot[1] * z;
        const float cz = root[2] + rot[2] * z;
        float f = 0.f;
        /* always sweep DOWN from above both the candidate camera and the character root: the first upward hit is
         * the standing surface at the candidate XZ (even when the candidate itself is deep under the floor) */
        const float qtop = (cy > root[1] ? cy : root[1]) + 0.02f;
        if (ttpc_cam_floor_query(cx, qtop, cz, 120.f, 0.05f, &f)) {
            src = 1;
        } else {
            break; /* no floor reported (void / floor above root) -> stop clipping */
        }
        if (cy >= f + floorOffset) break; /* camera is clear of the floor at this zoom */
        floorY = f;
        if (z <= minZoom) { z = minZoom; break; }
        if (rot[1] > 1e-4f) break; /* under floor while the camera rises with zoom: shrinking cannot help */
        const float nz = ttpc::FloorClipNextZoom(z, root[1], rot[1], f, floorOffset, minZoom, step);
        if (!(nz < z - 1e-5f)) break;
        z = nz;
        if (z <= minZoom) break;
    }
    res->z = z; res->floor_y = floorY; res->src = src; res->iters = used;
    res->clipped = (z < z0 - 1e-4f) ? 1 : 0;
}
