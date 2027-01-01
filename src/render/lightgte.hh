#pragma once

#include <psyqo/gte-kernels.hh>
#include <psyqo/gte-registers.hh>
#include <psyqo/matrix.hh>
#include <psyqo/primitives/common.hh>

#include "../math/lightmath.hh"
#include "../mesh/mesh.hh"
#include "../mesh/vertexnormal.hh"

// The GTE half of the point lights. Split from renderer.cpp so a standalone
// program can run it on the GTE and compare against the host-tested lightmath.

namespace psxsplash {

// Raw GTE moves. psyqo's write<>/readRaw<> are not always
// inlined at -Os, and a call per register move costs more than the lighting.
// Control register writes end with the two instructions the GTE needs before a
// command reads them, gteMtc2V0() leaves them to its caller; reads carry the one-instruction load delay.
[[gnu::always_inline]] inline void gteMtc2V0(uint32_t xy, uint32_t z) {
    asm volatile(".set push\n\t.set noreorder\n\tmtc2 %0, $0\n\tmtc2 %1, $1\n\t.set pop" : : "r"(xy), "r"(z));
}
[[gnu::always_inline]] inline void gteSetBK(uint32_t x, uint32_t y, uint32_t z) {
    asm volatile("ctc2 %0, $13\n\tctc2 %1, $14\n\tctc2 %2, $15\n\tnop\n\tnop" : : "r"(x), "r"(y), "r"(z));
}
[[gnu::always_inline]] inline void gteSetL1(uint32_t xy, uint32_t z) {
    asm volatile("ctc2 %0, $8\n\tctc2 %1, $9\n\tnop\n\tnop" : : "r"(xy), "r"(z));
}
/// MAC1 + MAC2 + MAC3: three reads sharing one load-delay slot.
[[gnu::always_inline]] inline int32_t gteMacSum() {
    int32_t a, b, c;
    asm volatile(".set push\n\t.set noreorder\n\tmfc2 %0, $25\n\tmfc2 %1, $26\n\tmfc2 %2, $27\n\tnop\n\t.set pop"
                 : "=&r"(a), "=&r"(b), "=&r"(c));
    return a + b + c;
}
[[gnu::always_inline]] inline int32_t gteMac(int which) {
    int32_t v;
    if (which == 1) asm volatile("mfc2 %0, $25\n\tnop" : "=r"(v));
    else if (which == 2) asm volatile("mfc2 %0, $26\n\tnop" : "=r"(v));
    else asm volatile("mfc2 %0, $27\n\tnop" : "=r"(v));
    return v;
}

/// GTE state for pointLightsAt(): the colour matrix is -I scaled by the object's
/// shift, so an MVMVA with the background colour vector as translation computes
/// BK - V0 >> shift from a raw vertex in V0, and the light matrix's other two
/// rows are zero (its first row takes the normal). BK holds the light; with a
/// single light it is loaded here, once per object.
inline void loadLightState(const lightmath::ObjectLights& ol) {
    using namespace psyqo::GTE;
    psyqo::Matrix33 negI = {}, zero = {};
    negI.vs[0].x.value = ol.vertexScale;
    negI.vs[1].y.value = ol.vertexScale;
    negI.vs[2].z.value = ol.vertexScale;
    writeSafe<PseudoRegister::Color>(negI);
    writeSafe<PseudoRegister::Light>(zero);
    if (ol.count == 1) gteSetBK(ol.lights[0].lx, ol.lights[0].ly, ol.lights[0].lz);
}

/// What the object's lights add at one point with normal n, as a packed
/// 0x00BBGGRR. Per light, on the GTE: d = light - v (MVMVA, colour matrix, BK),
/// d*d (SQR), and N.d (MVMVA, light matrix row 0 = normal). Matches
/// lightmath::pointLightsAt() exactly. Touches V0, IR and MAC only, so the
/// rotation and translation the next triangle projects with are left alone.
[[gnu::always_inline]] inline uint32_t pointLightsAt(const lightmath::ObjectLights& ol, uint32_t vxy, uint32_t vz,
                                                     uint32_t nxy, uint32_t nz) {
    using namespace psyqo::GTE;
    gteMtc2V0(vxy, vz);

    if (ol.count == 1) {
        // The common case, without the loop: BK already holds the light.
        const lightmath::ObjectLight& l = ol.lights[0];
        Kernels::mvmva<Kernels::MX::LC, Kernels::MV::V0, Kernels::TV::BK, Kernels::Shifted>();
        Kernels::sqr<Kernels::Unshifted>();
        int32_t distSq = gteMacSum();
        if (distSq >= l.radiusSq) return 0;
        // Points out of range, often half of a lit mesh, stop above this line.
        gteSetL1(nxy, nz);
        Kernels::mvmva<Kernels::MX::LC, Kernels::MV::V0, Kernels::TV::BK, Kernels::Shifted>();
        Kernels::mvmva<Kernels::MX::LL, Kernels::MV::IR, Kernels::TV::Zero, Kernels::Unshifted>();
        int32_t t = lightmath::shadeInRange(l, distSq, gteMac(1));
        return t == 0 ? 0 : l.colourLut[t >> lightmath::kColourLutShift];
    }

    // Each light's colour comes out of its table (lightmath::lutColour), and
    // lights combine with the same saturating add as the baked colour.
    gteSetL1(nxy, nz);
    uint32_t p = 0;
    for (int i = 0; i < ol.count; i++) {
        const lightmath::ObjectLight& l = ol.lights[i];
        gteSetBK(l.lx, l.ly, l.lz);
        Kernels::mvmva<Kernels::MX::LC, Kernels::MV::V0, Kernels::TV::BK, Kernels::Shifted>();
        Kernels::sqr<Kernels::Unshifted>();
        int32_t distSq = gteMacSum();
        if (distSq >= l.radiusSq) continue;
        // SQR consumed IR; rebuild d there and dot it against the normal.
        Kernels::mvmva<Kernels::MX::LC, Kernels::MV::V0, Kernels::TV::BK, Kernels::Shifted>();
        Kernels::mvmva<Kernels::MX::LL, Kernels::MV::IR, Kernels::TV::Zero, Kernels::Unshifted>();
        int32_t t = lightmath::shadeInRange(l, distSq, gteMac(1));
        if (t == 0) continue;
        p = lightmath::addClampPacked(p, l.colourLut[t >> lightmath::kColourLutShift]);
    }
    return p;
}

/// A vector's x and y as the one word the GTE takes them in.
[[gnu::always_inline]] inline uint32_t packXY(int32_t x, int32_t y) { return (uint32_t)(x & 0xFFFF) | ((uint32_t)y << 16); }

/// Flat point lighting: one colour for the whole triangle, evaluated at its
/// first vertex and added to all three baked vertex colours. The first vertex
/// rather than the centroid: the centroid costs a fifth of the whole path, and
/// v0 goes into the GTE straight from the triangle.
[[gnu::always_inline]] inline void applyPointLightsFlat(const lightmath::ObjectLights& ol, const Tri& tri,
                                                        psyqo::Color c[3]) {
    // Tri is 4-aligned and v0 sits at offset 0, so x and y load as one word.
    const uint32_t p = pointLightsAt(ol, *reinterpret_cast<const uint32_t*>(&tri.v0), (uint32_t)(int32_t)tri.v0.z.value,
                                     packXY(tri.normal.x.value, tri.normal.y.value), (uint32_t)(int32_t)tri.normal.z.value);
    if (p == 0) return;
    for (int i = 0; i < 3; i++) c[i].packed = lightmath::addClampPacked(c[i].packed, p);
}

/// Smooth point lighting: the same at each vertex, with that vertex's normal.
/// Triangles sharing a vertex and its normal get one colour there, so the light
/// runs across their edges without a step.
inline void applyPointLightsSmooth(const lightmath::ObjectLights& ol, const Tri& tri, psyqo::Color c[3]) {
    uint32_t nxy = packXY(tri.normal.x.value, tri.normal.y.value), nz = (uint32_t)(int32_t)tri.normal.z.value;
    // The other two normals, in the triangle's spare bytes (vertexnormal.hh).
    const uint32_t n12 = tri.colorA.user | ((uint32_t)tri.colorB.user << 8) | ((uint32_t)tri.colorC.user << 16);
    const uint32_t spare[2] = {n12, (n12 >> vertexnormal::kBits) | ((uint32_t)tri.uvC.user << (24 - vertexnormal::kBits))};
    const bool ownNormals = (n12 | tri.uvC.user) != 0;
    const psyqo::GTE::PackedVec3* v = &tri.v0;
    for (int i = 0; i < 3; i++) {
        if (i > 0 && ownNormals) {
            const uint32_t n = spare[i - 1];
            nxy = packXY(vertexnormal::x(n), vertexnormal::y(n));
            nz = (uint32_t)vertexnormal::z(n);
        }
        const uint32_t p = pointLightsAt(ol, packXY(v[i].x.value, v[i].y.value), (uint32_t)(int32_t)v[i].z.value, nxy, nz);
        if (p != 0) c[i].packed = lightmath::addClampPacked(c[i].packed, p);
    }
}

}  // namespace psxsplash
