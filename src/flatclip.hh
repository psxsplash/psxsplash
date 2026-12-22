#pragma once

#include <stdint.h>

// Clips a flat triangle to the screen in view space, for primitives that need
// nothing but corners (silhouette shadows). Free of psyqo and the GTE so that
// tests/host/test_shadow.cpp compiles this exact code natively;
// Renderer::clipTriangle does the same for textured world triangles.

namespace psxsplash {
namespace flatclip {

struct Point {
    int32_t x, y, z;  ///< view space, z forward
};

struct Screen {
    int32_t h;         ///< projection distance
    int32_t ofx, ofy;  ///< screen centre
    int32_t width, height;
    int32_t nearZ;     ///< at least 1
};

static constexpr int kMaxCorners = 8;  // three, and one more per plane cut

/// Sutherland-Hodgman against the near plane and the four screen edges (a
/// pixel out), then the projection. Leaves screen corners in sx, sy and
/// returns how many: 0 when nothing is left. The edges are
/// h*x + c*z >= 0, so no division is needed before the projection.
inline int clip(const Point in[3], const Screen& s, int16_t sx[kMaxCorners], int16_t sy[kMaxCorners]) {
    Point a[kMaxCorners], b[kMaxCorners];
    Point* poly = a;
    Point* next = b;
    for (int i = 0; i < 3; i++) poly[i] = in[i];
    int n = 3;
    const int32_t c[4] = {s.ofx + 1, s.width - s.ofx, s.ofy + 1, s.height - s.ofy};
    for (int p = 0; p < 5; p++) {
        int64_t d[kMaxCorners];
        int inside = 0;
        for (int i = 0; i < n; i++) {
            const Point& v = poly[i];
            if (p == 0) {
                d[i] = (int64_t)v.z - s.nearZ;
            } else {
                const int32_t e = p >= 3 ? v.y : v.x;
                d[i] = (int64_t)(p & 1 ? s.h : -s.h) * e + (int64_t)c[p - 1] * v.z;
            }
            inside += d[i] >= 0;
        }
        if (inside == n) continue;
        if (inside == 0) return 0;
        int m = 0;
        for (int i = 0; i < n; i++) {
            const int j = i + 1 == n ? 0 : i + 1;
            const bool inI = d[i] >= 0, inJ = d[j] >= 0;
            if (inI) next[m++] = poly[i];
            if (inI == inJ) continue;
            // From the inside end, so both triangles on an edge cut it alike.
            const Point& from = inI ? poly[i] : poly[j];
            const Point& to = inI ? poly[j] : poly[i];
            int64_t df = inI ? d[i] : d[j], dt = -(inI ? d[j] : d[i]);
            while ((uint64_t)(df + dt) >> 20) { df >>= 1; dt >>= 1; }
            // df / (df + dt) in 24 bits, in two 32-bit divisions: an edge from
            // far away meets the near plane within a unit.
            const uint32_t sum = (uint32_t)(df + dt), hi = ((uint32_t)df << 12) / sum;
            const uint32_t t = hi << 12 | ((((uint32_t)df << 12) - hi * sum) << 12) / sum;
            next[m].x = from.x + (int32_t)(((int64_t)(to.x - from.x) * t) >> 24);
            next[m].y = from.y + (int32_t)(((int64_t)(to.y - from.y) * t) >> 24);
            next[m].z = from.z + (int32_t)(((int64_t)(to.z - from.z) * t) >> 24);
            m++;
        }
        Point* swap = poly; poly = next; next = swap;
        n = m;
    }
    for (int i = 0; i < n; i++) {
        int32_t x = poly[i].x, y = poly[i].y, z = poly[i].z;
        while (z >= (1 << 20)) { x >>= 1; y >>= 1; z >>= 1; }
        if (z < 1) z = 1;
        x = s.ofx + x * s.h / z;
        y = s.ofy + y * s.h / z;
        // Rounding of the cuts, a pixel or two where z is small.
        sx[i] = (int16_t)(x < -1 ? -1 : x > s.width ? s.width : x);
        sy[i] = (int16_t)(y < -1 ? -1 : y > s.height ? s.height : y);
    }
    return n;
}

}  // namespace flatclip
}  // namespace psxsplash
