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

/// Where a triangle's corners are, to skip the planes that leave it alone:
/// most shadows lie whole on the screen, and most of a cut one is on one side.
struct Bounds {
    int32_t minX, maxX, minZ, maxZ;
};
inline Bounds boundsOf(const Point v[3]) {
    Bounds b{v[0].x, v[0].x, v[0].z, v[0].z};
    for (int i = 1; i < 3; i++) {
        if (v[i].x < b.minX) b.minX = v[i].x;
        if (v[i].x > b.maxX) b.maxX = v[i].x;
        if (v[i].z < b.minZ) b.minZ = v[i].z;
        if (v[i].z > b.maxZ) b.maxZ = v[i].z;
    }
    return b;
}

static constexpr int kMaxCorners = 11;  // three, and one more per plane cut

// Between corners i and j, at distance df inside a plane from the first and dt
// outside it to the second. df / (df + dt) in 24 bits, in two 32-bit
// divisions: an edge from far away meets the near plane within a unit.
inline Point between(const Point& from, const Point& to, uint32_t df, uint32_t dt) {
    const uint32_t sum = df + dt, hi = (df << 12) / sum;
    const int32_t t = (int32_t)(hi << 12 | (((df << 12) - hi * sum) << 12) / sum);
    return {from.x + (int32_t)(((int64_t)(to.x - from.x) * t) >> 24), from.y + (int32_t)(((int64_t)(to.y - from.y) * t) >> 24),
            from.z + (int32_t)(((int64_t)(to.z - from.z) * t) >> 24)};
}

// One plane of the range, x or z: keeps what is above `at`, or below it.
// Every cut goes from the end further along, so both triangles on an edge cut
// it alike.
inline int cutAt(const Point* in, int n, Point* out, int32_t Point::*axis, int32_t at, bool above) {
    int m = 0;
    for (int i = 0; i < n; i++) {
        const Point &a = in[i], &b = in[i + 1 == n ? 0 : i + 1];
        const int32_t da = a.*axis - at, db = b.*axis - at;
        const bool inA = above ? da >= 0 : da <= 0, inB = above ? db >= 0 : db <= 0;
        if (inA) out[m++] = a;
        if (inA == inB) continue;
        const bool fromA = da > db;
        uint32_t df = (uint32_t)(fromA ? da : db), dt = (uint32_t)(fromA ? -db : -da);
        while ((df + dt) >> 20) { df >>= 1; dt >>= 1; }
        out[m++] = between(fromA ? a : b, fromA ? b : a, df, dt);
    }
    return m;
}

/// Sutherland-Hodgman against the range and, when `edges` is set, the four
/// screen edges (a pixel out), then the projection. A triangle clipped once up
/// to a depth or an x and once from it leaves two pieces that meet exactly.
/// Leaves screen corners in sx, sy and returns how many: 0 when nothing is
/// left. The edges are h*x + c*z >= 0, so no division is needed before the
/// projection. Without `edges` every corner must be in front of the camera and
/// project where the GPU takes it. View positions are under 2^30.
inline int clip(const Point in[3], const Bounds& b, const Screen& s, const Range& r, bool edges, int16_t sx[kMaxCorners],
                int16_t sy[kMaxCorners]) {
    if (b.maxZ < r.nearZ || b.minZ > r.farZ || b.maxX < r.minX || b.minX > r.maxX) return 0;
    Point store[2][kMaxCorners];
    const Point* poly = in;
    int n = 3, k = 0;
    auto range = [&](int32_t Point::*axis, int32_t at, bool above) {
        n = cutAt(poly, n, store[k], axis, at, above);
        poly = store[k];
        k ^= 1;
    };
    if (b.minZ < r.nearZ) range(&Point::z, r.nearZ, true);
    if (b.maxZ > r.farZ) range(&Point::z, r.farZ, false);
    if (b.minX < r.minX) range(&Point::x, r.minX, true);
    if (b.maxX > r.maxX) range(&Point::x, r.maxX, false);
    const int32_t c[4] = {s.ofx + 1, s.width - s.ofx, s.ofy + 1, s.height - s.ofy};
    for (int p = 0; p < 4 && edges; p++) {
        int64_t d[kMaxCorners];
        int inside = 0;
        for (int i = 0; i < n; i++) {
            const Point& v = poly[i];
            d[i] = (int64_t)(p & 1 ? -s.h : s.h) * (p >= 2 ? v.y : v.x) + (int64_t)c[p] * v.z;
            inside += d[i] >= 0;
        }
        if (inside == n) continue;
        if (inside == 0) return 0;
        Point* next = store[k];
        int m = 0;
        for (int i = 0; i < n; i++) {
            const int j = i + 1 == n ? 0 : i + 1;
            const bool inI = d[i] >= 0, inJ = d[j] >= 0;
            if (inI) next[m++] = poly[i];
            if (inI == inJ) continue;
            int64_t df = inI ? d[i] : d[j], dt = -(inI ? d[j] : d[i]);
            while ((uint64_t)(df + dt) >> 20) { df >>= 1; dt >>= 1; }
            next[m++] = between(inI ? poly[i] : poly[j], inI ? poly[j] : poly[i], (uint32_t)df, (uint32_t)dt);
        }
        poly = next;
        k ^= 1;
        n = m;
    }
    for (int i = 0; i < n; i++) {
        int32_t x = poly[i].x, y = poly[i].y, z = poly[i].z;
        while (z >= (1 << 20)) { x >>= 1; y >>= 1; z >>= 1; }
        if (z < 1) z = 1;
        x = s.ofx + x * s.h / z;
        y = s.ofy + y * s.h / z;
        if (!edges) {
            sx[i] = (int16_t)x;
            sy[i] = (int16_t)y;
            continue;
        }
        // Rounding of the cuts, a pixel or two where z is small.
        sx[i] = (int16_t)(x < -1 ? -1 : x > s.width ? s.width : x);
        sy[i] = (int16_t)(y < -1 ? -1 : y > s.height ? s.height : y);
    }
    return n;
}

}  // namespace flatclip
}  // namespace psxsplash
