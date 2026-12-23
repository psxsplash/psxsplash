#pragma once

#include <stdint.h>

#include "isqrt.hh"
#include "navmath.hh"

// Getting onto and off a platform: a raised region that is flagged one. The nav
// bake ends every region a player radius inside its real edge, so between a
// platform and the floor beside it lies a gap two radii wide that is in no
// region. Free of psyqo, so that tests/host/test_platform.cpp compiles this
// exact code natively. Coordinates are 20.12 world units, Y down.

namespace psxsplash {
namespace platformmath {

enum class Gap : uint8_t {
    None,   // no platform near: the regions' own edges decide
    Stand,  // on the platform's edge, over its real top
    Air,    // above the platform's floor: free to go there
    Beside  // below it: held off the platform, over the floor of `region`
};

struct Step {
    int32_t x, z;          // where the player wants to be; moved for Beside
    int32_t oldX, oldZ;    // where it was
    int32_t oldFeet, feet; // before and after this frame's fall
    int32_t radius;        // the player's, as the regions were baked
    int32_t dt12;          // 4096 = one 30 fps frame
    bool grounded;
    uint16_t region;       // the one the player was over; set for Stand and Beside
    int32_t floorY;        // set for Stand and Beside
};

/// Where the player is while in no region. floorAt(i, x, z) is region i's
/// floor. Only called when it is in none.
template <class Region, class FloorAt>
Gap cross(Step& s, const Region* regions, uint16_t count, uint8_t platformFlag, FloorAt&& floorAt) {
    const int32_t reach = 2 * s.radius + s.radius / 4;  // the gap and the bake's cells
    if (reach <= 0 || reach > 0x7fff) return Gap::None;
    const int64_t reachSq = (int64_t)reach * reach;

    int64_t best = reachSq + 1;
    int32_t px = 0, pz = 0, floorY = 0;
    uint16_t platform = count;
    for (uint16_t i = 0; i < count; i++) {
        if (!(regions[i].flags & platformFlag)) continue;
        int32_t x, z;
        int edge;
        const int64_t d = navmath::nearestBoundaryPoint(s.x, s.z, regions[i], x, z, edge);
        if (d >= best) continue;
        best = d;
        platform = i;
        px = x;
        pz = z;
    }
    if (platform == count) return Gap::None;
    floorY = floorAt(platform, px, pz);

    const int32_t give = s.radius / 4;  // a foot this far under the edge still gets on it
    const bool over = best <= (int64_t)s.radius * s.radius;
    if (over && ((s.feet >= floorY && s.oldFeet <= floorY + give) || (s.grounded && s.region == platform))) {
        s.region = platform;
        s.floorY = floorY;
        return Gap::Stand;
    }
    if (s.feet < floorY) return Gap::Air;

    // The nearest floor the player can still land on.
    best = reachSq + 1;
    uint16_t beside = count;
    int32_t bx = 0, bz = 0;
    for (uint16_t i = 0; i < count; i++) {
        if (i == platform) continue;
        int32_t x, z;
        int edge;
        const int64_t d = navmath::nearestBoundaryPoint(s.x, s.z, regions[i], x, z, edge);
        if (d >= best || floorAt(i, x, z) < s.oldFeet - give) continue;
        best = d;
        beside = i;
        bx = x;
        bz = z;
    }
    if (beside == count) return Gap::None;

    const Region& b = regions[beside];
    int32_t oldDist = 0;
    if (!navmath::pointInConvexPoly(s.oldX, s.oldZ, b.vertsX, b.vertsZ, b.vertCount)) {
        int32_t x, z;
        int edge;
        const int64_t d = navmath::nearestBoundaryPoint(s.oldX, s.oldZ, b, x, z, edge);
        oldDist = d > 0xffffffffLL ? 0xffff : (int32_t)isqrt((uint32_t)d);
    }
    // On the ground and inside: an edge like any other.
    if (s.grounded && oldDist == 0 && s.region != platform) return Gap::None;

    // Slid out over about an eighth of a second, and never closer to the platform
    // than it was. What it moves along the edge stays.
    const int32_t dist = (int32_t)isqrt((uint32_t)best);
    int32_t slide = (int32_t)(((int64_t)s.radius * s.dt12) >> 13);
    if (slide < 1) slide = 1;
    const int32_t most = oldDist > slide ? oldDist - slide : 0;
    if (dist > most) {
        s.x = bx + (s.x - bx) * most / dist;
        s.z = bz + (s.z - bz) * most / dist;
    }
    s.region = beside;
    s.floorY = floorAt(beside, bx, bz);
    return Gap::Beside;
}

}  // namespace platformmath
}  // namespace psxsplash
