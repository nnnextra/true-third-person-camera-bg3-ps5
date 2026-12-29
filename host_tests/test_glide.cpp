// Host test: character-switch glide interpolation (upstream CameraUpdateHook: 0.7 s smoothstep to target root)
#include "camera_math.h"
#include <cstdio>
#include <cmath>

static void glide_eval(const float start[3], const float target[3], float elapsed, float dur, float out[3])
{
    const float t = ttpc::Clamp(elapsed / dur, 0.f, 1.f);
    const float sm = t * t * (3.f - 2.f * t);
    for (int k = 0; k < 3; ++k) out[k] = start[k] + (target[k] - start[k]) * sm;
}

static int fails = 0;
static void chk(bool c, const char *m) { if (!c) { printf("FAIL %s\n", m); fails++; } }

int main()
{
    const float s[3] = {0.f, 0.f, 0.f}, g[3] = {10.f, 4.f, -2.f};
    float o[3];
    glide_eval(s, g, 0.f, 0.7f, o);
    chk(o[0] == 0.f && o[1] == 0.f && o[2] == 0.f, "t=0 start");
    glide_eval(s, g, 0.35f, 0.7f, o);
    chk(fabsf(o[0] - 5.f) < 1e-4f && fabsf(o[1] - 2.f) < 1e-4f && fabsf(o[2] + 1.f) < 1e-4f, "midpoint smoothstep=0.5");
    glide_eval(s, g, 0.7f, 0.7f, o);
    chk(o[0] == 10.f && o[1] == 4.f && o[2] == -2.f, "t=dur target");
    glide_eval(s, g, 5.f, 0.7f, o);
    chk(o[0] == 10.f, "late clamp");
    glide_eval(s, g, 0.1f, 0.7f, o);
    const float sm01 = (0.1f / 0.7f); const float exp01 = sm01 * sm01 * (3.f - 2.f * sm01);
    chk(fabsf(o[0] - 10.f * exp01) < 1e-4f, "t=0.1 formula");
    // smoothstep is S-shaped: slower than linear at the start, faster mid, slower end
    glide_eval(s, g, 0.07f, 0.7f, o);   // t=0.1 -> sm=0.028
    chk(o[0] < 1.f, "eases in");
    glide_eval(s, g, 0.63f, 0.7f, o);   // t=0.9 -> sm=0.972
    chk(o[0] > 9.f && o[0] < 10.f, "eases out");
    // monotonic
    float prev = -1.f;
    for (int i = 0; i <= 70; ++i) {
        glide_eval(s, g, i * 0.01f, 0.7f, o);
        chk(o[0] >= prev, "monotonic");
        prev = o[0];
    }
    printf(fails ? "RESULT: %d FAILURES\n" : "RESULT: ALL PASS (glide 0.7s smoothstep: start/mid/target/clamp/monotonic)\n", fails);
    return fails ? 1 : 0;
}
