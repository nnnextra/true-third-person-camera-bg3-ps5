// TTPC-PS5 core: platform-independent camera math ported from True Third-Person Camera
// (upstream commit 2e7e7c1, GPL-3.0-or-later, by Relysia; based on Native Camera Tweaks by Ershin).
// No OS, STL-container or Win32 dependencies: safe to compile on host (tests) and with
// prospero-clang for the PS5 plugin.
#pragma once

#include <math.h>
#include <stdint.h>

namespace ttpc {

// tiny replacements for std:: algorithms so this header builds for the PS5 payload SDK (C headers only)
inline float Min(float a, float b) { return a < b ? a : b; }
inline float Max(float a, float b) { return a > b ? a : b; }
inline float Clamp(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float Abs(float v) { return v < 0.f ? -v : v; }

// ---------------------------------------------------------------------------------------------
// Interpolation helpers (upstream: CameraController::InterpTo)
// ---------------------------------------------------------------------------------------------
inline float InterpTo(float current, float target, float deltaTime, float interpSpeed)
{
    if (interpSpeed <= 0.f) {
        return target;
    }
    const float distance = target - current;
    if (Abs(distance) < 1e-5f) {
        return target;
    }
    const float delta = distance * Clamp(deltaTime * interpSpeed, 0.f, 1.f);
    return current + delta;
}

inline float SmoothStep(float t)
{
    return t * t * (3.0f - 2.0f * t);
}

// ---------------------------------------------------------------------------------------------
// Running ramp scaling (upstream CloseViewFraming.cpp: ScaleBySpeedRamp)
//   Positive maxima clamp the ramp from above; negative minima clamp it from below.
// ---------------------------------------------------------------------------------------------
inline float ScaleBySpeedRamp(float maxValue, float rawRamp)
{
    if (maxValue >= 0.f) {
        return Min(maxValue, rawRamp);
    }
    return Max(maxValue, -rawRamp);
}

// Running speed ramp: active above 2.6 m/s, scaled x10.
inline constexpr float kRunningSpeedThreshold = 2.6f;
inline constexpr float kRunningSpeedGain = 10.0f;

inline float RunningRampForSpeed(float speed)
{
    return speed > kRunningSpeedThreshold ? (speed - kRunningSpeedThreshold) * kRunningSpeedGain : 0.f;
}

// ---------------------------------------------------------------------------------------------
// Character height handling (upstream CloseViewFraming.cpp / CharacterStateProbes.cpp)
// ---------------------------------------------------------------------------------------------
inline constexpr float kBaselineHeightMeters = 2.09f;
inline constexpr float kTallAmplifyBase = 0.653f;
inline constexpr float kTallAmplifyExponent = 0.556f;
inline constexpr float kShortCompress = 0.32f;
inline constexpr float kMinHeightRatio = 0.80f;
inline constexpr float kMaxHeightRatio = 1.6f;

// Raw height (metres, or centimetres in 50..400) -> ratio to the 2.09 m baseline.
inline float RawHeightToRatio(float height, float baseline = kBaselineHeightMeters)
{
    if (baseline < 0.5f || baseline > 4.0f) {
        baseline = kBaselineHeightMeters;
    }
    if (height > 0.5f && height < 4.0f) {
        return height / baseline;
    } else if (height > 50.0f && height < 400.0f) {
        return (height / 100.0f) / baseline;
    }
    return 1.0f;
}

// Raw ratio -> curved ratio: tall forms amplified by a power curve, short forms compressed.
inline float ApplyHeightRatioCurve(float rawRatio)
{
    float curved;
    if (rawRatio >= 1.f) {
        curved = 1.f + kTallAmplifyBase * powf(rawRatio - 1.f, kTallAmplifyExponent);
    } else {
        curved = 1.f - (1.f - rawRatio) * kShortCompress;
    }
    return Clamp(curved, kMinHeightRatio, kMaxHeightRatio);
}

// ---------------------------------------------------------------------------------------------
// Wild-shape push (upstream CloseViewFraming.cpp: ComputeBeastPush)
// ---------------------------------------------------------------------------------------------
inline constexpr float kBeastPushThreshold = 0.85f;
inline constexpr float kBeastZoomPushScale = 4.4f;
inline constexpr float kBeastVerticalPushScale = 0.88f;

inline float ComputeBeastPush(bool isBeastForm, float heightRatio, float scale)
{
    if (!isBeastForm) {
        return 0.f;
    }
    return Max(0.f, heightRatio - kBeastPushThreshold) * scale;
}

// Elemental forms / flying planar allies: small extra height offset while moving.
inline constexpr float kElementalIdleSpeedThreshold = 0.3f;
inline constexpr float kElementalMovingOffsetAmount = 0.05f;


// ---------------------------------------------------------------------------------------------
// Controller input remap helpers (upstream HandleCameraInput / PitchControl emulation)
// ---------------------------------------------------------------------------------------------
inline constexpr float kVanillaTriggerDeadzone = 0.05f;

// upstream PitchControl.cpp CanAdjustPitch(GetCurrentCameraMode(flags)):
//   exploration / exploration-tactical unlocked; combat unlocked only in immersive mode; tactical locked.
inline bool IsPitchUnlockedForMode(unsigned flags, bool immersiveMode, bool pitchUnlockEnabled)
{
    const bool fCombat = (flags & 1u) != 0;
    const bool fTactical = (flags & 4u) != 0;
    const bool locked = (fCombat && fTactical) || (fCombat && !fTactical && !immersiveMode);
    return pitchUnlockEnabled && !locked;
}

// upstream HandleCameraInput: with pitch unlocked, the zoom triggers (L2/R2) are remapped to pitch unless
// L3 (toggle input mode) is held. On PS5 the game's zoom input event cannot be zeroed directly, so the
// native trigger zoom is cancelled in post-update while the triggers are adjusting pitch.
inline bool ShouldCancelNativeTriggerZoom(bool closeViewActive, bool triggerPitchEnabled, bool l3Held,
                                          bool vanillaFarActive, unsigned flags, bool immersiveMode,
                                          bool pitchUnlockEnabled, float triggerAxis)
{
    if (closeViewActive || !triggerPitchEnabled || l3Held || vanillaFarActive) return false;
    if (!IsPitchUnlockedForMode(flags, immersiveMode, pitchUnlockEnabled)) return false;
    return Abs(triggerAxis) > kVanillaTriggerDeadzone;
}


// ---------------------------------------------------------------------------------------------
// AfterUpdateCameraZoom emulation (upstream CameraZoomHook.cpp)
// ---------------------------------------------------------------------------------------------
// Floor-clip eased zoom: exponential ease of currentZoomA/B toward desiredZoom (tau 0.12 s).
inline float ZoomEaseAlpha(float dt, float tau)
{
    if (dt <= 0.f || tau <= 0.f) return 0.f;
    return 1.f - expf(-dt / tau);
}

// Zoom ease time constants. kCloseEnterZoomEaseTau makes the far-view -> close-view zoom-in take about as long
// as the native close-view -> far-view zoom-out spring (roughly 1 s to settle), so both toggle directions glide.
inline constexpr float kCloseFloorClipEaseTau = 0.12f;
inline constexpr float kCloseEnterZoomEaseTau = 0.28f;

// ---------------------------------------------------------------------------------------------
// Far-view floor clip (upstream CameraController::AdjustCameraZoomForPitch, PitchControl.cpp 160-202)
// Steps currentZoom down in 0.01 increments (min 0.5) from desiredZoom until
// desiredCameraRootPos.y + cameraRotation.y * zoom >= floorLevel + 0.1.
// Returns the zoom to write; *outChanged is false when the camera is already above the floor
// (caller leaves native currentZoomA/B untouched, as upstream does).
// ---------------------------------------------------------------------------------------------
inline float FarFloorClipZoom(float desiredZoom, float currentZoomB, float rootY, float rotY,
                              float floorY, bool *outChanged,
                              float minZoom = 0.5f, float floorOffset = 0.1f, float step = 0.01f)
{
    if (outChanged) *outChanged = false;
    if (!(currentZoomB > minZoom)) return currentZoomB;
    const float skipSteps = truncf((desiredZoom - currentZoomB) / step);
    float finalZoom = desiredZoom - skipSteps * step;
    int guard = 0;
    for (;;) {
        const float camY = rootY + rotY * finalZoom;
        if (camY >= floorY + floorOffset) break;
        finalZoom -= step;
        if (finalZoom < minZoom) finalZoom = minZoom;
        if (outChanged) *outChanged = true;
        if (finalZoom <= minZoom) break;
        if (++guard >= 2000) break;
    }
    return finalZoom;
}

// v1.01: single "step down" of upstream AdjustCameraZoomForPitch's do-while loop for the current floor height.
// Given a zoom z where rootY + rotY*z is below floorY + floorOffset, return the next smaller zoom to test:
// the largest 0.01-grid zoom <= z - step whose camera height clears the same floor (or minZoom). The caller
// re-queries the floor at the new candidate position and repeats, like upstream does inside its loop.
inline float FloorClipNextZoom(float z, float rootY, float rotY, float floorY, float floorOffset,
                               float minZoom = 0.5f, float step = 0.01f)
{
    float nz = z - step;
    if (rotY < -1e-4f) {
        const float zmax = (rootY - (floorY + floorOffset)) / (-rotY);
        if (zmax < nz) nz = zmax;
    }
    if (!(nz < z - 1e-5f)) nz = z - step;
    if (nz < minZoom) nz = minZoom;
    return nz;
}

// Selector-mode anchor easing: while IsSelectorModeActive, the camera anchor (desired root) is
// eased toward the game's target with a max speed of 30 m/s, ramped in over 0.5 s while the left
// stick is held, and clamped to 40 m (active) / 0 m (idle) around the locked anchor / idle pin.
inline constexpr float kAnchorMaxSpeed = 30.0f;
inline constexpr float kCursorRampTime = 0.5f;
inline constexpr float kMaxActiveAnchorDistance = 40.0f;

inline void AnchorEaseStep(float eased[3], const float target[3], const float last_locked[3],
                           float idle_pin[3], float *cursor_ramp, int *was_cursor, int cursor_active, float dt)
{
    if (!*was_cursor && cursor_active) *cursor_ramp = 0.f;
    if (*was_cursor && !cursor_active) {
        idle_pin[0] = eased[0]; idle_pin[1] = eased[1]; idle_pin[2] = eased[2];
    }
    *was_cursor = cursor_active;
    if (cursor_active) *cursor_ramp += (dt > 0.f ? dt : 0.f);
    const int ramping = cursor_active && *cursor_ramp < kCursorRampTime;
    const float rampT = ramping ? (*cursor_ramp / kCursorRampTime) : 1.f;
    const float rampEase = SmoothStep(Clamp(rampT, 0.f, 1.f));
    float dx = target[0] - eased[0], dy = target[1] - eased[1], dz = target[2] - eased[2];
    const float dist = sqrtf(dx * dx + dy * dy + dz * dz);
    const float maxStep = kAnchorMaxSpeed * rampEase * (dt > 0.f ? dt : 0.f);
    if (dist > maxStep && dist > 0.0001f) {
        const float sc = maxStep / dist;
        eased[0] += dx * sc; eased[1] += dy * sc; eased[2] += dz * sc;
    } else {
        eased[0] = target[0]; eased[1] = target[1]; eased[2] = target[2];
    }
    const float *ceiling = (cursor_active && !ramping) ? last_locked : idle_pin;
    const float maxDist = cursor_active ? (kMaxActiveAnchorDistance * rampEase) : 0.f;
    float rx = eased[0] - ceiling[0], ry = eased[1] - ceiling[1], rz = eased[2] - ceiling[2];
    const float rdist = sqrtf(rx * rx + ry * ry + rz * rz);
    if (rdist > maxDist) {
        const float sc = (rdist > 0.0001f) ? (maxDist / rdist) : 0.f;
        eased[0] = ceiling[0] + rx * sc; eased[1] = ceiling[1] + ry * sc; eased[2] = ceiling[2] + rz * sc;
    }
}

// ---------------------------------------------------------------------------------------------
// One Euro filter (upstream CameraUpdateHook.cpp)
// ---------------------------------------------------------------------------------------------
struct OneEuroFilter
{
    bool initialized = false;
    float xPrev = 0.f;
    float dxPrev = 0.f;

    static float Alpha(float cutoff, float dt)
    {
        const float tau = 1.0f / (2.0f * 3.14159265358979f * cutoff);
        return 1.0f / (1.0f + tau / dt);
    }

    float Filter(float x, float dt, float minCutoff, float beta, float dCutoff)
    {
        if (!initialized) {
            initialized = true;
            xPrev = x;
            dxPrev = 0.f;
            return x;
        }
        if (dt <= 0.f) {
            return xPrev;
        }
        const float dx = (x - xPrev) / dt;
        const float aD = Alpha(dCutoff, dt);
        dxPrev = dxPrev + aD * (dx - dxPrev);
        const float cutoff = minCutoff + beta * Abs(dxPrev);
        const float a = Alpha(cutoff, dt);
        xPrev = xPrev + a * (x - xPrev);
        return xPrev;
    }

    void Reset() { initialized = false; }
};

inline constexpr float kOneEuroMinCutoff = 2.0f;
inline constexpr float kOneEuroBeta = 0.4f;
inline constexpr float kOneEuroDCutoff = 1.0f;

// ---------------------------------------------------------------------------------------------
// Pitch / controller stick deadzone maths (upstream PitchControl.cpp / CameraController.h)
// ---------------------------------------------------------------------------------------------
inline constexpr float kVanillaDeadzone = 0.65f;
inline constexpr float kNewDeadzone = 0.15f;
inline constexpr float kPitchMinDeg = -85.f;
inline constexpr float kPitchMaxDeg = 85.f;
inline constexpr float kUnlockedPitchInitialValue = 25.f;
inline constexpr float kUnlockedPitchClampSpeed = 5.f;
inline constexpr float kUnlockedPitchFloorOffset = 0.1f;

inline float NormalizeDeadzoneValue(float inputValue, float deadzone = kNewDeadzone, float mult = 1.f, bool invert = false)
{
    if (fabsf(inputValue) <= deadzone) {
        return 0.f;
    }
    const float sign = inputValue < 0.f ? -1.f : 1.f;
    float value = sign * (fabsf(inputValue) - deadzone) * (1.f / (1.f - deadzone));
    value *= invert ? -1.f : 1.f;
    return value * mult;
}

// For yaw/rotate axis: normalise with kNewDeadzone and re-denormalise into vanilla [0.65, 1.0].
inline float AdjustInputValueForDeadzone(float inputValue, float mult = 1.f, float deadzone = kNewDeadzone)
{
    if (inputValue > deadzone) {
        const float normalizedValue = (inputValue - deadzone) * (1.f / (1.f - deadzone)) * mult;
        return normalizedValue * (1.f - kVanillaDeadzone) + kVanillaDeadzone;
    }
    return 0.f;
}

// ---------------------------------------------------------------------------------------------
// Pitch transition constants (upstream CloseViewToggle.cpp / CloseViewFraming.cpp)
// ---------------------------------------------------------------------------------------------
inline constexpr float kCloseViewCenterPitch = 8.f;
inline constexpr float kFarViewOverheadPitch = 40.f;
inline constexpr float kCombatActionPitch = 8.f;
inline constexpr float kCombatSelectorPitch = 40.f;
inline constexpr float kCombatPitchTransitionSpeed = 6.f;
inline constexpr float kCloseViewPitchTransitionSpeed = 4.f;
inline constexpr float kCombatSelectorEntryDelay = 0.4f;
inline constexpr float kCastVerticalOffset = 0.7f;
inline constexpr float kCloseViewTransitionDuration = 2.0f;
inline constexpr float kDefaultCharacterSwitchTransitionDuration = 0.7f;
inline constexpr float kCloseViewZoom = 2.5f;
inline constexpr float kFarViewZoom = 10.0f;
inline constexpr float kCloseViewFov = 40.0f;
inline constexpr float kFarViewFov = 55.0f;
inline constexpr float kExplorationFovClose = 55.0f;
inline constexpr float kExplorationHorizontalOffsetMult = 0.f;
inline constexpr float kExplorationVerticalOffsetMult = 0.8f;
inline constexpr float kCombatHorizontalOffsetMult = 0.f;
inline constexpr float kCombatVerticalOffsetMult = 0.8f;
inline constexpr float kMaxSaneZoom = 500.f;

} // namespace ttpc
