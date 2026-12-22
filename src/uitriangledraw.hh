#pragma once

#include <psyqo/primitives/common.hh>
#include <psyqo/primitives/misc.hh>
#include <psyqo/primitives/triangles.hh>

#include "uiblend.hh"
#include "uitriangle.hh"

// The GPU primitives of a Triangle canvas element, shared by the ordering
// table path (uisystem.cpp) and the loading screen (loadingscreen.cpp).

namespace psxsplash {
namespace uitriangle {

/// The draw mode a Triangle needs set before it (GP0 E1). Only that command
/// changes the dither bit, which a shaded or textured triangle follows, and an
/// untextured one also takes its blend mode from it. An opaque flat one needs none.
inline bool needsDrawMode(const Shape& s, UIBlend blend) {
    return s.gouraud || s.textured || blend != UIBlend::Opaque;
}

/// The texture page, colour mode and blend of a Triangle, dithering off.
inline psyqo::PrimPieces::TPageAttr drawMode(const Shape& s, const UITriangleData& t, UIBlend blend) {
    psyqo::PrimPieces::TPageAttr tpage;
    if (s.textured) {
        tpage.setPageX(t.texpageX);
        tpage.setPageY(t.texpageY);
        switch (t.bitDepth) {
        case 0: tpage.set(psyqo::Prim::TPageAttr::Tex4Bits); break;
        case 1: tpage.set(psyqo::Prim::TPageAttr::Tex8Bits); break;
        default: tpage.set(psyqo::Prim::TPageAttr::Tex16Bits); break;
        }
    }
    if (blend != UIBlend::Opaque)
        tpage.set(static_cast<psyqo::Prim::TPageAttr::SemiTrans>(uiblend::gpuMode(blend)));
    tpage.setDithering(false);
    return tpage;
}

inline psyqo::Color pointColor(const Shape& s, int i) {
    return psyqo::Color{.r = s.rgb[i][0], .g = s.rgb[i][1], .b = s.rgb[i][2]};
}

template <typename Prim>
void setShape(Prim& p, const Shape& s, UIBlend blend) {
    p.pointA.x = s.x[0]; p.pointA.y = s.y[0];
    p.pointB.x = s.x[1]; p.pointB.y = s.y[1];
    p.pointC.x = s.x[2]; p.pointC.y = s.y[2];
    if constexpr (requires { p.colorB; }) {
        p.setColorA(pointColor(s, 0));
        p.setColorB(pointColor(s, 1));
        p.setColorC(pointColor(s, 2));
    } else {
        p.setColor(pointColor(s, 0));
    }
    if (blend == UIBlend::Opaque) p.setOpaque();
    else p.setSemiTrans();
}

template <typename Prim>
void setTexture(Prim& p, const UITriangleData& t, const psyqo::PrimPieces::TPageAttr& tpage) {
    p.uvA.u = t.uv[0][0]; p.uvA.v = t.uv[0][1];
    p.uvB.u = t.uv[1][0]; p.uvB.v = t.uv[1][1];
    p.uvC.u = t.uv[2][0]; p.uvC.v = t.uv[2][1];
    p.tpage = tpage;
    p.clutIndex = psyqo::PrimPieces::ClutIndex(t.clutX, t.clutY);
}

/// Hands the triangle's one primitive to `send`: flat or gouraud, textured or not.
template <typename Send>
void sendTriangle(const Shape& s, const UITriangleData& t, UIBlend blend, Send&& send) {
    if (s.textured) {
        const psyqo::PrimPieces::TPageAttr tpage = drawMode(s, t, blend);
        if (s.gouraud) {
            psyqo::Prim::GouraudTexturedTriangle p;
            setShape(p, s, blend);
            setTexture(p, t, tpage);
            send(p);
        } else {
            psyqo::Prim::TexturedTriangle p;
            setShape(p, s, blend);
            setTexture(p, t, tpage);
            send(p);
        }
    } else if (s.gouraud) {
        psyqo::Prim::GouraudTriangle p;
        setShape(p, s, blend);
        send(p);
    } else {
        psyqo::Prim::Triangle p;
        setShape(p, s, blend);
        send(p);
    }
}

}  // namespace uitriangle
}  // namespace psxsplash
