#pragma once

#include <stdint.h>

#include "fade.hh"
#include "../render/otdepth.hh"

// Shadow arithmetic, free of psyqo and the GTE so that
// tests/host/test_shadow.cpp compiles this exact code natively. The renderer
// (renderer.cpp renderShadows) finds the floor and projects; what a blob looks
// like for a given floor distance is decided here.
//
// The floor is the nav region under the object; with no region there, the
// bottom of its bounds, unless the scene has nav and the object has moved
// (then it is in the air off the floor and gets no blob).
//
// A blob is a fan of eight triangles on the floor under its object: the centre
// vertex at the shadow's darkness, the rim at 0, drawn with the GPU's subtract
// blend so it darkens whatever floor is already there. With h the height of
// the object's bottom above that floor:
//
//   fade     = max(0, 1 - h / fadeHeight)
//   radius   = size * fade
//   darkness = darkness * fade * edge * fog
//
// edge fades the blob out as its centre nears the end of the floor (within
// radius of a nav region's walk-off edge: other region edges are a player
// radius in from a wall or a drop, so the floor goes on past them), fog as
// the centre goes into the fog. SplashEdit's scene view draws the same formula
// (core/shadow.hh in splashedit-ng).

namespace psxsplash {

/// Shadows a scene can hold; the loader drops the rest.
static constexpr int MAX_SCENE_SHADOWS = 32;

enum ShadowMode : uint8_t {
    SHADOW_OFF = 0,
    SHADOW_BLOB = 1,
    /// The caster's own triangles flattened onto the floor plane along the
    /// light, drawn with the GPU mask bit set and checked so overlapping
    /// triangles darken each pixel once (shadowrender.cpp).
    SHADOW_SILHOUETTE = 2,
    /// The same for a closed mesh: every triangle edge has a second triangle
    /// running along it the other way. Whatever light a back throws a shadow
    /// from hits a front first, so the backs are left out.
    SHADOW_SILHOUETTE_CLOSED = 3,
};
inline bool isShadow(uint8_t mode) { return mode >= SHADOW_BLOB && mode <= SHADOW_SILHOUETTE_CLOSED; }

/// A shadow as stored in the splashpack (v28). The shadow table is a uint16
/// count and the sun's direction (sunSlopes, 0 in packs made before
/// silhouettes), then `count` of these.
struct ShadowRecord {
    uint16_t gameObjectIndex;
    uint8_t mode;         ///< ShadowMode
    uint8_t darkness;     ///< 0..255, subtracted from the floor (a blob: at its centre)
    uint16_t size;        ///< 20.12 position units: a blob's radius on the ground; a silhouette's fade near a walk-off edge
    uint16_t fadeHeight;  ///< height at which the shadow is gone, 20.12 position units
};
static_assert(sizeof(ShadowRecord) == 8, "ShadowRecord must be 8 bytes");

namespace shadowmath {

static constexpr int kRimVerts = 8;
/// cos / sin of i * 45 degrees, 4.12.
static constexpr int32_t kRimCos[kRimVerts] = {4096, 2896, 0, -2896, -4096, -2896, 0, 2896};
static constexpr int32_t kRimSin[kRimVerts] = {0, 2896, 4096, 2896, 0, -2896, -4096, -2896};

/// Copies the blob and silhouette records of a shadow table (`table` points at
/// its count) whose object index is below objectCount into out, at most max of
/// them, and returns how many. Records of any other mode are left out.
inline int parseTable(const uint8_t* table, uint16_t objectCount, ShadowRecord* out, int max) {
    uint16_t count = (uint16_t)(table[0] | (table[1] << 8));
    const uint8_t* p = table + 4;
    int n = 0;
    for (uint16_t i = 0; i < count && n < max; i++, p += sizeof(ShadowRecord)) {
        ShadowRecord r;
        r.gameObjectIndex = (uint16_t)(p[0] | (p[1] << 8));
        r.mode = p[2];
        r.darkness = p[3];
        r.size = (uint16_t)(p[4] | (p[5] << 8));
        r.fadeHeight = (uint16_t)(p[6] | (p[7] << 8));
        if (!isShadow(r.mode) || r.gameObjectIndex >= objectCount) continue;
        out[n++] = r;
    }
    return n;
}

/// How much of the blob is left at height h above the floor, 4.12: 4096 on
/// the floor (or below it), 0 at fadeHeight and above.
inline int32_t heightFade(int32_t h, int32_t fadeHeight) {
    if (h <= 0) return 4096;
    if (fadeHeight <= 0 || h >= fadeHeight) return 0;
    // fadeHeight is a uint16, so the shifted numerator fits 32 bits (the
    // engine links no 64-bit division).
    return ((fadeHeight - h) << 12) / fadeHeight;
}

/// Fade for a centre edgeDist from the end of the floor, 4.12: 4096 at radius
/// or further, falling linearly to 0 at the edge.
inline int32_t edgeFade(int32_t edgeDist, int32_t radius) {
    if (radius <= 0 || edgeDist >= radius) return 4096;
    if (edgeDist <= 0) return 0;
    return (edgeDist << 12) / radius;  // edgeDist < radius <= 0xFFFF
}

/// The renderer's per-vertex fog amount at depth sz (processTriangle), 4.12.
inline int32_t fogAmount(int32_t sz, int32_t fogFarSZ) { return fade::fogIR(sz, fogFarSZ); }

inline int32_t blobRadius(uint16_t size, int32_t fade) { return (int32_t)(((int64_t)size * fade) >> 12); }

/// The centre's colour: darkness scaled by three 4.12 factors.
inline uint8_t blobDarkness(uint8_t darkness, int32_t fade, int32_t edge, int32_t fogKeep) {
    int64_t d = (int64_t)darkness * fade;
    d = (d * edge) >> 12;
    d = (d * fogKeep) >> 24;
    if (d < 0) d = 0;
    if (d > 255) d = 255;
    return (uint8_t)d;
}

// Silhouettes. A point p goes along the light L (Y down, so L.y > 0 for a
// light above) until it meets the floor plane through the point under the
// caster. Relative to that point the plane is y = a*x + b*z, and with the
// light's slopes sx = L.x / L.y, sz = L.z / L.y the move is p' = p + d * (sx,
// 1, sz) where d = (a*x + b*z - y) / k, k = 1 - a*sx - b*sz. That is linear in
// p, so it is a 3x3 matrix the renderer folds into the GTE rotation, and the
// caster's own vertices go through RTPT unchanged.

/// Light slopes are clamped to this along X and along Z (4.12): a lower light
/// casts as if it stood higher.
static constexpr int32_t kMaxLightSlope = 2 * 4096;
/// Floor slopes are clamped to this (4.12, 45 degrees).
static constexpr int32_t kMaxFloorSlope = 4096;
/// k (4.12) is kept to this or more by turning the light upright: where it
/// grazes the floor the shadow would run off to infinity, and the matrix's
/// entries past the GTE's 8.0.
static constexpr int32_t kMinFlattenK = 2048;

/// The sun's slopes, 4.12, from the shadow table's second word: two signed
/// bytes, X then Z, in 1/64. 0 is straight down.
inline void sunSlopes(const uint8_t* table, int32_t& sx, int32_t& sz) {
    sx = (int8_t)table[2] * 64;
    sz = (int8_t)table[3] * 64;
}

/// Mixes the light a silhouette falls away from: every point light that
/// reaches the caster pulls by its strength there, and what they leave (all of
/// it with none in range) is the sun's. A light's pull goes to zero at the end
/// of its range and as it sinks level with the caster, so a shadow turns as
/// its caster walks from one light to the next and never jumps.
struct LightMix {
    /// A light pulls less from below this share of its range above the caster.
    static constexpr int kLowLightShift = 4;

