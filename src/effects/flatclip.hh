#pragma once

#include <stdint.h>

// Clips a flat triangle to the screen in view space, for primitives that need
// nothing but corners and their UVs (silhouette shadows). Free of psyqo and the GTE so that
// tests/host/test_shadow.cpp compiles this exact code natively;
// Renderer::clipTriangle does the same for textured world triangles.

namespace psxsplash {
namespace flatclip {

struct Point {
    int32_t x, y, z;  ///< view space, z forward
    int32_t u, v;     ///< texture coordinates, for a triangle that has a texture
};

struct Screen {
    int32_t h;         ///< projection distance
    int32_t ofx, ofy;  ///< screen centre
    int32_t width, height;
};

static constexpr int kMaxCorners = 11;  // three, and one more per plane cut

struct Poly {
    Point v[kMaxCorners];
    int n;
};

// Between corners i and j, at distance df inside a plane from the first and dt
// outside it to the second. df / (df + dt) in 24 bits, in two 32-bit
// divisions: an edge from far away meets the near plane within a unit.
inline Point between(const Point& from, const Point& to, uint32_t df, uint32_t dt) {
    const uint32_t sum = df + dt, hi = (df << 12) / sum;
    const int32_t t = (int32_t)(hi << 12 | (((df << 12) - hi * sum) << 12) / sum);
    return {from.x + (int32_t)(((int64_t)(to.x - from.x) * t) >> 24), from.y + (int32_t)(((int64_t)(to.y - from.y) * t) >> 24),
            from.z + (int32_t)(((int64_t)(to.z - from.z) * t) >> 24),
            from.u + (((to.u - from.u) * (t >> 12) + 2048) >> 12), from.v + (((to.v - from.v) * (t >> 12) + 2048) >> 12)};
}

/// Cuts a polygon in two at x or z = at. The halves share the corners on the
/// cut, so they meet exactly, and every cut goes from the end further along,
/// so two polygons on one edge cut it alike. Positions are under 2^30.
inline void halves(const Poly& in, int32_t Point::*axis, int32_t at, Poly& below, Poly& above) {
    below.n = above.n = 0;
    for (int i = 0; i < in.n; i++) {
        const Point &a = in.v[i], &b = in.v[i + 1 == in.n ? 0 : i + 1];
        const int32_t da = a.*axis - at, db = b.*axis - at;
        if (da <= 0) below.v[below.n++] = a;
        if (da >= 0) above.v[above.n++] = a;
        if (da == 0 || db == 0 || (da < 0) == (db < 0)) continue;
        uint32_t df = (uint32_t)(da > 0 ? da : db), dt = (uint32_t)(da > 0 ? -db : -da);
        while ((df + dt) >> 20) { df >>= 1; dt >>= 1; }
        below.v[below.n++] = above.v[above.n++] = between(da > 0 ? a : b, da > 0 ? b : a, df, dt);
    }
}

/// Sutherland-Hodgman against nearZ (at least 1) and the four screen edges (a
/// pixel out) when `clip` is set, then the projection. Leaves screen corners in
/// sx, sy and returns how many: 0 when nothing is left. The edges are
/// h*x + c*z >= 0, so no division is needed before the projection. Without
/// `clip` every corner must be in front of the camera and project where the GPU
/// takes it. The corners' UVs go in su and sv.
inline int project(const Poly& in, const Screen& s, int32_t nearZ, bool clip, int16_t sx[kMaxCorners], int16_t sy[kMaxCorners],
                   uint8_t su[kMaxCorners], uint8_t sv[kMaxCorners]) {
    const Point* poly = in.v;
    int n = in.n;
    Poly behind, front, other;
    if (clip) {
        halves(in, &Point::z, nearZ, behind, front);
        poly = front.v;
        n = front.n;
    }
    Point* store[2] = {other.v, front.v};
    int k = 0;
    const int32_t c[4] = {s.ofx + 1, s.width - s.ofx, s.ofy + 1, s.height - s.ofy};
    for (int p = 0; p < 4 && clip; p++) {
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
        // Rounded as the GTE does, or a cut triangle and its uncut neighbour
        // leave a line of pixels open between them. x / z is bounded: within
        // the screen, or within what the GPU takes.
        su[i] = (uint8_t)poly[i].u;
        sv[i] = (uint8_t)poly[i].v;
        if (z < 1) z = 1;
        const int32_t scale = (int32_t)(((uint32_t)s.h << 17) / (uint32_t)z + 1) >> 1;
        x = s.ofx + (int32_t)(((int64_t)x * scale) >> 16);
        y = s.ofy + (int32_t)(((int64_t)y * scale) >> 16);
        if (!clip) {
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
