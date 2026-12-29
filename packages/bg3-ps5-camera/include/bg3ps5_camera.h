// bg3-ps5-camera: BG3 camera native layer for PS5 (PPSA14002 v01.800.905), GPL-3.0-or-later.
// Part of ttpc-ps5 (GPL-3.0-or-later, derived from True Third-Person Camera / Native Camera Tweaks).
// Offsets verified against PPSA14002 v01.800.905; other game versions need re-mapping.
#pragma once
#include <stdint.h>

/* hook entry points (eboot-relative virtual addresses) */
#define OFF_UPDATE_CAMERA   0x38B22D0ULL /* CameraSystem::UpdateCamera (arg4 = ctx; cam = [ctx+0x30]) */
#define OFF_DEFAULT_PITCH   0x38E1210ULL /* CalculateCameraPitch(cam, a2, a3) */
#define OFF_SET_DEFAULT_ZOOM 0x387D5C0ULL /* SetDefaultZoom(ctx) */
#define OFF_CAM_QUERY       0x38C3BD0ULL /* camera placement/collision sweep helper (UpdateCamera calls it at 0x38b87cd/0x38b8aa5/0x38b953f/0x38b9e51) */
#define OFF_SINGLETON_SLOT  0x8BF0098ULL /* pointer slot -> camera-definition singleton */

/* camera definition slots inside the singleton (PS5 layout = PC offset + 0x98) */
#define DEF_EXP    0x834ULL
#define DEF_COMBAT 0x9C8ULL
#define DEF_B3     0xB5CULL
#define DEF_ALT    0xCF0ULL

/* CameraObject offsets (match PC) */
#define CAM_ROOT            0x18ULL
#define CAM_DESIRED_ROOT    0x24ULL
#define CAM_UNK_ROOT_A      0x3CULL
#define CAM_UNK_ROOT_B      0x48ULL /* position = [0x48] + rot(0x70) * [0x15c] (see CAM_POS_ZOOM) */
#define CAM_CURRENT_ZOOM_A  0x54ULL
#define CAM_CURRENT_ZOOM_B  0x58ULL
#define CAM_DESIRED_ZOOM    0x5CULL
#define CAM_HORIZ_PAN       0x94ULL
#define CAM_VERT_PAN        0x98ULL
#define CAM_FLAGS           0xA8ULL
#define CAM_ROTATION_SPEED  0xC0ULL
#define CAM_POS_ZOOM        0x15CULL /* prevZoom_15C: zoom actually used by the native position calc 0x38baa82 */
#define CAM_CURRENT_ZOOM    0x160ULL
#define CAM_CURRENT_PITCH   0x164ULL

/* CameraDefinition field offsets (match PC; base = singleton + DEF_*) */
#define DEF_MAX_ZOOM        0x28ULL
#define DEF_MIN_ZOOM        0x2CULL
#define DEF_ALT_MAX_ZOOM    0x30ULL
#define DEF_ALT_MIN_ZOOM    0x34ULL
#define DEF_PITCH_SPEED_A   0x48ULL
#define DEF_HORIZ_MULT      0x64ULL
#define DEF_VERT_MULT       0x68ULL
#define DEF_FOV_CLOSE       0x84ULL
#define DEF_FOV_FAR         0x88ULL
#define DEF_FOV_CLOSE_ALT   0x8CULL
#define DEF_FOV_FAR_ALT     0x90ULL
#define DEF_TACT_MIN_ZOOM   0xC8ULL
#define DEF_TACT_MAX_ZOOM   0xCCULL
#define DEF_TACTICAL_FOV    0xD0ULL
#define DEF_PITCH_SPEED_B   0xF0ULL
#define DEF_PITCH_SPEED_C   0xF4ULL

#define MAX_PLAUSIBLE_PTR(p) ((p) >= 0x10000ULL && (p) < 0x7FFF00000000ULL && ((p) & 3) == 0)

#ifdef __cplusplus
extern "C" {
#endif
/* Native camera query helper 0x38C3BD0 (rdi=out 0x30B struct: +0x00 normal, +0x0c contact point, +0x18 hit fraction
 * 0x7f7fffff=no-hit; rsi=UpdateCamera arg2 filter ctx, rdx=world obj vtable+0x78 sweep, rcx=from vec3, r8=to offset
 * (added to from inside), r9d=flag, xmm0=radius). The hook caches the two context pointers and forwards unchanged. */
void ttpc_cam_set_query_trampoline(void *tramp);
void *ttpc_cam_hook_query(void *out, void *a2, void *a3, const float *p_from, const float *p_to, uint8_t flag, float radius);

/* Real floor query (PS5 GetFloorLevel equivalent): sweeps a small sphere straight down from (x, y_top, z) through the
 * native camera query helper; returns 1 and the contact-point Y if the first accepted hit is an upward-facing surface. */
int ttpc_cam_floor_query(float x, float y_top, float z, float depth, float radius, float *out_floor_y);

typedef struct {
    float z;       /* resulting zoom (>= 0.5, never larger than z0) */
    float floor_y; /* last floor height that caused a clip */
    int src;       /* query source (1 = downward sweep) */
    int iters;     /* floor queries performed */
    int clipped;   /* 1 if z < z0 */
} ttpc_cam_floor_clip_t;

/* Upstream AdjustCameraZoomForPitch loop: starting from z0 (the zoom the engine would use this frame) step down
 * while camera position [cam+0x48] + rot[cam+0x70] * zoom is below queried floor + 0.1 m, re-querying after each
 * jump (0.01 grid via ttpc::FloorClipNextZoom). Never increases the zoom. */
void ttpc_cam_floor_clip_at(uint64_t cam, float z0, ttpc_cam_floor_clip_t *res);
#ifdef __cplusplus
}
#endif
