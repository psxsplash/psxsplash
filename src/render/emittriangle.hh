#pragma once

// Renderer::emitTriangle, inlined into every path that draws a triangle.

#include <psyqo/primitives/control.hh>
#include <psyqo/primitives/triangles.hh>

#include "../facing.hh"
#include "internal.hh"

// Per-vertex fog blend for untextured triangles: interpolate vertex color toward fog color.
static inline psyqo::Color fogBlend(psyqo::Color vc, int32_t ir0, psyqo::Color fogC) {
    if (ir0 <= 0) return vc;
    if (ir0 >= 4096) return fogC;
    int32_t keep = 4096 - ir0;
    return {
        .r = (uint8_t)((vc.r * keep + fogC.r * ir0) >> 12),
        .g = (uint8_t)((vc.g * keep + fogC.g * ir0) >> 12),
        .b = (uint8_t)((vc.b * keep + fogC.b * ir0) >> 12),
    };
}

static inline psyqo::Color fogTexColor(psyqo::Color vc, int32_t ir) {
    if (ir <= 0) return vc;
    if (ir >= 4096) return {.r = 0, .g = 0, .b = 0};
    int32_t keep = 4096 - ir;
    return {
        .r = (uint8_t)((vc.r * keep) >> 12),
        .g = (uint8_t)((vc.g * keep) >> 12),
        .b = (uint8_t)((vc.b * keep) >> 12),
    };
}

