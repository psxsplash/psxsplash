#pragma once

#include <stdint.h>

// The anchor arithmetic of a canvas element, free of psyqo so
// tests/host/test_uilayout.cpp compiles this exact code natively.
//
// An anchor is a fraction of the screen in 1/256. With the two anchors of an
// axis apart the element stretches between them, and its stored size is what is
// added to that span.

namespace psxsplash {
namespace uilayout {

/// An element's size in pixels on one axis of a screen `screen` pixels long.
constexpr int32_t stretchedSize(uint8_t anchorMin, uint8_t anchorMax, int32_t screen, int32_t size) {
    return ((anchorMax * screen) >> 8) - ((anchorMin * screen) >> 8) + size;
}

/// Where a text sits in its element's rect, as the splashpack has it. Packs from
/// before it have 0 there.
enum class TextAlign : uint8_t { Left = 0, Centre = 1, Right = 2 };

/// How wide a text is drawn. `advances` are the font's 96 character widths from
/// 0x20, or nullptr for the system font, whose characters are all 8 wide.
constexpr int32_t textWidth(const char* text, const uint8_t* advances) {
    int32_t width = 0;
    for (; *text; text++) {
        uint8_t c = (uint8_t)*text;
        if (c < 32 || c > 127) c = '?';  // as it is drawn
        width += advances ? advances[c - 32] : 8;
    }
    return width;
}

/// The x a text starts at in a rect from `left`, `width` pixels wide. One wider
/// than the rect sticks out on both sides when centred, on the left when it is
/// at the right.
constexpr int32_t alignedX(TextAlign align, int32_t left, int32_t width, int32_t text) {
    if (align == TextAlign::Centre) return left + ((width - text) >> 1);
    if (align == TextAlign::Right) return left + width - text;
    return left;
}

/// Puts `el` (a UIElement) at x, y on the screen, whatever it was anchored to.
/// A stretched one keeps the size it has.
template <typename Element>
constexpr void moveTo(Element& el, int16_t x, int16_t y, int32_t screenW, int32_t screenH) {
    el.w = (int16_t)stretchedSize(el.anchorMinX, el.anchorMaxX, screenW, el.w);
    el.h = (int16_t)stretchedSize(el.anchorMinY, el.anchorMaxY, screenH, el.h);
    el.x = x;
    el.y = y;
    el.anchorMinX = el.anchorMinY = el.anchorMaxX = el.anchorMaxY = 0;
}

}  // namespace uilayout
}  // namespace psxsplash
