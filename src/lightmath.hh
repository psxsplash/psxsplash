#pragma once

#include <stdint.h>

// Dynamic point-light arithmetic, free of psyqo and the GTE so that
// tests/host/test_light.cpp can compile this exact code natively. lightgte.hh
// feeds it dot products it computes on the GTE; everything else about a light -
// culling, the object-space transform, falloff and N.L - is here.
//
// Model, per lit point:
//
//   colour = clamp(baked + sum_i colour_i * intensity_i * (1 - d/r) * max(0, N.L))
//
// d is the point-to-light distance, r the light radius. A flat mesh is lit at
// each triangle's first vertex, a smooth one at every vertex with its own normal.

namespace psxsplash {

/// Lights the scene can hold. Lua can enable, disable and move any of them.
static constexpr int MAX_SCENE_LIGHTS = 16;

/// Lights that can affect one mesh at once. A mesh touched by more keeps the
/// first four in scene order.
static constexpr int MAX_LIGHTS_PER_MESH = 4;

/// A point light in world space. Positions and radius share the fixed-point
/// 20.12 space of GameObject positions.
struct PointLight {
    int32_t x, y, z;
    int32_t radius;
    uint16_t intensity;  ///< 4.12, 4096 = 1.0
    uint8_t r, g, b;
    uint8_t enabled;
};

namespace lightmath {

/// Positions are scaled by a power of two, per object, so that the largest
/// coordinate or radius in it is as big as it can be and at most this, which
/// keeps light - vertex inside the GTE's 16-bit IR registers and its squared
/// length inside 32 bits (12 * 8192^2 < 2^31). At the default scale of 100 a
/// metre is 41 units, so small rooms scale up: the shift goes down to -3, where
/// the scale reaches the end of a GTE matrix entry.
static constexpr int32_t kOperandMax = 8191;
static constexpr int kMinShift = -3;

/// v >> shift rounded, or v << -shift, for the light's position.
inline int32_t shiftRound(int32_t v, int shift) {
    return shift > 0 ? (v + (1 << (shift - 1))) >> shift : v * (1 << -shift);
}

/// One light prepared for one object: moved into the object's local space and
/// scaled by that object's shift.
struct ObjectLight {
    int32_t lx, ly, lz;     ///< object-local position, shifted
    int32_t radius;         ///< shifted, at least 1
    int32_t radiusSq;       ///< radius * radius
    uint8_t tShift;         ///< radiusSq << tShift lands in [2^31, 2^32)
    uint32_t invRadiusSq;   ///< 2^52 / (radiusSq << tShift)
    uint32_t invRadius;     ///< 0xFFFFFFFF / radius
    int32_t cr, cg, cb;     ///< colour * intensity, 0..4080
    uint8_t sceneIndex;     ///< which PointLight this came from
    /// lutColour() for every t >> kColourLutShift.
    const uint32_t* colourLut;
};

struct ObjectLights {
    ObjectLight lights[MAX_LIGHTS_PER_MESH];
    int count = 0;
    int shift = kMinShift;
    /// -4096 / 2^shift: the diagonal of the GTE matrix that takes a raw vertex
    /// to shifted units.
    int32_t vertexScale = 0;
};

/// light - vertex on one axis, in shifted units, rounded the way the GTE's
/// MVMVA does it (sf=1): ((L << 12) + vertexScale * v) >> 12.
inline int32_t lightDelta(const ObjectLights& ol, int32_t l, int32_t v) {
    return ((l << 12) + ol.vertexScale * v) >> 12;
}

/// True if the sphere (cx,cy,cz,radius) reaches the box. All 20.12.
bool sphereTouchesAABB(int32_t cx, int32_t cy, int32_t cz, int32_t radius,
                       const int32_t boxMin[3], const int32_t boxMax[3]);

/// Select the enabled lights reaching the object's world AABB and move them into
/// its local space. `rot` is the object's rotation, rows first, 4.12; local =
/// rot^T * (light - position). Returns the number of lights kept.
int prepare(const PointLight* lights, int lightCount, const int32_t position[3],
            const int32_t rot[3][3], const int32_t aabbMin[3], const int32_t aabbMax[3],
            ObjectLights& out);

/// k(t) = (1 - sqrt(t)) / sqrt(t) at the centre of bin i of t = d^2/r^2 in
/// 1024ths, 6.10. Entries below kExactBins are unused: shade() takes
/// termExact() there.
static constexpr uint32_t kLutBins = 1024;
struct FalloffLut {
    uint16_t k[kLutBins];
};
extern const FalloffLut kFalloffLut;
static constexpr uint32_t kExactBins = kLutBins / 16;

/// High word of a 32x32 unsigned product: one multu and an mfhi.
inline uint32_t mulhi(uint32_t a, uint32_t b) { return (uint32_t)(((uint64_t)a * b) >> 32); }

/// term() within r/4 of the light, where 1/sqrt(t) is too steep for the table:
/// a square root and two divides.
int32_t termExact(const ObjectLight& light, int32_t distSq, int32_t nd);

/// t = falloff times cosine, 4.12 (0..4096), is quantised to 129 steps, so a
/// light's whole colour response is a 129-entry table the renderer keeps per light.
static constexpr int kColourLutShift = 5;
static constexpr int kColourLutSize = (4096 >> kColourLutShift) + 1;

/// Packed 0x00BBGGRR of colour * t, each channel saturated to 255, with t
/// quantised to the colour table's step.
inline uint32_t lutColour(int32_t cr, int32_t cg, int32_t cb, int32_t t) {
    const int32_t tq = (t >> kColourLutShift) << kColourLutShift;
    int32_t r = (cr * tq) >> 12, g = (cg * tq) >> 12, b = (cb * tq) >> 12;
    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (b > 255) b = 255;
    return (uint32_t)r | ((uint32_t)g << 8) | ((uint32_t)b << 16);
}

/// Falloff times cosine for one point and one light, or 0 if the point faces
/// away, for a caller that has checked distSq < radiusSq. d = light - point,
/// shifted: distSq = d.d and nd = N.d with N the 4.12 normal.
///
/// The table multiplies k by (N.d) / r, which is cos * sqrt(t), so the product
/// is cos * (1 - d/r) with no square root and no divide.
[[gnu::always_inline]] inline int32_t shadeInRange(const ObjectLight& light, int32_t distSq, int32_t nd) {
    if (nd < 0) return 0;
    // 1024 * distSq / radiusSq, under 1024 since distSq < radiusSq; the
    // shifted distSq stays under radiusSq << tShift <= 2^32.
    uint32_t bin = mulhi((uint32_t)distSq << light.tShift, light.invRadiusSq) >> 10;
    if (bin < kExactBins) return termExact(light, distSq, nd);
    // q * k is cos * (1 - d/r) <= 4096; the table cannot push it past that by
    // more than its rounding, so there is no clamp.
    int32_t q = (int32_t)mulhi((uint32_t)nd, light.invRadius);  // cos * d / r, 4.12
    return (q * (int32_t)kFalloffLut.k[bin]) >> 10;
}

[[gnu::always_inline]] inline int32_t shade(const ObjectLight& light, int32_t distSq, int32_t nd) {
    if (distSq >= light.radiusSq) return 0;
    return shadeInRange(light, distSq, nd);
}

/// Saturating add of a packed 0x00BBGGRR (each byte <= 255) to the colour
/// bytes of a packed psyqo::Color, keeping its top byte. A plain add is right
/// unless a byte carries into the next, which the xor test catches; only then
/// does it take the per-byte saturating path.
inline uint32_t addClampPackedSlow(uint32_t c, uint32_t p) {
    const uint32_t lo7 = 0x7F7F7F, hi1 = 0x808080;
    uint32_t s = ((c & lo7) + (p & lo7)) ^ ((c ^ p) & hi1);       // bytewise sum mod 256
    uint32_t carry = ((c & p) | ((c | p) & ~s)) & hi1;            // carry out of each byte
    carry >>= 7;
    return ((s | ((carry << 8) - carry)) & 0xFFFFFF) | (c & 0xFF000000);
}

[[gnu::always_inline]] inline uint32_t addClampPacked(uint32_t c, uint32_t p) {
    uint32_t sum = c + p;
    if (((c ^ p ^ sum) & 0x01010100) == 0) return sum;
    return addClampPackedSlow(c, p);
}

/// What the lights add at one point, as a packed 0x00BBGGRR, or 0 when none
/// reaches it. v is a raw int16 vertex, n a 4.12 normal. This is the CPU
/// statement of what pointLightsAt() in lightgte.hh computes on the GTE; the two
/// must agree exactly.
inline uint32_t pointLightsAt(const ObjectLights& ol, const int16_t v[3], const int16_t n[3]) {
    uint32_t p = 0;
    for (int i = 0; i < ol.count; i++) {
        const ObjectLight& l = ol.lights[i];
        const int32_t dx = lightDelta(ol, l.lx, v[0]), dy = lightDelta(ol, l.ly, v[1]), dz = lightDelta(ol, l.lz, v[2]);
        int32_t t = shade(l, dx * dx + dy * dy + dz * dz, n[0] * dx + n[1] * dy + n[2] * dz);
        if (t == 0) continue;
        p = addClampPacked(p, lutColour(l.cr, l.cg, l.cb, t));
    }
    return p;
}

/// baked + add, clamped to a colour byte.
inline uint8_t addClamp(uint8_t baked, int32_t add) {
    int32_t v = baked + add;
    return v > 255 ? 255 : (uint8_t)v;
}

}  // namespace lightmath
}  // namespace psxsplash
