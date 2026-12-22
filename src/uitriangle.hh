#pragma once

#include <stdint.h>

// The arithmetic of the Triangle canvas element, free of psyqo so
// tests/host/test_uitriangle.cpp compiles this exact code natively.
//
// A Triangle is laid out as a rect like every other element, and its three
// points are fractions of that rect, so moving, anchoring and resizing the
// element move and scale the triangle.

namespace psxsplash {

/// A Triangle's record in the splashpack, 4-byte aligned. The element's type
/// data holds its offset; the engine reads it in place and never writes it.
struct UITriangleData {
    int16_t  points[3][2];   // x, y as 4.12 fractions of the rect, 0..4096
    uint8_t  colors[3][3];   // r, g, b per point; 128 leaves the element's colour as it is
    uint8_t  flags;          // UITRIANGLE_TEXTURED
    uint8_t  texpageX, texpageY;
    uint16_t clutX, clutY;
    uint8_t  bitDepth;       // 0=4bit, 1=8bit, 2=16bit
    uint8_t  uv[3][2];       // u, v per point, texels from the texture page's corner
    uint8_t  pad;
};
static_assert(sizeof(UITriangleData) == 36, "triangle record size");
static_assert(alignof(UITriangleData) == 2, "triangle record alignment");
static_assert(__builtin_offsetof(UITriangleData, colors) == 12, "triangle record layout");
static_assert(__builtin_offsetof(UITriangleData, flags) == 21, "triangle record layout");
static_assert(__builtin_offsetof(UITriangleData, texpageX) == 22, "triangle record layout");
static_assert(__builtin_offsetof(UITriangleData, clutX) == 24, "triangle record layout");
static_assert(__builtin_offsetof(UITriangleData, bitDepth) == 28, "triangle record layout");
static_assert(__builtin_offsetof(UITriangleData, uv) == 29, "triangle record layout");

static constexpr uint8_t UITRIANGLE_TEXTURED = 0x01;

namespace uitriangle {

/// A point's coordinate on one axis: where the rect starts plus its fraction
/// of the rect's size, rounded to the nearest pixel.
constexpr int32_t scalePoint(int32_t rectPos, int32_t rectSize, int32_t fraction) {
    return rectPos + ((fraction * rectSize + 2048) >> 12);
}

/// A point's drawn colour channel: the element's times the point's / 128.
constexpr uint8_t mulColor(uint8_t element, uint8_t vertex) {
    const uint32_t c = ((uint32_t)element * vertex) >> 7;
    return c > 255 ? 255 : (uint8_t)c;
}

/// The triangle as it is drawn: screen points and final colours.
struct Shape {
    int16_t x[3], y[3];
    uint8_t rgb[3][3];
    bool gouraud;   // the three colours differ
    bool textured;
};

/// Resolves the record `t` over the element's rect and colour. False when
/// nothing can be drawn: the GPU keeps 11 bits of a coordinate, so a point
/// outside -1024..1023 would wrap round onto the screen.
constexpr bool resolve(const UITriangleData& t, int32_t x, int32_t y, int32_t w, int32_t h,
                       uint8_t r, uint8_t g, uint8_t b, Shape& out) {
    const uint8_t element[3] = {r, g, b};
    for (int i = 0; i < 3; i++) {
        const int32_t px = scalePoint(x, w, t.points[i][0]);
        const int32_t py = scalePoint(y, h, t.points[i][1]);
        if (px < -1024 || px > 1023 || py < -1024 || py > 1023) return false;
        out.x[i] = (int16_t)px;
        out.y[i] = (int16_t)py;
        for (int c = 0; c < 3; c++) out.rgb[i][c] = mulColor(element[c], t.colors[i][c]);
    }
    out.gouraud = false;
    for (int c = 0; c < 3; c++)
        if (out.rgb[1][c] != out.rgb[0][c] || out.rgb[2][c] != out.rgb[0][c]) out.gouraud = true;
    out.textured = (t.flags & UITRIANGLE_TEXTURED) != 0;
    return true;
}

}  // namespace uitriangle
}  // namespace psxsplash