// The leaf both processTriangle and clipTriangle end in: per-vertex fog from
// sz, lights, and the primitives, at ordering-table depth zIndex.
void psxsplash::Renderer::emitTriangle(const Tri& tri, const psyqo::Vertex& p0, const psyqo::Vertex& p1,
                                       const psyqo::Vertex& p2, const int32_t sz[3], int32_t zIndex,
                                       int32_t fogFarSZ, OT& ot, Balloc& balloc,
                                       psyqo::PrimPieces::UVCoords uvOffset, const EnvUV* env) {
    // The most one triangle allocates: fog pass, two blend modes, shine pass and
    // the triangle, with the capture tags of the fog pass and the triangle.
    // Below that plus the reserve splitTriangle keeps for what draws after
    // the world, the triangle is not drawn and counted in `full`.
    constexpr size_t kMaxTriangleBytes = 3 * sizeof(psyqo::Fragments::SimpleFragment<psyqo::Prim::GouraudTexturedTriangle>) +
                                         2 * sizeof(psyqo::Fragments::SimpleFragment<psyqo::Prim::TPage>) +
                                         2 * sizeof(CaptureTagWords);
    if (__builtin_expect(balloc.remaining() < kMaxTriangleBytes + (m_bumpSize >> 3), 0)) {
        RENDER_LOST(m_lost.full++);
        return;
    }
    // Per-vertex fog and edge fade. zIndex is at least the largest SZ: a
    // triangle wholly before the fade start pays one compare.
    int32_t fogIR[3] = {0, 0, 0};
    if (UNLIKELY(zIndex > m_fadeStartSZ)) fadeTriangle(sz[0], sz[1], sz[2], fogFarSZ, m_edgeSZ, fogIR);
    // A decal goes in front of the surface it lies on (whose children, when the
    // surface was split, are nearer than it): every path ends here, so this is
    // the one place the bias is applied, after the fade test above.
    if (tri.flags & DECAL_FLAG) zIndex = otdepth::decalBucket(zIndex, WORLD_DEPTH_MIN);

    psyqo::Color corner[3] = {tri.colorA, tri.colorB, tri.colorC};
#if PSXSPLASH_FEATURE_LIGHTS
    if (UNLIKELY(m_objLit) && !(tri.flags & SPLIT_LIT_FLAG)) lightTriangle(tri, corner);
#endif
    psyqo::Color cA = corner[0], cB = corner[1], cC = corner[2];
    bool hasFog = fogIR[0] > 0 || fogIR[1] > 0 || fogIR[2] > 0;
    // A blended triangle leaves the additive blend behind it as every other
    // does. In the fog, one that is added or subtracted fades to nothing.
    using Blend = psyqo::Prim::TPageAttr::SemiTrans;
    const bool blended = UNLIKELY(tri.flags & BLEND_FLAG);
    const Blend blend = blended ? tri.blendMode() : Blend::FullBackAndFullFront;
    const bool restore = blend != Blend::FullBackAndFullFront;
    const bool mixed = tri.flags & BLEND_MIXED_FLAG;
    const bool fades = blended && !mixed && blend != Blend::HalfBackAndHalfFront;

    // What draws after the triangle is inserted first, and so allocated first:
    // a capture tag has to follow its primitive in memory.
    if (UNLIKELY(tri.isUntextured())) {
        if (hasFog && fades) {
            cA = fogTexColor(cA, fogIR[0]);
            cB = fogTexColor(cB, fogIR[1]);
            cC = fogTexColor(cC, fogIR[2]);
        } else if (hasFog) {
            cA = fogBlend(cA, fogIR[0], m_fog.color);
            cB = fogBlend(cB, fogIR[1], m_fog.color);
            cC = fogBlend(cC, fogIR[2], m_fog.color);
        }
#if PSXSPLASH_FEATURE_SHINE
        if (UNLIKELY(env != nullptr)) insertShinePass(p0, p1, p2, *env, fogIR, false, ot, balloc, zIndex);
#endif
        if (UNLIKELY(restore)) insertBlend(Blend::FullBackAndFullFront, ot, balloc, zIndex);
        auto& p = balloc.allocateFragment<psyqo::Prim::GouraudTriangle>();
        p.primitive.pointA = p0; p.primitive.pointB = p1; p.primitive.pointC = p2;
        p.primitive.setColorA(cA); p.primitive.setColorB(cB); p.primitive.setColorC(cC);
        if (UNLIKELY(blended)) p.primitive.setSemiTrans();
        else p.primitive.setOpaque();
        ot.insert(p, zIndex);
        if (UNLIKELY(m_tagOn)) appendCaptureTag(p, sizeof(p), tri, zIndex, kCaptureTagMain, balloc);
        // Drawn before it: an untextured primitive has no blend mode of its own.
        if (UNLIKELY(blended)) insertBlend(blend, ot, balloc, zIndex);
    } else if (UNLIKELY(hasFog)) {
        psyqo::Color texA = fogTexColor(cA, fogIR[0]);
        psyqo::Color texB = fogTexColor(cB, fogIR[1]);
        psyqo::Color texC = fogTexColor(cC, fogIR[2]);

        if (!fades) insertFogPass(tri, p0, p1, p2, uvOffset, fogIR, blended && !mixed ? 1 : 0, ot, balloc, zIndex);

#if PSXSPLASH_FEATURE_SHINE
        if (UNLIKELY(env != nullptr)) insertShinePass(p0, p1, p2, *env, fogIR, !fades, ot, balloc, zIndex);
#endif
        if (UNLIKELY(restore)) insertBlend(Blend::FullBackAndFullFront, ot, balloc, zIndex);
        auto& texP = balloc.allocateFragment<psyqo::Prim::GouraudTexturedTriangle>();
        texP.primitive.pointA = p0; texP.primitive.pointB = p1; texP.primitive.pointC = p2;
        texP.primitive.uvA.u = tri.uvA.u + uvOffset.u; texP.primitive.uvA.v = tri.uvA.v + uvOffset.v;
        texP.primitive.uvB.u = tri.uvB.u + uvOffset.u; texP.primitive.uvB.v = tri.uvB.v + uvOffset.v;
        texP.primitive.uvC.u = tri.uvC.u + uvOffset.u; texP.primitive.uvC.v = tri.uvC.v + uvOffset.v;
        texP.primitive.tpage = tri.tpage;
        texP.primitive.tpage.set(blend);
        psyqo::PrimPieces::ClutIndex clut(tri.clutX, tri.clutY);
        texP.primitive.clutIndex = clut;
        texP.primitive.setColorA(texA); texP.primitive.setColorB(texB); texP.primitive.setColorC(texC);
        if (UNLIKELY(blended)) texP.primitive.setSemiTrans();
        else texP.primitive.setOpaque();
        ot.insert(texP, zIndex);
        if (UNLIKELY(m_tagOn)) appendCaptureTag(texP, sizeof(texP), tri, zIndex, kCaptureTagMain, balloc);
    } else {

#if PSXSPLASH_FEATURE_SHINE
        if (UNLIKELY(env != nullptr)) insertShinePass(p0, p1, p2, *env, fogIR, false, ot, balloc, zIndex);
#endif
        if (UNLIKELY(restore)) insertBlend(Blend::FullBackAndFullFront, ot, balloc, zIndex);
        auto& p = balloc.allocateFragment<psyqo::Prim::GouraudTexturedTriangle>();
        p.primitive.pointA = p0; p.primitive.pointB = p1; p.primitive.pointC = p2;
        p.primitive.uvA.u = tri.uvA.u + uvOffset.u; p.primitive.uvA.v = tri.uvA.v + uvOffset.v;
        p.primitive.uvB.u = tri.uvB.u + uvOffset.u; p.primitive.uvB.v = tri.uvB.v + uvOffset.v;
        p.primitive.uvC.u = tri.uvC.u + uvOffset.u; p.primitive.uvC.v = tri.uvC.v + uvOffset.v;
        p.primitive.tpage = tri.tpage;
        p.primitive.tpage.set(blend);
        psyqo::PrimPieces::ClutIndex clut(tri.clutX, tri.clutY);
        p.primitive.clutIndex = clut;
        p.primitive.setColorA(cA); p.primitive.setColorB(cB); p.primitive.setColorC(cC);
        if (UNLIKELY(blended)) p.primitive.setSemiTrans();
        else p.primitive.setOpaque();
        ot.insert(p, zIndex);
        if (UNLIKELY(m_tagOn)) appendCaptureTag(p, sizeof(p), tri, zIndex, kCaptureTagMain, balloc);
    }
}
