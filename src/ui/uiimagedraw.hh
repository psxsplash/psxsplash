#pragma once

#include <stdint.h>

#include <psyqo/primitives/common.hh>
#include <psyqo/primitives/sprites.hh>
#include <psyqo/primitives/triangles.hh>

#include "../render/texrect.hh"
#include "uisystem.hh"

// The GPU primitives of an Image canvas element, shared by the ordering table
// path (uisystem.cpp) and the loading screen (loadingscreen.cpp). They are
// filled where they will be sent from, so nothing is copied.

namespace psxsplash {
namespace uiimage {

/// The texture page and colour mode of an image, dithering off.
inline psyqo::PrimPieces::TPageAttr texturePage(const UIImageData& img) {
    psyqo::PrimPieces::TPageAttr tpage;
    tpage.setPageX(img.texpageX);
    tpage.setPageY(img.texpageY);
    switch (img.bitDepth) {
        case 0: tpage.set(psyqo::Prim::TPageAttr::Tex4Bits); break;
        case 1: tpage.set(psyqo::Prim::TPageAttr::Tex8Bits); break;
        default: tpage.set(psyqo::Prim::TPageAttr::Tex16Bits); break;
    }
    tpage.setDithering(false);
    return tpage;
}

/// An image at its place on screen. When drawnAsSprite() it is one setSprite(),
/// which takes its texture page from the draw mode sent before it; otherwise it
/// is the two triangles of setTriangle(), which carry their own.
struct Placed {
    const UIImageData& img;
    int16_t x, y, w, h;
    psyqo::Color tint;
    bool semiTrans;

    // u1/v1 are the LAST texel (inclusive). The GPU never fills a polygon's
    // right column or bottom row, so triangles spanning w pixels with UVs
    // u0..u1 step only w-1 texels: one column and one row repeat and the
    // last texel is lost. At 1:1 draw a sprite instead, one texel per pixel.
    int texelsWide() const { return img.u1 - img.u0 + 1; }
    int texelsHigh() const { return img.v1 - img.v0 + 1; }
    bool drawnAsSprite() const { return w == texelsWide() && h == texelsHigh(); }
    /// The sprite has to be cut in two (texrect::cut).
    bool needsCut() const { return texrect::needsCut(img.u0, w, img.bitDepth); }

    void setSprite(psyqo::Prim::Sprite& spr) const {
        spr.position = {.x = x, .y = y};
        spr.size = {.x = w, .y = h};
        spr.setColor(tint);
        if (semiTrans) spr.setSemiTrans();
        else spr.setOpaque();
        psyqo::PrimPieces::TexInfo texInfo;
        texInfo.u = img.u0;
        texInfo.v = img.v0;
        texInfo.clut = psyqo::PrimPieces::ClutIndex(img.clutX, img.clutY);
        spr.texInfo = texInfo;
    }

    /// Triangle 0 is top-left, top-right, bottom-left; triangle 1 is top-right,
    /// bottom-right, bottom-left.
    void setTriangle(int which, const psyqo::PrimPieces::TPageAttr& tpage,
                     psyqo::Prim::GouraudTexturedTriangle& tri) const {
        const uint8_t uR = texrect::ends(img.u0, texelsWide(), w, false).to;
        const uint8_t vB = texrect::ends(img.v0, texelsHigh(), h, false).to;
        if (which == 0) {
            tri.pointA.x = x;     tri.pointA.y = y;
            tri.pointB.x = x + w; tri.pointB.y = y;
            tri.uvA.u = img.u0; tri.uvA.v = img.v0;
            tri.uvB.u = uR;     tri.uvB.v = img.v0;
        } else {
            tri.pointA.x = x + w; tri.pointA.y = y;
            tri.pointB.x = x + w; tri.pointB.y = y + h;
            tri.uvA.u = uR; tri.uvA.v = img.v0;
            tri.uvB.u = uR; tri.uvB.v = vB;
        }
        tri.pointC.x = x; tri.pointC.y = y + h;
        tri.uvC.u = img.u0; tri.uvC.v = vB;
        tri.tpage = tpage;
        tri.clutIndex = psyqo::PrimPieces::ClutIndex(img.clutX, img.clutY);
        tri.setColorA(tint);
        tri.setColorB(tint);
        tri.setColorC(tint);
        if (semiTrans) tri.setSemiTrans();
        else tri.setOpaque();
    }
};

}  // namespace uiimage
}  // namespace psxsplash