    int32_t weight = 0;     ///< 4.12, summed
    int32_t x = 0, z = 0;  ///< weight times slope, >> 2

    /// (dx, dy, dz) from the light to the caster, Y down.
    void add(int32_t dx, int32_t dy, int32_t dz, int32_t radius, uint16_t intensity) {
        if (dy <= 0 || radius <= 0) return;
        if (dx >= radius || dx <= -radius || dy >= radius || dz >= radius || dz <= -radius) return;
        // Under 2^14, so three squares fit 32 bits; all are less than radius.
        while (radius >= (1 << 14)) { dx >>= 1; dy >>= 1; dz >>= 1; radius >>= 1; }
        if (dy <= 0) return;
        uint32_t r2 = (uint32_t)(radius * radius), d2 = (uint32_t)(dx * dx + dy * dy + dz * dz);
        if (d2 >= r2) return;
        while (r2 >= (1u << 19)) { r2 >>= 1; d2 >>= 1; }
        int32_t w = (int32_t)(((r2 - d2) << 12) / r2);
        w = (int32_t)(((uint32_t)intensity * (uint32_t)w) >> 12);
        // Less for one hardly above the caster, whichever side it is on.
        const int32_t low = radius >> kLowLightShift;
        if (dy < low) w = w * dy / low;
        int32_t sx = (dx << 12) / dy, sz = (dz << 12) / dy;
        const int32_t ax = sx < 0 ? -sx : sx, az = sz < 0 ? -sz : sz;
        const int32_t steep = ax > az ? ax : az;
        if (steep > kMaxLightSlope) {
            // Lower than the clamp: along the same heading, and weaker.
            const int32_t k = (kMaxLightSlope << 12) / steep;
            sx = (sx >> 6) * k >> 6;
            sz = (sz >> 6) * k >> 6;
            w = (w * k) >> 12;
        }
        weight += w;
        x += (w >> 2) * sx;
        z += (w >> 2) * sz;
    }

