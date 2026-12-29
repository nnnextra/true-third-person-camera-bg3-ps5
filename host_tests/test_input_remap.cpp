// Host test: controller input remap decisions (upstream HandleCameraInput / PitchControl emulation)
#include "camera_math.h"
#include <cstdio>

static int fails = 0;
static void chk(bool c, const char *m) { if (!c) { printf("FAIL %s\n", m); fails++; } }

int main()
{
    const unsigned FLAG_COMBAT = 1u, FLAG_TACTICAL = 4u;
    // IsPitchUnlockedForMode (upstream CanAdjustPitch(GetCurrentCameraMode(flags)))
    chk(ttpc::IsPitchUnlockedForMode(0, true, true), "exploration unlocked");
    chk(ttpc::IsPitchUnlockedForMode(FLAG_TACTICAL, true, true), "exploration+tactical unlocked");
    chk(ttpc::IsPitchUnlockedForMode(FLAG_COMBAT, true, true), "combat + immersive -> treated as exploration (unlocked)");
    chk(!ttpc::IsPitchUnlockedForMode(FLAG_COMBAT, false, true), "combat non-immersive locked");
    chk(!ttpc::IsPitchUnlockedForMode(FLAG_COMBAT | FLAG_TACTICAL, true, true), "combat+tactical locked");
    chk(!ttpc::IsPitchUnlockedForMode(0, true, false), "pitch_unlock=0 locked");

    // ShouldCancelNativeTriggerZoom(closeView, triggerPitch, l3Held, vanillaFar, flags, immersive, pitchUnlock, axis)
    chk(ttpc::ShouldCancelNativeTriggerZoom(false, true, false, false, 0, true, true, -1.0f), "far view + trigger -> cancel native zoom");
    chk(ttpc::ShouldCancelNativeTriggerZoom(false, true, false, false, 0, true, true, 0.5f), "L2 direction cancels too");
    chk(!ttpc::ShouldCancelNativeTriggerZoom(false, true, false, false, 0, true, true, 0.04f), "below trigger deadzone no cancel");
    chk(!ttpc::ShouldCancelNativeTriggerZoom(true, true, false, false, 0, true, true, -1.0f), "close view uses zoom_lock instead");
    chk(!ttpc::ShouldCancelNativeTriggerZoom(false, true, true, false, 0, true, true, -1.0f), "L3 held -> triggers zoom");
    chk(!ttpc::ShouldCancelNativeTriggerZoom(false, true, false, true, 0, true, true, -1.0f), "vanilla far camera untouched");
    chk(!ttpc::ShouldCancelNativeTriggerZoom(false, true, false, false, FLAG_COMBAT, false, true, -1.0f), "locked pitch (combat non-immersive) -> native zoom kept");
    chk(ttpc::ShouldCancelNativeTriggerZoom(false, true, false, false, FLAG_COMBAT, true, true, -1.0f), "immersive combat follows exploration unlock");
    chk(!ttpc::ShouldCancelNativeTriggerZoom(false, false, false, false, 0, true, true, -1.0f), "trigger_pitch=0 keeps native zoom");
    printf(fails ? "RESULT: %d FAILURES\n" : "RESULT: ALL PASS (input remap: unlock matrix + trigger zoom cancel matrix)\n", fails);
    return fails ? 1 : 0;
}
