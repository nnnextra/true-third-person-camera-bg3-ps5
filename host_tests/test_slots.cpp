// Host test: split-screen player slot mapping (upstream GetOrAssignPlayerSlot with 2 slots)
#include "player_slots.h"
#include <cstdio>

static int fails = 0;
static void chk(bool c, const char *m) { if (!c) { printf("FAIL %s\n", m); fails++; } }

int main()
{
    ttpc::PlayerSlotMap m;
    chk(m.Find(1) == -1, "unknown pid before assignment");
    chk(m.FindOrAssign(1) == 0, "pid 1 -> slot 0");
    chk(m.FindOrAssign(1) == 0, "pid 1 again stays slot 0");
    chk(m.FindOrAssign(2) == 1, "pid 2 -> slot 1");
    chk(m.FindOrAssign(2) == 1, "pid 2 again stays slot 1");
    chk(m.FindOrAssign(1) == 0, "pid 1 stays slot 0 after second slot assigned");
    chk(m.FindOrAssign(3) == -1, "third player gets no slot");
    chk(m.Find(3) == -1, "third player not recorded");
    chk(m.Find(2) == 1, "slot 1 still pid 2");
    // pid 0 / negative never assigned (upstream optional<> unset)
    chk(m.FindOrAssign(0) == -1, "pid 0 rejected");
    chk(m.FindOrAssign(-5) == -1, "negative pid rejected");
    // reset
    m.Reset();
    chk(m.FindOrAssign(7) == 0, "after reset pid 7 -> slot 0");
    chk(m.FindOrAssign(8) == 1, "after reset pid 8 -> slot 1");
    printf(fails ? "RESULT: %d FAILURES\n" : "RESULT: ALL PASS (player slot map: assign/reuse/full/reject/reset)\n", fails);
    return fails ? 1 : 0;
}
