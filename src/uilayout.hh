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
