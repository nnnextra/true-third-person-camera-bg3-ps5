// Host-side unit tests for ttpc::core camera math (compiled with host clang++, not prospero).
// Build & run:  clang++ -std=c++17 -O2 -Wall -Wextra -I core host_tests/test_camera_math.cpp -o /tmp/ttc_core_tests && /tmp/ttc_core_tests
#include "camera_math.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

static int g_failures = 0;

#define CHECK(cond)                                                                        \
    do {                                                                                   \
        if (!(cond)) {                                                                     \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                    \
            ++g_failures;                                                                  \
        }                                                                                  \
    } while (0)

#define CHECK_NEAR(a, b, eps)                                                              \
    do {                                                                                   \
        const double _a = (a), _b = (b);                                                   \
        if (std::fabs(_a - _b) > (eps)) {                                                  \
            std::printf("FAIL %s:%d: %s (=%.6f) != %s (=%.6f) +/- %g\n", __FILE__, __LINE__, \
                        #a, _a, #b, _b, (double)(eps));                                    \
            ++g_failures;                                                                  \
        }                                                                                  \
    } while (0)

int main()
{
    using namespace ttpc;

    // --- InterpTo / SmoothStep
    CHECK_NEAR(InterpTo(0.f, 10.f, 0.1f, 4.f), 4.f, 1e-5);          // 10 * clamp(0.4)
    CHECK_NEAR(InterpTo(0.f, 10.f, 1.0f, 4.f), 10.f, 1e-5);         // clamped to 1
    CHECK_NEAR(InterpTo(5.f, 5.000001f, 0.016f, 4.f), 5.000001f, 0.f); // snap within 1e-5
    CHECK_NEAR(InterpTo(3.f, 9.f, 0.1f, 0.f), 9.f, 0.f);            // speed <= 0 -> target
    CHECK_NEAR(SmoothStep(0.5f), 0.5f, 1e-7);
    CHECK_NEAR(SmoothStep(0.25f), 0.15625f, 1e-7);

    // --- Running ramp
    CHECK_NEAR(RunningRampForSpeed(2.6f), 0.f, 0.f);
    CHECK_NEAR(RunningRampForSpeed(2.9f), 3.0f, 1e-5);
    CHECK_NEAR(ScaleBySpeedRamp(5.0f, 3.0f), 3.0f, 1e-6);            // positive max -> min()
    CHECK_NEAR(ScaleBySpeedRamp(5.0f, 9.0f), 5.0f, 1e-6);
    CHECK_NEAR(ScaleBySpeedRamp(-0.1f, 0.3f), -0.1f, 1e-6);          // negative -> max()
    CHECK_NEAR(ScaleBySpeedRamp(-0.1f, 0.05f), -0.05f, 1e-6);

    // --- Height ratio
    CHECK_NEAR(RawHeightToRatio(2.09f), 1.0f, 1e-6);
    CHECK_NEAR(RawHeightToRatio(1.50f), 1.50f / 2.09f, 1e-6);
    CHECK_NEAR(RawHeightToRatio(150.0f), 1.50f / 2.09f, 1e-6);       // centimetres
    CHECK_NEAR(RawHeightToRatio(0.1f), 1.0f, 0.f);                   // out of range
    CHECK_NEAR(RawHeightToRatio(2.09f, 0.0f), 1.0f, 1e-6);           // invalid baseline -> 2.09
    CHECK_NEAR(ApplyHeightRatioCurve(1.0f), 1.0f, 1e-7);
    // tall: 1 + 0.653 * (r-1)^0.556, clamped to 1.6
    CHECK_NEAR(ApplyHeightRatioCurve(1.5f), 1.0f + 0.653f * std::pow(0.5f, 0.556f), 1e-5);
    CHECK_NEAR(ApplyHeightRatioCurve(2.0f), 1.6f, 0.f);              // 1.653 would clamp to 1.6
    CHECK_NEAR(ApplyHeightRatioCurve(10.0f), 1.6f, 0.f);
    // short: 1 - (1-r)*0.32, clamped to 0.8
    CHECK_NEAR(ApplyHeightRatioCurve(0.5f), 1.0f - 0.5f * 0.32f, 1e-6);
    CHECK_NEAR(ApplyHeightRatioCurve(0.1f), 0.8f, 0.f);

    // --- Beast push
    CHECK_NEAR(ComputeBeastPush(false, 2.0f, kBeastZoomPushScale), 0.f, 0.f);
    CHECK_NEAR(ComputeBeastPush(true, 0.80f, kBeastZoomPushScale), 0.f, 0.f);
    CHECK_NEAR(ComputeBeastPush(true, 1.25f, kBeastZoomPushScale), 0.40f * 4.4f, 1e-5);
    CHECK_NEAR(ComputeBeastPush(true, 1.25f, kBeastVerticalPushScale), 0.40f * 0.88f, 1e-5);

    // --- One Euro filter
    OneEuroFilter f;
    const float y0 = f.Filter(10.f, 0.016f, kOneEuroMinCutoff, kOneEuroBeta, kOneEuroDCutoff);
    CHECK_NEAR(y0, 10.f, 0.f);                                        // first sample passes through
    const float y1 = f.Filter(10.f, 0.016f, kOneEuroMinCutoff, kOneEuroBeta, kOneEuroDCutoff);
    CHECK_NEAR(y1, 10.f, 1e-5);                                      // steady state
    f.Reset();
    CHECK(!f.initialized);
    CHECK_NEAR(f.Filter(4.f, 0.0f, kOneEuroMinCutoff, kOneEuroBeta, kOneEuroDCutoff), 4.f, 0.f); // dt<=0 after init returns xPrev
    f.Reset();
    f.Filter(1.f, 0.016f, kOneEuroMinCutoff, kOneEuroBeta, kOneEuroDCutoff);
    const float step = f.Filter(2.f, 0.016f, kOneEuroMinCutoff, kOneEuroBeta, kOneEuroDCutoff);
    CHECK(step > 1.f && step < 2.f);                                  // smooths toward the new value

    // --- Deadzone / stick maths
    CHECK_NEAR(NormalizeDeadzoneValue(0.10f), 0.f, 0.f);             // inside deadzone
    CHECK_NEAR(NormalizeDeadzoneValue(0.15f), 0.f, 0.f);             // boundary
    CHECK_NEAR(NormalizeDeadzoneValue(0.5f, 0.15f, 2.0f), (0.5f - 0.15f) / 0.85f * 2.0f, 1e-5);
    CHECK_NEAR(NormalizeDeadzoneValue(-0.5f, 0.15f, 2.0f), -((0.5f - 0.15f) / 0.85f * 2.0f), 1e-5);
    CHECK_NEAR(NormalizeDeadzoneValue(0.5f, 0.15f, 2.0f, true), -((0.5f - 0.15f) / 0.85f * 2.0f), 1e-5);
    CHECK_NEAR(AdjustInputValueForDeadzone(0.10f), 0.f, 0.f);
    CHECK_NEAR(AdjustInputValueForDeadzone(0.15f, 2.0f), 0.f, 0.f);            // strict '>' deadzone test
    CHECK_NEAR(AdjustInputValueForDeadzone(0.1501f, 1.0f),
               ((0.1501f - kNewDeadzone) / (1.f - kNewDeadzone)) * (1.f - kVanillaDeadzone) + kVanillaDeadzone, 1e-5);
    CHECK_NEAR(AdjustInputValueForDeadzone(1.0f, 1.0f), 1.0f, 1e-6);            // full stick stays 1.0
    CHECK_NEAR(AdjustInputValueForDeadzone(1.0f, 2.0f), kVanillaDeadzone + 2.0f * (1.f - kVanillaDeadzone), 1e-5);

    if (g_failures == 0) {
        std::printf("all TTPC core camera-math tests passed\n");
        return EXIT_SUCCESS;
    }
    std::printf("%d test(s) failed\n", g_failures);
    return EXIT_FAILURE;
}
