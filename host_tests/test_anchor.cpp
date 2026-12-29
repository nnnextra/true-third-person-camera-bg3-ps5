// Host test: AfterUpdateCameraZoom emulation (CameraZoomHook.cpp) - floor-clip zoom ease + selector anchor ease
#include "camera_math.h"
#include <cstdio>
#include <cmath>

static int fails = 0;
static void chk(bool c, const char *m) { if (!c) { printf("FAIL %s\n", m); fails++; } }

int main()
{
    // floor-clip eased zoom: alpha for tau=0.12
    const float a = ttpc::ZoomEaseAlpha(1.f / 60.f, 0.12f);
    chk(a > 0.1f && a < 0.25f, "alpha ~0.13 at 60 Hz");
    chk(ttpc::ZoomEaseAlpha(0.f, 0.12f) == 0.f, "dt=0 -> 0");
    float ez = 2.5f;
    for (int i = 0; i < 60; ++i) ez += (5.0f - ez) * a;
    chk(ez > 4.9f && ez < 5.0f, "after 1 s eased zoom nearly at 5.0");

    // anchor ease: idle (cursor inactive) -> eases to target at up to 30 m/s then pinned at idle pin
    float eased[3] = {0, 0, 0}, idle[3] = {0, 0, 0};
    float last[3] = {0, 0, 0};
    float ramp = 0.f; int was = 0;
    float tgt[3] = {0.1f, 0, 0}; // 10 cm target
    ttpc::AnchorEaseStep(eased, tgt, last, idle, &ramp, &was, 0, 1.f / 60.f);
    chk(fabsf(eased[0]) < 1e-6f, "inactive cursor: clamped to idle pin (0)");
    // cursor active: ramp starts at 0 -> at first frame rampEase=0 -> maxStep 0, eased stays then grows
    float t2[3] = {30.f, 0, 0}; // 30 m target
    ttpc::AnchorEaseStep(eased, t2, last, idle, &ramp, &was, 1, 1.f / 60.f);
    chk(eased[0] < 0.01f, "first active frame ramped near 0");
    // run 0.5 s ramp; should move toward target at up to 30 m/s (reaches 30 m in ~1s after ramp)
    float prev = eased[0];
    for (int i = 0; i < 60; ++i) {
        ttpc::AnchorEaseStep(eased, t2, last, idle, &ramp, &was, 1, 1.f / 60.f);
        chk(eased[0] >= prev - 1e-6f, "monotonic approach");
        prev = eased[0];
    }
    chk(eased[0] > 15.f && eased[0] <= 30.f, "moved several metres in 1 s at <=30 m/s");
    // cursor released: idle pin = last eased anchor; target beyond -> clamped to idle pin
    float t3[3] = {100.f, 0, 0};
    ttpc::AnchorEaseStep(eased, t3, last, idle, &ramp, &was, 0, 1.f / 60.f);
    chk(fabsf(eased[0] - prev) < 1e-4f, "idle: pinned at previous eased anchor");
    // active again after release: ramp restarts, ceiling is last_locked (0) so radius grows from 0
    float t4[3] = {100.f, 0, 0}; // last_locked = origin, max dist 40
    ramp = 0.f; was = 0; float e2[3] = {0, 0, 0}, idle2[3] = {0, 0, 0};
    for (int i = 0; i < 600; ++i) ttpc::AnchorEaseStep(e2, t4, last, idle2, &ramp, &was, 1, 1.f / 60.f);
    chk(e2[0] <= 40.0001f && e2[0] > 39.9f, "clamped to 40 m max active distance from last locked anchor");
    printf(fails ? "RESULT: %d FAILURES\n" : "RESULT: ALL PASS (zoom ease alpha + anchor ease speed/ramp/idle-pin/40m clamp)\n", fails);
    return fails ? 1 : 0;
}