    /// The slopes to cast along, with the sun's in and the mix out.
    void finish(int32_t& sx, int32_t& sz) const {
        const int32_t w = weight >> 2;
        if (w <= 0) return;
        const int32_t k = weight < 4096 ? weight : 4096;
        sx = (x / w * k + sx * (4096 - k)) >> 12;
        sz = (z / w * k + sz * (4096 - k)) >> 12;
    }
};

inline int16_t clamp16(int32_t v) { return (int16_t)(v > 0x7FFF ? 0x7FFF : v < -0x7FFF ? -0x7FFF : v); }

/// The flatten matrix (4.12, row-major) for light slopes sx, sz and floor
/// slopes a, b.
inline void flattenMatrix(int32_t sx, int32_t sz, int32_t a, int32_t b, int16_t out[9]) {
    if (a > kMaxFloorSlope) a = kMaxFloorSlope;
    if (a < -kMaxFloorSlope) a = -kMaxFloorSlope;
    if (b > kMaxFloorSlope) b = kMaxFloorSlope;
    if (b < -kMaxFloorSlope) b = -kMaxFloorSlope;
    int32_t k = 4096 - ((a * sx + b * sz) >> 12);
    if (k < kMinFlattenK) {
        const int32_t keep = ((4096 - kMinFlattenK) << 12) / (4096 - k);
        sx = (sx * keep) >> 12;
        sz = (sz * keep) >> 12;
        k = 4096 - ((a * sx + b * sz) >> 12);
    }
    out[0] = clamp16(4096 + (sx * a) / k);
    out[1] = clamp16(-(sx << 12) / k);
    out[2] = clamp16((sx * b) / k);
    out[3] = clamp16((a << 12) / k);
    out[4] = clamp16(4096 - (4096 << 12) / k);
    out[5] = clamp16((b << 12) / k);
    out[6] = clamp16((sz * a) / k);
    out[7] = clamp16(-(sz << 12) / k);
    out[8] = clamp16(4096 + (sz * b) / k);
}

/// out = m * v, m 4.12, v and out in position units.
inline void apply(const int16_t m[9], int32_t vx, int32_t vy, int32_t vz, int32_t& ox, int32_t& oy, int32_t& oz) {
    ox = (int32_t)(((int64_t)m[0] * vx + (int64_t)m[1] * vy + (int64_t)m[2] * vz) >> 12);
    oy = (int32_t)(((int64_t)m[3] * vx + (int64_t)m[4] * vy + (int64_t)m[5] * vz) >> 12);
    oz = (int32_t)(((int64_t)m[6] * vx + (int64_t)m[7] * vy + (int64_t)m[8] * vz) >> 12);
}

// Depth order. A floor triangle goes in the bucket of its deepest corner, so
// a shadow triangle in front of its own nearest corner's depth is drawn after
// every floor triangle under it, however the floor is cut up. The buckets are
// steps from the caster's: near its feet all of the shadow stays in that one,
// which the caster draws in front of (Renderer::setCasterCap).

static constexpr int kDepthSteps = 16;
/// Step i starts this far from the caster's bucket, in SZ.
static constexpr int16_t kDepthStep[kDepthSteps] = {0,   16,  24,  32,  48,  64,  96,   128,
                                                    192, 256, 384, 512, 768, 1024, 1536, 2048};

/// The depth at which a shadow triangle is cut in two: what is beyond it goes
/// in the caster's shadow bucket or deeper, so the caster stays in front of
/// what lies under it. `reach` is how far the caster's footprint comes towards
/// the camera from its floor point, 0 for the parts beside it.
inline int32_t depthCut(int32_t casterBucket, int32_t reach) {
    return casterBucket + otdepth::kShadowDepthBias - (reach > kDepthStep[1] ? reach : kDepthStep[1]) + 1;
}

/// The bucket for a shadow triangle whose nearest corner is minZ, from the
/// caster's shadow bucket (its floor point's depth less kShadowDepthBias) and
/// depthCut, never under lowest. `step` is the same for two triangles exactly when the
/// bucket is: 0..30.
inline int32_t depthBucket(int32_t casterBucket, int32_t cut, int32_t minZ, int32_t lowest, int& step) {
    const int32_t rel = minZ - otdepth::kShadowDepthBias - casterBucket;
    int i = 0;
    if (rel < 0) {
        // Rounded towards the camera.
        while (i < kDepthSteps - 1 && kDepthStep[i] < -rel && casterBucket - kDepthStep[i] > lowest) i++;
        if (minZ >= cut) i = 0;
        step = kDepthSteps - 1 + i;
        const int32_t b = casterBucket - kDepthStep[i];
        return b < lowest ? lowest : b;
    }
    while (i < kDepthSteps - 1 && kDepthStep[i + 1] <= rel) i++;
    step = kDepthSteps - 1 - i;
    return casterBucket + kDepthStep[i];
}

}  // namespace shadowmath
}  // namespace psxsplash
