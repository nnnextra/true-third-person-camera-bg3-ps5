# bg3-ps5-camera — BG3 camera native layer for PS5 (PPSA14002 v01.800.905)

Scaffold for the camera-specific reusable layer. Not extracted yet — the implementation currently lives in
`ps5/ttpc/main.cpp`; this package documents the boundary and will receive the moved code (no behaviour change):

- Versioned offset/struct table for `PPSA14002` v01.800.905:
  `CameraObject` (0x18 root, 0x24 desired root, 0x48 unkRootB, 0x54 currentZoomA, 0x58 currentZoomB, 0x5C desiredZoom,
  0x64/0x68 collision-limited pair, 0x70..0x78 rotation, 0xA8 flags, 0x15C position zoom `prevZoom_15C`, 0x160 current
  zoom, 0x164 current pitch, 0xC4..0xCC ground pivot), `CameraDefinition` (offsets +0x98 vs PC: FOV 0x84/0x88, min/max
  zoom 0x2C/0x28, offsets 0x64/0x68, pitch speeds 0x48/0xF0/0xF4 ...), `GameCameraBehavior` (`ecl::Character` slots).
- Hook sites: `UpdateCamera 0x38b22d0`, `CalculateCameraPitch 0x38e1210`, camera input remap site, after-zoom cave
  `0x38ba9c1`, `SetDefaultZoom 0x387d5c0`, camera query helper `0x38c3bd0`.
- Native camera query sweep (`hook_cam_query` caches context pointers; `native_floor_query()` does a downward sweep and
  returns the contact point = real floor height, a PS5 `GetFloorLevel` equivalent) and the iterative floor-clip helper
  `far_floor_clip_update` / `floor_clip_zoom_at` (upstream AdjustCameraZoomForPitch logic).

See `docs/PORT_STATUS.md` (v0.98–v1.06 entries) and `docs/GATE1_FINDINGS.md` for the reverse-engineering evidence.
License: GPL-3.0-or-later (derived from True Third-Person Camera / Native Camera Tweaks, GPL-3.0).
