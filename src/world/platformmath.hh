#pragma once

#include <stdint.h>

#include "../math/isqrt.hh"
#include "navmath.hh"

// Getting onto and off a platform: a raised region that is flagged one. The nav
// bake ends every region a player radius inside its real edge, so between a
// platform and the floor beside it lies a gap two radii wide that is in no
// region. Free of psyqo, so that tests/host/test_platform.cpp compiles this
// exact code natively. Coordinates are 20.12 world units, Y down.

namespace psxsplash {
namespace platformmath {

enum class Gap : uint8_t {
    None,    // the regions' own edges decide
    Stand,   // on the platform's edge, over its real top
    Air,     // above a platform's floor: free to go there
    Beside,  // over the floor of `region`, on the way to it
    Fall     // off a platform with no floor near
};

struct Step {
    int32_t x, z;          // where the player wants to be, moved back or on
    int32_t oldX, oldZ;    // where it was
    int32_t oldFeet, feet; // before and after this frame's fall
    int32_t radius;        // the player's, as the regions were baked
    int32_t height;        // the player's: a floor farther down is another storey
    int32_t dt12;          // 4096 = one 30 fps frame
    bool grounded;
    uint16_t region;       // the one the player was over; set for Stand and Beside
    int32_t floorY;        // set for Stand and Beside
};

/// True if the platforms' edge nearest to (x, z), which bx, bz get, has a wall
/// behind it: no walk-off. A platform can be several regions, so all are asked.
template <class Region>
bool walledEdge(int32_t x, int32_t z, const Region* regions, uint16_t count, uint8_t platformFlag, int64_t reachSq,
                int32_t& bx, int32_t& bz) {
    int64_t best = reachSq + 1;
    bool open = true;
    for (uint16_t i = 0; i < count; i++) {
        const Region& r = regions[i];
        if (!(r.flags & platformFlag) || navmath::boxDistanceSq(x, z, r) > best) continue;
        for (int e = 0; e < r.vertCount; e++) {
            const int next = (e + 1) % r.vertCount;
            int32_t cx, cz;
            navmath::closestPointOnSegment(x, z, r.vertsX[e], r.vertsZ[e], r.vertsX[next], r.vertsZ[next], cx, cz);
            const int64_t dx = (int64_t)x - cx, dz = (int64_t)z - cz, d = dx * dx + dz * dz;
            if (d > best) continue;
            const bool off = r.walkoffEdgeMask & (1 << e);
            open = d < best ? off : open || off;  // a corner: either edge will do
            best = d;
            bx = cx;
            bz = cz;
        }
    }
    return !open;
}

/// Where the player is while in no region. floorAt(i, x, z) is region i's
/// floor. Only called when it is in none.
template <class Region, class FloorAt>
Gap cross(Step& s, const Region* regions, uint16_t count, uint8_t platformFlag, FloorAt&& floorAt) {
    // The gap is two radii wide, 2.83 at a platform's corner, plus the bake's cells.
    const int32_t reach = 3 * s.radius + s.radius / 4;
    if (reach <= 0 || reach > 0x7fff || s.region >= count) return Gap::None;
    const int64_t reachSq = (int64_t)reach * reach, radiusSq = (int64_t)s.radius * s.radius;
    const int32_t give = s.radius / 4;  // a foot this far under the edge still gets on it
    const Region& home = regions[s.region];
    const bool fromPlatform = home.flags & platformFlag;

    int32_t x, z;
    int edge;
    // Inside its region until now: an edge like any other, unless it opens below.
    const bool fromInside =
        !fromPlatform && navmath::pointInConvexPoly(s.oldX, s.oldZ, home.vertsX, home.vertsZ, home.vertCount);
    if (fromPlatform && s.oldFeet <= floorAt(s.region, s.oldX, s.oldZ) + give &&
        walledEdge(s.x, s.z, regions, count, platformFlag, reachSq, x, z)) {
        s.x = x;
        s.z = z;
        s.floorY = floorAt(s.region, x, z);
        return s.grounded || s.feet >= s.floorY ? Gap::Stand : Gap::Air;
    }
    if (s.grounded && fromPlatform && navmath::nearestBoundaryPoint(s.x, s.z, home, x, z, edge) <= radiusSq) {
        s.floorY = floorAt(s.region, x, z);
        return Gap::Stand;
    }
    const bool onFoot = s.grounded && !fromPlatform;  // sliding out of the gap
    // From the floor onto a platform level with it, such as a lift in its shaft:
    // one that moves has no portal to the floor.
    for (uint16_t i = 0; i < count && onFoot; i++) {
        const Region& p = regions[i];
        if (!(p.flags & platformFlag) || navmath::boxDistanceSq(s.x, s.z, p) > reachSq) continue;
        const int64_t d = navmath::nearestBoundaryPoint(s.x, s.z, p, x, z, edge);
        const int32_t floorY = floorAt(i, x, z), rise = s.oldFeet - floorY;
        if (d > reachSq || rise > give || rise < -give) continue;
        if (d <= radiusSq) {
            s.region = i;
        } else if (navmath::nearestBoundaryPoint(s.x, s.z, home, x, z, edge) > (int64_t)(s.radius + give) * (s.radius + give)) {
            continue;  // in the gap, but over neither
        }
        s.floorY = floorAt(s.region, x, z);
        return Gap::Stand;
    }

    int32_t hx = s.x, hz = s.z;
    int homeEdge = -1;
    if (!navmath::pointInConvexPoly(s.x, s.z, home.vertsX, home.vertsZ, home.vertCount))
        navmath::nearestBoundaryPoint(s.x, s.z, home, hx, hz, homeEdge);

    bool above = false, under = false, open = false, stand = false;
    for (uint16_t i = 0; i < count && !onFoot; i++) {
        const Region& p = regions[i];
        if (!(p.flags & platformFlag) || navmath::boxDistanceSq(s.x, s.z, p) > reachSq) continue;
        const int64_t d = navmath::nearestBoundaryPoint(s.x, s.z, p, x, z, edge);
        if (d > reachSq) continue;
        const int32_t floorY = floorAt(i, x, z);
        if (s.feet < floorY) {
            above = true;
            // Only the way to it: the floor's other edges stay closed.
            const bool ahead = (int64_t)(x - hx) * (s.x - hx) + (int64_t)(z - hz) * (s.z - hz) > 0;
            open = open || fromPlatform || d <= radiusSq ||
                   (ahead && d <= navmath::nearestBoundaryPoint(s.oldX, s.oldZ, p, x, z, edge));
        } else if (d <= radiusSq && s.oldFeet <= floorY + give && (!stand || floorY < s.floorY)) {
            stand = true;
            s.region = i;
            s.floorY = floorY;
        } else {
            under = true;
        }
    }
    if (stand) return Gap::Stand;
    if (open) return Gap::Air;
    if (fromInside) return Gap::None;
    if (!fromPlatform && homeEdge >= 0 && (home.walkoffEdgeMask & (1 << homeEdge))) return Gap::None;

    // The nearest floor the player can still land on; past a platform's corner
    // in the air, one it is on its way to.
    int64_t best = reachSq + 1;
    uint16_t beside = count;
    bool bestAhead = false, bestDeep = true;
    int32_t bestY = 0;
    const int32_t homeY = floorAt(s.region, s.x, s.z);
    int32_t bx = 0, bz = 0;
    for (uint16_t i = 0; i < count; i++) {
        const Region& r = regions[i];
        if (fromPlatform && i == s.region) continue;  // it was left
        if (navmath::boxDistanceSq(s.x, s.z, r) > reachSq) continue;
        int64_t d = 0;
        if (navmath::pointInConvexPoly(s.x, s.z, r.vertsX, r.vertsZ, r.vertCount)) {
            x = s.x;  // over it, but too high up for findRegionClosest
            z = s.z;
        } else {
            d = navmath::nearestBoundaryPoint(s.x, s.z, r, x, z, edge);
        }
        if (d > reachSq) continue;
        const int32_t floorY = floorAt(i, x, z), drop = floorY - s.oldFeet;
        const bool deep = floorY - homeY > s.height;  // only off a platform, and only if this storey has no floor near
        if (deep && (!fromPlatform || !bestDeep)) continue;
        if (drop < -give || (onFoot && drop > s.radius)) continue;
        int32_t ox, oz;
        const bool ahead = above && !under && d < navmath::nearestBoundaryPoint(s.oldX, s.oldZ, r, ox, oz, edge);
        // Far down it is the highest: the storey under a tall platform's own floor
        // may be nearer, right below.
        if (deep && beside != count && (floorY > bestY || (floorY == bestY && d >= best))) continue;
        if (!deep && !bestDeep && (ahead == bestAhead ? d >= best : bestAhead)) continue;
        bestY = floorY;
        bestDeep = deep;
        best = d;
        beside = i;
        bestAhead = ahead;
        bx = x;
        bz = z;
    }
    if (beside == count) {
        if (fromPlatform) return Gap::Fall;
        beside = s.region;
        best = navmath::nearestBoundaryPoint(s.x, s.z, home, bx, bz, edge);
        if (best > 0x3fffffff) return Gap::None;
    }

    const Region& b = regions[beside];
    int32_t oldDist = 0;
    if (!navmath::pointInConvexPoly(s.oldX, s.oldZ, b.vertsX, b.vertsZ, b.vertCount)) {
        const int64_t d = navmath::nearestBoundaryPoint(s.oldX, s.oldZ, b, x, z, edge);
        oldDist = d > 0xffffffffLL ? 0xffff : (int32_t)isqrt((uint32_t)d);
    }

    // Slid out over about an eighth of a second, and never farther from the floor
    // than it was. What it moves along the edge stays.
    const int32_t dist = (int32_t)isqrt((uint32_t)best);
    int32_t slide = (int32_t)(((int64_t)s.radius * s.dt12) >> 13);
    if (slide < 1) slide = 1;
    if (above && !under) slide = 0;  // it can still get onto a platform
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
