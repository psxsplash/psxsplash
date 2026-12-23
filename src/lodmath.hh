#pragma once

#include <stdint.h>

// Levels of detail: which version of an object is drawn from how far away. Free
// of psyqo so that tests/host/test_lod.cpp compiles this exact code natively.
//
// Each version is a game object of its own. The first is the object scripts
// know; the others have no script or collider and follow it (SceneManager::
// updateLods). A distance is from the camera to the object's bounds, so one
// large piece of a level changes when the camera leaves it, not its middle.

namespace psxsplash {

static constexpr int LOD_MAX_VERSIONS = 4;

/// One object's versions, as the splashpack has them (24 bytes).
struct LodRecord {
    uint16_t objects[LOD_MAX_VERSIONS];  ///< game object indices, the nearest version first
    uint8_t count;                       ///< versions in use, to LOD_MAX_VERSIONS; 1 only with hideLast
    uint8_t hideLast;                    ///< 1: past the last distance nothing is drawn
    uint8_t current;                     ///< runtime: the version drawn, count when none is
    uint8_t pad;
    uint16_t distances[LOD_MAX_VERSIONS];  ///< version i ends at distances[i], world units
    uint32_t pad2;
};
static_assert(sizeof(LodRecord) == 24, "LodRecord is not 24 bytes");

namespace lodmath {

/// The farthest distance a record can hold; the squares below stay in 32 bits.
static constexpr int32_t MAX_DISTANCE = 0x7fff;

/// From v to the range [lo, hi], 0 inside it, no more than MAX_DISTANCE.
constexpr uint32_t gap(int32_t v, int32_t lo, int32_t hi) {
    const int32_t d = v < lo ? lo - v : v > hi ? v - hi : 0;
    return uint32_t(d < 0 || d > MAX_DISTANCE ? MAX_DISTANCE : d);
}

/// The version to draw at the squared distance distSq, when `current` is drawn
/// now. Going back to a nearer version takes a sixteenth less distance than
/// leaving it did, so that a camera standing on the line does not flicker.
inline uint8_t pick(const LodRecord& r, uint32_t distSq, uint8_t current) {
    const uint8_t limits = r.hideLast ? r.count : uint8_t(r.count - 1);
    uint8_t v = 0;
    while (v < limits) {
        uint32_t d = r.distances[v];
        if (v < current) d -= d >> 4;
        if (distSq < d * d) break;
        v++;
    }
    return v;
}

/// Whether r names objects of a scene that has objectCount.
inline bool valid(const LodRecord& r, uint16_t objectCount) {
    if (r.count + (r.hideLast != 0) < 2 || r.count > LOD_MAX_VERSIONS) return false;
    for (int i = 0; i < r.count; i++)
        if (r.objects[i] >= objectCount) return false;
    return true;
}

}  // namespace lodmath
}  // namespace psxsplash
