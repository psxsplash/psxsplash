#pragma once

// Trigger box shapes: the test CollisionSystem::detectTriggers and the reverb
// zones run after the axis-aligned bounds overlap. psyqo-free so the host tests
// compile it natively. All values are raw fp12 world units.

#include <stdint.h>

namespace psxsplash {
namespace triggershape {

// SPLASHPACKTriggerBox::shape. The bounds are the shape's own: a sphere's are a
// cube, a cylinder's are square seen from above (it stands upright). The
// half-width is the radius.
enum Shape : uint8_t {
    BOX = 0,
    SPHERE = 1,
    CYLINDER = 2,
};

// From the middle of min..max to the closest point of lo..hi on one axis.
inline int64_t gapFromMiddle(int32_t min, int32_t max, int32_t lo, int32_t hi) {
    const int64_t middle = ((int64_t)min + max) >> 1;
    if (middle < lo) return lo - middle;
    if (middle > hi) return middle - hi;
    return 0;
}

// Whether the box lo..hi touches the shape whose bounds are min..max, given
// that it touches the bounds. An unknown shape is its bounds.
inline bool touches(uint8_t shape, const int32_t min[3], const int32_t max[3], const int32_t lo[3], const int32_t hi[3]) {
    if (shape != SPHERE && shape != CYLINDER) return true;
    const int64_t radius = ((int64_t)max[0] - min[0]) >> 1;
    const int64_t dx = gapFromMiddle(min[0], max[0], lo[0], hi[0]);
    const int64_t dz = gapFromMiddle(min[2], max[2], lo[2], hi[2]);
    const int64_t dy = shape == SPHERE ? gapFromMiddle(min[1], max[1], lo[1], hi[1]) : 0;
    return dx * dx + dy * dy + dz * dz <= radius * radius;
}

}  // namespace triggershape
}  // namespace psxsplash
