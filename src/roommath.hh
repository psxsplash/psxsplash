#pragma once

#include <stdint.h>

// Point-in-room test shared by the renderer's camera-room fallback and the
// hidden-room filter for moving objects. Header-only and psyqo-free so the
// host tests build it natively. Room is anything with the RoomData AABB
// fields (aabbMinX..aabbMaxZ, 20.12 fixed point).

namespace psxsplash {
namespace roommath {

// The smallest room in rooms[0..count) whose AABB, grown by margin on every
// side, contains (x, y, z); -1 when none does. "Smallest" is by half the
// surface area, the same measure the camera fallback has always used, so a
// small room nested in a big one wins. count excludes the catch-all room.
template <typename Room>
inline int roomContaining(const Room* rooms, int count, int32_t x, int32_t y, int32_t z, int32_t margin = 0) {
    int best = -1;
    int64_t bestVolume = 0x7FFFFFFFFFFFFFFFLL;
    for (int r = 0; r < count; r++) {
        const Room& rm = rooms[r];
        if (x >= rm.aabbMinX - margin && x <= rm.aabbMaxX + margin &&
            y >= rm.aabbMinY - margin && y <= rm.aabbMaxY + margin &&
            z >= rm.aabbMinZ - margin && z <= rm.aabbMaxZ + margin) {
            int64_t dx = (int64_t)(rm.aabbMaxX - rm.aabbMinX);
            int64_t dy = (int64_t)(rm.aabbMaxY - rm.aabbMinY);
            int64_t dz = (int64_t)(rm.aabbMaxZ - rm.aabbMinZ);
            int64_t vol = dx * dy + dy * dz + dx * dz;
            if (vol < bestVolume) { bestVolume = vol; best = r; }
        }
    }
    return best;
}

// Per-room state: RoomData::startState when the scene loads, then what
// Room.SetVisible(room, visible, force) sets.
enum RoomState : uint8_t {
    ROOM_NORMAL = 0,  // drawn when the camera is in it or a portal leads there
    ROOM_HIDDEN = 1,  // never drawn, and no portal leads into it
    ROOM_FORCED = 2,  // drawn every frame (frustum culled), portals or not
};

// The state Room.SetVisible(room, visible, force) asks for: a hidden room
// stays hidden whatever force says, force only matters for visible = true.
inline uint8_t roomStateFor(bool visible, bool force) {
    if (!visible) return ROOM_HIDDEN;
    return force ? ROOM_FORCED : ROOM_NORMAL;
}

// Set states[room] to state, keeping the counts of hidden and forced rooms
// in step (the renderer skips the room tests when a count is zero).
inline void setRoomState(uint8_t* states, int& hiddenCount, int& forcedCount, int room, uint8_t state) {
    uint8_t old = states[room];
    if (old == state) return;
    if (old == ROOM_HIDDEN) hiddenCount--;
    if (old == ROOM_FORCED) forcedCount--;
    if (state == ROOM_HIDDEN) hiddenCount++;
    if (state == ROOM_FORCED) forcedCount++;
    states[room] = state;
}

// The states a scene loads with, from RoomData::startState. count excludes the
// catch-all room; a value this engine does not know loads as ROOM_NORMAL.
template <typename Room>
inline void loadRoomStates(const Room* rooms, int count, uint8_t* states, int& hiddenCount, int& forcedCount) {
    for (int r = 0; r < count; r++)
        if (rooms[r].startState <= ROOM_FORCED) setRoomState(states, hiddenCount, forcedCount, r, rooms[r].startState);
}

// True when the point lies in a hidden room: the room roomContaining picks
// (no margin) is ROOM_HIDDEN. A point in no room is never hidden, nor one in
// a forced room. states == nullptr means no room is hidden, and costs one compare.
template <typename Room>
inline bool inHiddenRoom(const Room* rooms, int count, const uint8_t* states, int32_t x, int32_t y, int32_t z) {
    if (states == nullptr) return false;
    int r = roomContaining(rooms, count, x, y, z, 0);
    return r >= 0 && states[r] == ROOM_HIDDEN;
}

}  // namespace roommath
}  // namespace psxsplash
