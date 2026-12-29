// Host unit test for ttpc::FarFloorClipZoom (upstream AdjustCameraZoomForPitch math).
// Build: c++ -std=c++17 -I../core test_floor_clip.cpp -o /tmp/test_floor_clip && /tmp/test_floor_clip
#include "camera_math.h"
#include <cassert>
#include <cmath>
#include <cstdio>

using namespace ttpc;

int main() {
    bool ch = false;
    // 1) far view, pitch -45 deg, default zoom 10, root 1.47 m above floor: camera would go under floor -> pull in.
    const float rootY = 18.48f, floorY = 17.01f;
    const float ry45 = -std::sin(45.0f * 3.14159265f / 180.0f);
    float z = FarFloorClipZoom(10.0f, 10.0f, rootY, ry45, floorY, &ch);
    assert(ch);
    assert(rootY + ry45 * z >= floorY + 0.1f - 1e-4f);
    assert(rootY + ry45 * (z + 0.01f) < floorY + 0.1f + 1e-3f); // one step closer would clip
    printf("pitch -45: zoom 10.00 -> %.2f (cam y %.3f, floor+0.1 %.3f)\n", z, rootY + ry45 * z, floorY + 0.1f);

    // 2) looking down (camera above root): no change, native fields untouched.
    float z2 = FarFloorClipZoom(10.0f, 10.0f, rootY, +0.64f, floorY, &ch);
    assert(!ch && z2 == 10.0f);

    // 3) straight up, root only 0.5 m above floor -> clamps to minZoom 0.5.
    float z3 = FarFloorClipZoom(10.0f, 10.0f, 17.51f, -0.996f, 17.01f, &ch);
    assert(ch && z3 == 0.5f);

    // 4) upstream early return when currentZoomB <= minZoom.
    float z4 = FarFloorClipZoom(10.0f, 0.5f, 17.51f, -0.996f, 17.01f, &ch);
    assert(!ch && z4 == 0.5f);

    // 5) default close-view pitch 8 deg + far pitch 40 deg are above the floor -> untouched.
    float z5 = FarFloorClipZoom(10.0f, 10.0f, rootY, +std::sin(40.0f * 3.14159265f / 180.0f), floorY, &ch);
    assert(!ch && z5 == 10.0f);

    // 6) startup skip steps: desired 10, currentZoomB 9.375 -> starts at 9.99 grid relative to 9.375.
    float z6 = FarFloorClipZoom(10.0f, 9.375f, rootY, ry45, floorY, &ch);
    assert(ch && z6 <= z + 0.02f && z6 >= z - 0.02f);

    // 7) v1.01 FloorClipNextZoom: from under-floor zoom, lands on the largest 0.01-grid zoom clearing floor+offset.
    {
        const float ry = -0.8f, rY = 42.48f, fl = 40.88f, off = 0.1f;
        float nz = FloorClipNextZoom(10.0f, rY, ry, fl, off);
        assert(nz < 10.0f && nz >= 0.5f);
        assert(rY + ry * nz >= fl + off - 1e-4f);
        assert(rY + ry * (nz + 0.01f) < fl + off + 1e-3f);
        // already-clear zoom still steps by exactly 0.01 (caller checks clearance before calling)
        const float nz2 = FloorClipNextZoom(5.0f, rY, ry, 20.0f, off);
        assert(fabsf(nz2 - 4.99f) < 1e-4f);
        // clamps to minZoom
        const float nz3 = FloorClipNextZoom(0.51f, 10.0f, -0.996f, 20.0f, off);
        assert(nz3 == 0.5f);
        // rotY > 0 (camera rising with zoom): only the 0.01 step
        const float nz4 = FloorClipNextZoom(3.0f, 10.0f, 0.5f, 11.0f, off);
        assert(fabsf(nz4 - 2.99f) < 1e-4f);
    }

    printf("test_floor_clip PASSED\n");
    return 0;
}
