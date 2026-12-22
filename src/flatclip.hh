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
};

/// The part of view space to keep, on top of the screen: nearZ at least 1.
struct Range {
    int32_t nearZ, farZ = 0x7FFFFFFF;
    int32_t minX = -0x7FFFFFFF, maxX = 0x7FFFFFFF;
};

static constexpr int kMaxCorners = 11;  // three, and one more per plane cut

/// Sutherland-Hodgman against the range and the four screen edges (a pixel
/// out), then the projection. A triangle clipped once up to a depth or an x
/// and once from it leaves two pieces that meet exactly. Leaves screen corners in sx, sy and
/// returns how many: 0 when nothing is left. The edges are
/// h*x + c*z >= 0, so no division is needed before the projection.
inline int clip(const Point in[3], const Screen& s, const Range& r, int16_t sx[kMaxCorners], int16_t sy[kMaxCorners]) {
    Point a[kMaxCorners], b[kMaxCorners];
    Point* poly = a;
    Point* next = b;
    for (int i = 0; i < 3; i++) poly[i] = in[i];
    int n = 3;
    const int32_t c[4] = {s.ofx + 1, s.width - s.ofx, s.ofy + 1, s.height - s.ofy};
    for (int p = 0; p < 8; p++) {
        int64_t d[kMaxCorners];
        int inside = 0;
        for (int i = 0; i < n; i++) {
            const Point& v = poly[i];
            if (p == 0) {
                d[i] = (int64_t)v.z - r.nearZ;
            } else if (p == 1) {
                d[i] = (int64_t)r.farZ - v.z;
            } else if (p == 2) {
                d[i] = (int64_t)v.x - r.minX;
            } else if (p == 3) {
                d[i] = (int64_t)r.maxX - v.x;
            } else {
                const int32_t e = p >= 6 ? v.y : v.x;
                d[i] = (int64_t)(p & 1 ? -s.h : s.h) * e + (int64_t)c[p - 4] * v.z;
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
            // From the inside end, or for the range the end further along, so
            // both triangles on an edge cut it alike.
            const bool fromI = p < 2 ? poly[i].z > poly[j].z : p < 4 ? poly[i].x > poly[j].x : inI;
            const Point& from = fromI ? poly[i] : poly[j];
            const Point& to = fromI ? poly[j] : poly[i];
            int64_t df = fromI ? d[i] : d[j], dt = fromI ? d[j] : d[i];
            if (df < 0) df = -df;
            if (dt < 0) dt = -dt;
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
