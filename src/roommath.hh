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

// True when the point lies in a hidden room: the room roomContaining picks
// (no margin) has a nonzero hidden byte. A point in no room is never hidden.
// hidden == nullptr means no room is hidden, and costs one compare.
template <typename Room>
inline bool inHiddenRoom(const Room* rooms, int count, const uint8_t* hidden, int32_t x, int32_t y, int32_t z) {
    if (hidden == nullptr) return false;
    int r = roomContaining(rooms, count, x, y, z, 0);
    return r >= 0 && hidden[r] != 0;
}

}  // namespace roommath
}  // namespace psxsplash
