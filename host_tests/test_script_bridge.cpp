// Host unit test for the native ScriptExtender bridge math (BootstrapClient.lua recenter/focus parity).
// Build: c++ -std=c++17 -I../core test_script_bridge.cpp -o /tmp/test_script_bridge && /tmp/test_script_bridge
#include "script_bridge.h"
#include <cassert>
#include <cstdio>

using namespace ttpc;

int main() {
    const float trig[3] = {10.0f, 2.0f, -5.0f};
    float dest[3] = {10.0f, 2.75f, -5.0f};
    assert(!TargetHasDrifted(dest, trig));                 // exact recentered target
    dest[1] = 2.75f + 0.29f;
    assert(!TargetHasDrifted(dest, trig));                 // under threshold
    dest[1] = 2.75f + 0.31f;
    assert(TargetHasDrifted(dest, trig));                  // above 0.3 m
    dest[0] = 10.31f; dest[1] = 2.75f;
    assert(TargetHasDrifted(dest, trig));
    float od[3], oc[3];
    RecenterTarget(trig, od, oc);
    assert(od[0] == 10.0f && od[1] == 2.75f && od[2] == -5.0f);
    assert(oc[0] == 10.0f && oc[1] == 2.75f && oc[2] == -5.0f);
    assert(!TargetHasDrifted(od, trig));
    // action-phase window rules from BootstrapClient.lua
    assert(!ActionRecenterFinished(false, true, 499.0));
    assert(ActionRecenterFinished(false, true, 500.0));    // no input lock: 500 ms timeout
    assert(!ActionRecenterFinished(true, false, 2500.0));  // saw lock, still locked
    assert(ActionRecenterFinished(true, true, 100.0));     // lock finished
    assert(ActionRecenterFinished(false, false, 3000.0));  // hard 3 s timeout
    printf("test_script_bridge PASSED\n");
    return 0;
}
