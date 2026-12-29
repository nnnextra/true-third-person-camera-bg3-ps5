// TTPC-PS5 core: pure math/state helpers for the native ScriptExtender bridge (Stage 2).
// Mirrors BootstrapClient.lua recenter/focus helpers:
//   kRecenterHeightOffset = 0.75, kRecenterDriftThreshold = 0.3, kRecenterWindowMs = 500, kRecenterMaxWindowMs = 3000.
// Header-only, no OS dependencies: host tests + PS5 payload SDK.
#pragma once

#include <math.h>

namespace ttpc {

constexpr float kRecenterHeightOffset = 0.75f;
constexpr float kRecenterDriftThreshold = 0.3f;
constexpr double kRecenterWindowMs = 500.0;
constexpr double kRecenterMaxWindowMs = 3000.0;

// BootstrapClient.lua TargetHasDrifted: compare behavior.TargetDestination with trigger.Transform.Translate + 0.75 m.
inline bool TargetHasDrifted(const float dest[3], const float trigger_pos[3], float height_offset = kRecenterHeightOffset,
                             float threshold = kRecenterDriftThreshold)
{
    if (!dest || !trigger_pos) return true;
    const float dx = dest[0] - trigger_pos[0];
    const float dy = dest[1] - (trigger_pos[1] + height_offset);
    const float dz = dest[2] - trigger_pos[2];
    return (dx * dx + dy * dy + dz * dz) > (threshold * threshold);
}

// BootstrapClient.lua DoRecenter: target = trigger position + 0.75 m; write TargetDestination and TargetCurrent.
inline void RecenterTarget(const float trigger_pos[3], float out_destination[3], float out_current[3],
                           float height_offset = kRecenterHeightOffset)
{
    if (!trigger_pos) return;
    if (out_destination) {
        out_destination[0] = trigger_pos[0];
        out_destination[1] = trigger_pos[1] + height_offset;
        out_destination[2] = trigger_pos[2];
    }
    if (out_current) {
        out_current[0] = trigger_pos[0];
        out_current[1] = trigger_pos[1] + height_offset;
        out_current[2] = trigger_pos[2];
    }
}

// BootstrapClient.lua action-phase window completion:
//   actionFinished = sawInputLock && inputActive
//   timedOut = elapsed >= 3000 ms || (!sawInputLock && elapsed >= 500 ms)
inline bool ActionRecenterFinished(bool saw_input_lock, bool input_active, double elapsed_ms)
{
    if (saw_input_lock && input_active) return true;
    if (elapsed_ms >= kRecenterMaxWindowMs) return true;
    if (!saw_input_lock && elapsed_ms >= kRecenterWindowMs) return true;
    return false;
}

} // namespace ttpc
