#include "../effects/fade.hh"
#include "internal.hh"

#include <psyqo/primitives/control.hh>
#include <psyqo/primitives/triangles.hh>

__attribute__((noinline)) void psxsplash::Renderer::insertBlend(psyqo::Prim::TPageAttr::SemiTrans mode, OT& ot,
                                                                Balloc& balloc, int32_t zIndex) {
    auto& page = balloc.allocateFragment<psyqo::Prim::TPage>();
    page.primitive.attr.setDithering(true);
    page.primitive.attr.set(mode);
    ot.insert(page, zIndex);
}

static inline psyqo::Color fogBaseColor(int32_t ir, psyqo::Color fogC) {
    if (ir <= 0) return {.r = 0, .g = 0, .b = 0};
    if (ir >= 4096) return fogC;
    return {
        .r = (uint8_t)((fogC.r * ir) >> 12),
        .g = (uint8_t)((fogC.g * ir) >> 12),
        .b = (uint8_t)((fogC.b * ir) >> 12),
    };
}

// The fog is added over the darkened textured triangle. For a 4bpp or 8bpp
// cutout texture with a fog mask CLUT in VRAM, the fog pass is the same
// triangle drawn through that CLUT: entry 0 is transparent, so the texture's
// holes are skipped, and every other entry is white with STP set, so the
// additive blend applies to every texel the texture drew. Otherwise (16bpp,
// opaque textures, packs without mask CLUTs) it is an untextured triangle
// over the whole triangle. shift 1 adds half the fog, over a triangle blended
// half and half: the background behind it has its own fog.
void psxsplash::Renderer::insertFogPass(const Tri& tri, const psyqo::Vertex& a, const psyqo::Vertex& b,
                                        const psyqo::Vertex& c, psyqo::PrimPieces::UVCoords uvOffset,
                                        const int32_t fogIR[3], int shift, OT& ot, Balloc& balloc, int32_t zIndex) {
    psyqo::Color fogA = fogBaseColor(fogIR[0], m_fog.color);
    psyqo::Color fogB = fogBaseColor(fogIR[1], m_fog.color);
    psyqo::Color fogC = fogBaseColor(fogIR[2], m_fog.color);

    for (psyqo::Color* c : {&fogA, &fogB, &fogC}) {
        c->r >>= shift; c->g >>= shift; c->b >>= shift;
    }

    uint16_t mask = 0;
    if (tri.flags & CUTOUT_FLAG) {
        auto mode = tri.tpage.getColorMode();
        if (mode == psyqo::Prim::TPageAttr::Tex4Bits) mask = m_fog.maskClut4;
        else if (mode == psyqo::Prim::TPageAttr::Tex8Bits) mask = m_fog.maskClut8;
    }

    if (mask) {
        auto& p = balloc.allocateFragment<psyqo::Prim::GouraudTexturedTriangle>();
        p.primitive.pointA = a; p.primitive.pointB = b; p.primitive.pointC = c;
        p.primitive.uvA.u = tri.uvA.u + uvOffset.u; p.primitive.uvA.v = tri.uvA.v + uvOffset.v;
        p.primitive.uvB.u = tri.uvB.u + uvOffset.u; p.primitive.uvB.v = tri.uvB.v + uvOffset.v;
        p.primitive.uvC.u = tri.uvC.u + uvOffset.u; p.primitive.uvC.v = tri.uvC.v + uvOffset.v;
        p.primitive.tpage = tri.tpage;
        p.primitive.tpage.set(psyqo::Prim::TPageAttr::FullBackAndFullFront);
        p.primitive.clutIndex = psyqo::PrimPieces::ClutIndex(mask & 0x3f, mask >> 6);
        p.primitive.setColorA(fogMaskTint(fogA)); p.primitive.setColorB(fogMaskTint(fogB)); p.primitive.setColorC(fogMaskTint(fogC));
        p.primitive.setSemiTrans();
        ot.insert(p, zIndex);
        if (m_tagOn) appendCaptureTag(p, sizeof(p), tri, zIndex, kCaptureTagFog, balloc);
    } else {
        auto& p = balloc.allocateFragment<psyqo::Prim::GouraudTriangle>();
        p.primitive.pointA = a; p.primitive.pointB = b; p.primitive.pointC = c;
        p.primitive.setColorA(fogA); p.primitive.setColorB(fogB); p.primitive.setColorC(fogC);
        p.primitive.setSemiTrans();
        ot.insert(p, zIndex);
        if (m_tagOn) appendCaptureTag(p, sizeof(p), tri, zIndex, kCaptureTagFog, balloc);
    }
}


void psxsplash::Renderer::beginFade(int32_t fogFarSZ) {
    m_edgeSZ = m_fog.edgeFade ? fade::edgeDepth(m_otSize, fogFarSZ) : 0;
    m_fadeStartSZ = fade::fadeStart(fogFarSZ, m_edgeSZ);
}

// Out of line: only triangles reaching past the fade start come here, and the
// per-triangle path stays small for the instruction cache.
__attribute__((noinline)) void psxsplash::Renderer::fadeTriangle(int32_t sz0, int32_t sz1, int32_t sz2, int32_t fogFarSZ,
                                                                 int32_t edge, int32_t fogIR[3]) {
    fogIR[0] = fade::vertexIR(sz0, fogFarSZ, edge);
    fogIR[1] = fade::vertexIR(sz1, fogFarSZ, edge);
    fogIR[2] = fade::vertexIR(sz2, fogFarSZ, edge);
}
