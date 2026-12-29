// TTPC-PS5 core: per-player slot assignment (split-screen parity).
// Ported from upstream CameraController::GetOrAssignPlayerSlot (CameraModeQuery.cpp):
//   two player slots keyed by the native player id (cameraContext->currentPlayer->playerId_38);
//   the first call with a new id takes the first free slot; a third id gets no slot (0 / -1).
// Header-only, no OS dependencies: host tests + PS5 payload SDK.
#pragma once

namespace ttpc {

struct PlayerSlotMap
{
    static const int kSlots = 2;
    int native_pid[kSlots];

    PlayerSlotMap()
    {
        for (int i = 0; i < kSlots; ++i) native_pid[i] = -1;
    }

    // Returns slot index 0..kSlots-1 for an existing or newly assigned player, -1 when full.
    int FindOrAssign(int pid)
    {
        if (pid <= 0) return -1;
        for (int i = 0; i < kSlots; ++i) {
            if (native_pid[i] == pid) return i;
        }
        for (int i = 0; i < kSlots; ++i) {
            if (native_pid[i] < 0) {
                native_pid[i] = pid;
                return i;
            }
        }
        return -1;
    }

    // Returns the slot index for a pid, or -1 when unknown (does not assign).
    int Find(int pid) const
    {
        for (int i = 0; i < kSlots; ++i) {
            if (native_pid[i] == pid) return i;
        }
        return -1;
    }

    void Reset() { for (int i = 0; i < kSlots; ++i) native_pid[i] = -1; }
};

// Upstream NotifyPadIndexForPlayer (CameraModeQuery.cpp): accept an event pad index only if 0..3 and not
// already claimed by another player slot.
inline bool AcceptPadIndex(int *player_pad, const int *other_pads, int other_count, int pad_index)
{
    if (pad_index < 0 || pad_index >= 4) return false;
    for (int i = 0; i < other_count; ++i) {
        if (other_pads[i] == pad_index) return false;
    }
    *player_pad = pad_index;
    return true;
}

// Upstream GetPadIndexForPlayer (CameraModeQuery.cpp) + ControllerInput::ResolvePadIndex: use the captured
// pad index when present, else playerId-1 (slot index); clamp to the handles we actually opened (fallback 0).
inline int ResolvePadIndex(int captured_pad, int slot_fallback, int nhandles)
{
    int idx = (captured_pad >= 0 && captured_pad < 4) ? captured_pad : slot_fallback;
    if (idx < 0 || idx >= 4) idx = 0;
    if (nhandles <= 0) return 0;
    if (idx >= nhandles) return 0;
    return idx;
}

} // namespace ttpc
