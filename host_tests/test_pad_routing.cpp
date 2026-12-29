// Host unit test for upstream NotifyPadIndexForPlayer / GetPadIndexForPlayer routing helpers.
// Build: c++ -std=c++17 -I../core test_pad_routing.cpp -o /tmp/test_pad_routing && /tmp/test_pad_routing
#include "player_slots.h"
#include <cassert>
#include <cstdio>

using namespace ttpc;

int main() {
    int padA = -1, padB = -1;
    // slot A captures pad 1
    int none[1] = {-1};
    assert(AcceptPadIndex(&padA, none, 0, 1) && padA == 1);
    // slot B cannot claim pad 1 (already claimed by A), can claim pad 0
    int otherA[1] = {padA};
    assert(!AcceptPadIndex(&padB, otherA, 1, 1) && padB == -1);
    assert(AcceptPadIndex(&padB, otherA, 1, 0) && padB == 0);
    // out-of-range pad indices rejected
    assert(!AcceptPadIndex(&padB, otherA, 1, 4));
    assert(!AcceptPadIndex(&padB, otherA, 1, -1));
    // GetPadIndexForPlayer: captured wins, else slot fallback (playerId-1), clamp to opened handles / pad 0
    assert(ResolvePadIndex(1, 0, 2) == 1);
    assert(ResolvePadIndex(0, 1, 2) == 0);
    assert(ResolvePadIndex(-1, 1, 2) == 1);
    assert(ResolvePadIndex(-1, 0, 1) == 0);
    assert(ResolvePadIndex(1, 0, 1) == 0);   // only 1 handle opened -> fall back to pad 0
    assert(ResolvePadIndex(3, 0, 2) == 0);   // captured pad not opened -> pad 0
    assert(ResolvePadIndex(-1, 0, 0) == 0);
    // PlayerSlotMap matches pid -> slot
    PlayerSlotMap map;
    assert(map.FindOrAssign(1) == 0);
    assert(map.FindOrAssign(2) == 1);
    assert(map.Find(2) == 1 && map.Find(3) == -1);
    printf("test_pad_routing PASSED\n");
    return 0;
}
