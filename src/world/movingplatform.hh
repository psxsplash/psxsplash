#pragma once

#include <stdint.h>

// Platforms that move: nav regions that go where an object goes, and take the
// player standing on them along. The object is moved by an animation, a
// cutscene or a script; its turning and scaling leave the regions as they are.
// Free of psyqo, so that tests/host/test_platform.cpp compiles this natively.

namespace psxsplash {

// The table of a scene (splashpack v40+): u16 count, u16 0, then these.
struct MovingPlatform {
    uint16_t object;       // game object index
    uint16_t firstRegion;  // its regions: consecutive, with no portal to any other
    uint16_t regionCount;
    uint16_t pad;
};
static_assert(sizeof(MovingPlatform) == 8, "MovingPlatform must be 8 bytes");
static constexpr int MAX_MOVING_PLATFORMS = 16;

namespace platformmath {

// An object that isn't active has no top to stand on: its regions are kept this
// far away in x (20.12). Distances between coordinates still fit in 64 bits.
static constexpr int32_t kAway = 0x10000000;

/// Moves `count` regions and the portals between them by (dx, dy, dz), 20.12.
template <class Region, class Portal>
void shift(Region* regions, int count, Portal* portals, int32_t dx, int32_t dy, int32_t dz) {
    for (int i = 0; i < count; i++) {
        Region& r = regions[i];
        for (int v = 0; v < r.vertCount; v++) {
            r.vertsX[v] += dx;
            r.vertsZ[v] += dz;
        }
        // The plane is y = A x + B z + D, so a sloped top moves its D for x and z too.
        r.planeD += dy - int32_t(((int64_t)r.planeA * dx + (int64_t)r.planeB * dz) >> 12);
        for (int p = 0; p < r.portalCount; p++) {
            Portal& q = portals[r.portalStart + p];
            q.ax += dx;
            q.bx += dx;
            q.az += dz;
            q.bz += dz;
        }
    }
}

}  // namespace platformmath
}  // namespace psxsplash
