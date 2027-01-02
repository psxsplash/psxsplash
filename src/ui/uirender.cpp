#include "uisystem.hh"
#include "../core/screenmode.hh"
#include "uiimagedraw.hh"
#include "uilayout.hh"
#include "uitriangledraw.hh"

#include <psyqo/primitives/common.hh>
#include <psyqo/primitives/misc.hh>
#include <psyqo/primitives/rectangles.hh>
#include <psyqo/primitives/sprites.hh>
#include <psyqo/primitives/triangles.hh>

namespace psxsplash {

// ============================================================================
// Layout resolution
// ============================================================================

void UISystem::resolveLayout(const UIElement& el,
                              int16_t& outX, int16_t& outY,
                              int16_t& outW, int16_t& outH) const {
    // Anchor gives the origin point in screen space (8.8 fixed -> pixel)
    const int screenW = currentScreen().width, screenH = currentScreen().height;
    int ax = ((int)el.anchorMinX * screenW) >> 8;
    int ay = ((int)el.anchorMinY * screenH) >> 8;
    outX = (int16_t)(ax + el.x);
    outY = (int16_t)(ay + el.y);

    // Stretch: anchorMax != anchorMin means width/height is determined by span + offset
    outW = (int16_t)uilayout::stretchedSize(el.anchorMinX, el.anchorMaxX, screenW, el.w);
    outH = (int16_t)uilayout::stretchedSize(el.anchorMinY, el.anchorMaxY, screenH, el.h);

    // A triangle keeps its shape past the screen's edges: the drawing area
    // cuts it there, where a clamped rect would squash it.
    if (el.type == UIElementType::Triangle) {
        if (outW <= 0) outW = 1;
        if (outH <= 0) outH = 1;
        return;
    }

    // Clamp to screen bounds (never draw outside the framebuffer)
    if (outX < 0) { outW += outX; outX = 0; }
    if (outY < 0) { outH += outY; outY = 0; }
    if (outW <= 0) outW = 1;
    if (outH <= 0) outH = 1;
    if (outX + outW > screenW) outW = (int16_t)(screenW - outX);
    if (outY + outH > screenH) outH = (int16_t)(screenH - outY);
}

// ============================================================================
// Render a single element into the OT
// ============================================================================

// An untextured primitive takes its semi-transparency mode from the GPU's
// draw mode (GP0 E1), which every textured primitive and every text TPage
// overwrites. So a blended element sets the mode itself, with a TPage inserted
// AFTER its primitive in the same bucket: insertion is LIFO, so the TPage draws
// first.
//
// A textured primitive (Image, custom-font Text) carries its own texpage, so
// its mode goes in that TPage (setTexturedBlend) and the primitive is marked
// semi-transparent. The GPU then blends only the texels whose STP bit (15) is
// set: the editor sets it on a blended image's texels or CLUT, and on a custom
// font's grey palette; the engine sets it on the white CLUT it uploads for a
// one-bit font (uploadFonts). 0x0000 texels stay transparent. System-font
// Text is drawn by psyqo's chainprintf, which re-uploads its own CLUT without
// STP and draws opaque, so it ignores the blend.
void UISystem::insertBlendMode(UIBlend blend, int z,
                               Renderer::OT& ot,
                               Renderer::Balloc& balloc) {
    auto& tp = balloc.allocateFragment<psyqo::Prim::TPage>();
    tp.primitive.attr.set(
        static_cast<psyqo::Prim::TPageAttr::SemiTrans>(uiblend::gpuMode(blend)));
    ot.insert(tp, z);
}

// The blend mode in a textured primitive's texpage; Opaque leaves it as is.
static void setTexturedBlend(psyqo::PrimPieces::TPageAttr& tpage, UIBlend blend) {
    if (blend != UIBlend::Opaque)
        tpage.set(static_cast<psyqo::Prim::TPageAttr::SemiTrans>(uiblend::gpuMode(blend)));
}

void UISystem::renderElement(UIElement& el,
                             Renderer::OT& ot,
                             Renderer::Balloc& balloc) {
    int16_t x, y, w, h;
    resolveLayout(el, x, y, w, h);

    switch (el.type) {
    case UIElementType::Box: {
        auto& frag = balloc.allocateFragment<psyqo::Prim::Rectangle>();
        frag.primitive.setColor(psyqo::Color{.r = el.colorR, .g = el.colorG, .b = el.colorB});
        frag.primitive.position = {.x = x, .y = y};
        frag.primitive.size = {.x = w, .y = h};
        if (el.blend == UIBlend::Opaque) {
            frag.primitive.setOpaque();
            ot.insert(frag, 0);
        } else {
            frag.primitive.setSemiTrans();
            ot.insert(frag, 0);
            insertBlendMode(el.blend, 0, ot, balloc);
        }
        break;
    }

    case UIElementType::Progress: {
        // Background: full rect
        auto& bgFrag = balloc.allocateFragment<psyqo::Prim::Rectangle>();
        bgFrag.primitive.setColor(psyqo::Color{.r = el.progress.bgR, .g = el.progress.bgG, .b = el.progress.bgB});
        bgFrag.primitive.position = {.x = x, .y = y};
        bgFrag.primitive.size = {.x = w, .y = h};
        if (el.blend == UIBlend::Opaque) {
            bgFrag.primitive.setOpaque();
            ot.insert(bgFrag, 1);
        } else {
            bgFrag.primitive.setSemiTrans();
            ot.insert(bgFrag, 1);
            insertBlendMode(el.blend, 1, ot, balloc);
        }

        // Fill: partial width
        int fillW = (int)el.progress.value * w / 100;
        if (fillW < 0) fillW = 0;
        if (fillW > w) fillW = w;
        if (fillW > 0) {
            auto& fillFrag = balloc.allocateFragment<psyqo::Prim::Rectangle>();
            fillFrag.primitive.setColor(psyqo::Color{.r = el.colorR, .g = el.colorG, .b = el.colorB});
            fillFrag.primitive.position = {.x = x, .y = y};
            fillFrag.primitive.size = {.x = (int16_t)fillW, .y = h};
            if (el.blend == UIBlend::Opaque) {
                fillFrag.primitive.setOpaque();
                ot.insert(fillFrag, 0);
            } else {
                fillFrag.primitive.setSemiTrans();
                ot.insert(fillFrag, 0);
                insertBlendMode(el.blend, 0, ot, balloc);
            }
        }
        break;
    }

    case UIElementType::Image: {
        psyqo::PrimPieces::TPageAttr tpage = uiimage::texturePage(el.image);
        setTexturedBlend(tpage, el.blend);
        const int32_t z = el.behindScene ? int32_t(ot.size()) - 1 : 0;  // the far end of the table
        const uiimage::Placed image = {el.image, x, y, w, h, {.r = el.colorR, .g = el.colorG, .b = el.colorB},
                                       el.blend != UIBlend::Opaque};
        if (image.drawnAsSprite()) {
            auto& spr = balloc.allocateFragment<psyqo::Prim::Sprite>();
            image.setSprite(spr.primitive);
            ot.insert(spr, z);
            if (image.needsCut()) {
                auto& rest = balloc.allocateFragment<psyqo::Prim::Sprite>();
                texrect::cut(spr.primitive, rest.primitive);
                ot.insert(rest, z);
            }
            // A sprite takes its texpage, and so its blend mode, from draw
            // mode. The OT is LIFO, so the TPage inserted after the sprite
            // runs before it.
            auto& tp = balloc.allocateFragment<psyqo::Prim::TPage>();
            tp.primitive.attr = tpage;
            ot.insert(tp, z);
            break;
        }
        for (int i = 0; i < 2; i++) {
            auto& tri = balloc.allocateFragment<psyqo::Prim::GouraudTexturedTriangle>();
            image.setTriangle(i, tpage, tri.primitive);
            ot.insert(tri, z);
        }
        break;
    }

    case UIElementType::Text: {
        uint8_t fi = el.textData.fontIndex;
        const bool custom = fi > 0 && fi <= m_fontCount;
        x = textX(el, x);
        if (custom) {
            // Custom font: render proportionally into OT
            renderProportionalText(fi - 1, x, y,
                                   el.colorR, el.colorG, el.colorB,
                                   el.blend, el.textBuf, ot, balloc);
        } else if (m_pendingTextCount < m_elementCount) {
            // System font: queue for renderText phase (chainprintf), which
            // draws opaque whatever el.blend says (see insertBlendMode).
            m_pendingTexts[m_pendingTextCount++] = {
                x, y,
                el.colorR, el.colorG, el.colorB,
                el.textBuf
            };
        }
        break;
    }

    case UIElementType::Line:
    {
        auto& lineEl = balloc.allocateFragment<psyqo::Prim::Line>();

        lineEl.primitive.setColor(psyqo::Color{ .r = el.colorR, .g = el.colorG, .b = el.colorB });
        lineEl.primitive.pointA = psyqo::Vertex{ .x = int16_t(el.lineData.x1), .y = int16_t(el.lineData.y1) };
        lineEl.primitive.pointB = psyqo::Vertex{ .x = int16_t(el.lineData.x2), .y = int16_t(el.lineData.y2) };
        if (el.blend == UIBlend::Opaque) {
            lineEl.primitive.setOpaque();
            ot.insert(lineEl, 0);
        } else {
            lineEl.primitive.setSemiTrans();
            ot.insert(lineEl, 0);
            insertBlendMode(el.blend, 0, ot, balloc);
        }
    }
    break;

    case UIElementType::Triangle: {
        uitriangle::Shape shape;
        if (!resolveTriangle(el, x, y, w, h, shape)) break;
        uitriangle::sendTriangle(shape, *el.triangle.data, el.blend, [&]<typename Prim>(const Prim& prim) {
            auto& frag = balloc.allocateFragment<Prim>();
            frag.primitive = prim;
            ot.insert(frag, 0);
        });
        // LIFO, as insertBlendMode: the TPage inserted last runs first.
        if (uitriangle::needsDrawMode(shape, el.blend)) {
            auto& tp = balloc.allocateFragment<uitriangle::Packet<1>>();
            tp.primitive = uitriangle::drawMode(shape, *el.triangle.data, el.blend);
            ot.insert(tp, 0);
        }
        break;
    }

    }
}

// ============================================================================
// Render phases
// ============================================================================

void UISystem::renderOT(psyqo::GPU& gpu,
                        Renderer::OT& ot,
                        Renderer::Balloc& balloc) {
    m_pendingTextCount = 0;

    // BOTH loops run BACKWARDS, and that is the whole of the depth model.
    //
    // OrderingTable::insert prepends to its bucket (`table[z] = head`), so within
    // one bucket the LAST fragment inserted is the FIRST the GPU draws - and the
    // first thing drawn is the thing everything else paints over. Inserting in
    // natural order therefore puts element 0 in FRONT and the highest sortOrder
    // BEHIND, the opposite of what Unity UI does.
    //
    // Walking backwards gives the documented contract:
    //   * higher sortOrder = in front,
    //   * later sibling in the hierarchy = in front.
    // (m_canvases is pre-sorted ascending by sortOrder at load.)
    for (int i = m_canvasCount - 1; i >= 0; i--) {
        UICanvas& cv = m_canvases[i];
        if (!cv.visible) continue;
        for (int j = cv.elementCount - 1; j >= 0; j--) {
            UIElement& el = cv.elements[j];
            if (!el.visible) continue;
            renderElement(el, ot, balloc);
        }
    }
}

void UISystem::renderText(psyqo::GPU& gpu) {
    for (int i = 0; i < m_pendingTextCount; i++) {
        auto& pt = m_pendingTexts[i];
        m_systemFont->chainprintf(gpu,
            {{.x = pt.x, .y = pt.y}},
            {{.r = pt.r, .g = pt.g, .b = pt.b}},
            "%s", pt.text);
    }
}

// ============================================================================
// Font support
// ============================================================================

psyqo::FontBase* UISystem::resolveFont(uint8_t fontIndex) {
    // Only used for system font now; custom fonts go through renderProportionalText
    return m_systemFont;
}

void UISystem::uploadFonts(psyqo::GPU& gpu) {
    for (int i = 0; i < m_fontCount; i++) {
        UIFontDesc& fd = m_fontDescs[i];
        if (!fd.pixelData || fd.pixelDataSize == 0) continue;

        // Upload 4bpp texture to VRAM
        // 4bpp 256px wide = 64 VRAM hwords wide
        Renderer::GetInstance().VramUpload(
            reinterpret_cast<const uint16_t*>(fd.pixelData),
            (int16_t)fd.vramX, (int16_t)fd.vramY,
            64, (int16_t)fd.textureH);

        if (fd.clutY != fd.vramY) {
            // Font's own palette, in the row below the sheet
            Renderer::GetInstance().VramUpload(
                reinterpret_cast<const uint16_t*>(fd.pixelData + 128u * fd.textureH),
                (int16_t)fd.vramX, (int16_t)fd.clutY,
                16, 1);
            continue;
        }

        // Upload white CLUT at font CLUT position (entry 0=transparent, entry 1=white).
        // Sprite color tinting will produce the desired text color. White has
        // STP set so a blended Text element blends; opaque text ignores it.
        static const uint16_t whiteCLUT[2] = { 0x0000, uiblend::withStp(0x7FFF) };
        Renderer::GetInstance().VramUpload(
            whiteCLUT,
            (int16_t)fd.vramX, (int16_t)fd.vramY,
            2, 1);
    }
}

// ============================================================================
// Proportional text rendering (custom fonts)
// ============================================================================

void UISystem::renderProportionalText(int fontIdx, int16_t x, int16_t y,
                                       uint8_t r, uint8_t g, uint8_t b,
                                       UIBlend blend, const char* text,
                                       Renderer::OT& ot,
                                       Renderer::Balloc& balloc) {
    UIFontDesc& fd = m_fontDescs[fontIdx];
    int glyphsPerRow = 256 / fd.glyphW;
    uint8_t baseV = fd.vramY & 0xFF;

    // TPage for this font's texture page
    psyqo::PrimPieces::TPageAttr tpageAttr;
    tpageAttr.setPageX(fd.vramX >> 6);
    tpageAttr.setPageY(fd.vramY >> 8);
    tpageAttr.set(psyqo::Prim::TPageAttr::Tex4Bits);
    tpageAttr.setDithering(false);
    setTexturedBlend(tpageAttr, blend);

    // CLUT reference for this font
    psyqo::Vertex clutPos = {{.x = (int16_t)fd.vramX, .y = (int16_t)fd.clutY}};
    psyqo::PrimPieces::ClutIndex clutIdx(clutPos);

    psyqo::Color color = {.r = r, .g = g, .b = b};

    // First: insert all glyph sprites at depth 0
    int16_t cursorX = x;
    while (*text) {
        uint8_t c = (uint8_t)*text++;
        if (c < 32 || c > 127) c = '?';
        uint8_t charIdx = c - 32;

        uint8_t advance = fd.advanceWidths[charIdx];

        if (c == ' ') {
            cursorX += advance;
            continue;
        }

        int charRow = charIdx / glyphsPerRow;
        int charCol = charIdx % glyphsPerRow;
        uint8_t u = (uint8_t)(charCol * fd.glyphW);
        uint8_t v = (uint8_t)(baseV + charRow * fd.glyphH);

        auto& frag = balloc.allocateFragment<psyqo::Prim::Sprite>();
        frag.primitive.position = {.x = cursorX, .y = y};
        // Use advance as sprite width for proportional sizing.
        // The glyph is left-aligned in the cell, so showing advance-width
        // pixels captures the glyph content with correct spacing.
        int16_t spriteW = (advance > 0 && advance < fd.glyphW) ? (int16_t)advance : (int16_t)fd.glyphW;
        frag.primitive.size = {.x = spriteW, .y = (int16_t)fd.glyphH};
        frag.primitive.setColor(color);
        if (blend != UIBlend::Opaque) frag.primitive.setSemiTrans();
        psyqo::PrimPieces::TexInfo texInfo;
        texInfo.u = u;
        texInfo.v = v;
        texInfo.clut = clutIdx;
        frag.primitive.texInfo = texInfo;
        ot.insert(frag, 0);
        if (texrect::needsCut(u, spriteW, 0)) {
            auto& rest = balloc.allocateFragment<psyqo::Prim::Sprite>();
            texrect::cut(frag.primitive, rest.primitive);
            ot.insert(rest, 0);
        }

        cursorX += advance;
    }

    // Then: insert TPage AFTER sprites at the same depth.
    // OT uses head insertion (LIFO), so TPage ends up rendering BEFORE the sprites.
    // This ensures each text element's TPage is active for its own sprites only,
    // even when multiple fonts are on screen simultaneously.
    auto& tpFrag = balloc.allocateFragment<psyqo::Prim::TPage>();
    tpFrag.primitive.attr = tpageAttr;
    ot.insert(tpFrag, 0);
}

}  // namespace psxsplash
