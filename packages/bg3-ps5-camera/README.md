# bg3-ps5-camera — BG3 camera native layer for PS5 (PPSA14002 v01.800.905)

Extracted from ttpc-ps5 in v1.08 (behaviour unchanged). GPL-3.0-or-later (derived from True Third-Person Camera /
Native Camera Tweaks, GPL-3.0).

- `include/bg3ps5_camera.h` — versioned offset table for `PPSA14002` v01.800.905:
  hook entries (`OFF_UPDATE_CAMERA 0x38b22d0`, `OFF_DEFAULT_PITCH 0x38e1210`, `OFF_SET_DEFAULT_ZOOM 0x387d5c0`,
  `OFF_CAM_QUERY 0x38c3bd0`), `CameraObject` offsets (root 0x18 / desired 0x24 / unkRootB 0x48, zoom 0x54/0x58/0x5C,
  collision pair 0x64/0x68, rotation 0x70, flags 0xA8, position zoom 0x15C, current zoom 0x160, pitch 0x164),
  `CameraDefinition` field offsets (base = singleton + DEF_EXP 0x834 / DEF_COMBAT 0x9C8 / DEF_ALT 0xCF0), and the API.
- `src/bg3ps5_camera.cpp` — `ttpc_cam_hook_query` (hooks native camera query helper, caches filter/world context),
  `ttpc_cam_floor_query` (downward sphere sweep = PS5 `GetFloorLevel` equivalent; needs the query trampoline set via
  `ttpc_cam_set_query_trampoline`), `ttpc_cam_floor_clip_at` (iterative AdjustCameraZoomForPitch zoom clip; uses
  `ttpc::FloorClipNextZoom` from `core/camera_math.h`).
- Depends on `packages/ps5-mod-kit/include/ps5kit_mem.h` and `core/camera_math.h`.
- Offsets are tied to this game version — re-verify on any game update. See `docs/PORT_STATUS.md` (v0.98–v1.06) and
  `docs/GATE1_FINDINGS.md` for how they were derived.
