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
    uint8_t  flags;          // UITRIANGLE_TEXTURED, UITRIANGLE_UV_END
    uint8_t  texpageX, texpageY;
    uint16_t clutX, clutY;
    uint8_t  bitDepth;       // 0=4bit, 1=8bit, 2=16bit
    uint8_t  uv[3][2];       // u, v per point, texels from the texture page's corner, never past the texture's last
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
/// Set for a u (axis 0) or v (axis 1) that stands at the texture's far edge:
/// uv holds the last texel and fitTexels says whether the edge itself is drawn.
constexpr uint8_t UITRIANGLE_UV_END(int point, int axis) { return (uint8_t)(0x02 << (point * 2 + axis)); }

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
    uint8_t uv[3][2];   // set by the caller from fitTexels when textured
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

/// The texels a Triangle draws with, kept with the size they were picked for.
struct Texels {
    int16_t w, h;  // 0 before the first fitTexels
    uint8_t uv[3][2];
};

/// Picks the texels under the points for a rect of w x h pixels. One past the
/// last texel shows every texel at 1:1, but a pixel near the far edge may round
/// onto the atlas neighbour (from 2x up, or below it when the points' rounding
/// skews the mapping). So the pixels at both ends of every row are looked at, as
/// the GPU fills them, and an axis on which one would keeps the last texel. That
/// is one texel less at the edge, so the pixel then shows the last texel.
constexpr void fitTexels(const UITriangleData& t, int32_t w, int32_t h, Texels& out) {
    if (out.w == w && out.h == h) return;
    out.w = (int16_t)w;
    out.h = (int16_t)h;
    int32_t x[3] = {}, y[3] = {}, uv[3][2] = {}, end[2] = {};
    for (int i = 0; i < 3; i++) {
        x[i] = scalePoint(0, w, t.points[i][0]);
        y[i] = scalePoint(0, h, t.points[i][1]);
        for (int a = 0; a < 2; a++) {
            out.uv[i][a] = t.uv[i][a];
            uv[i][a] = t.uv[i][a];
            if (t.flags & UITRIANGLE_UV_END(i, a)) end[a] = ++uv[i][a];
        }
    }
    // A UV is a byte: past 255 only the last texel is left.
    bool past[2] = {end[0] > 0 && end[0] < 256, end[1] > 0 && end[1] < 256};

    int32_t area = (x[1] - x[0]) * (y[2] - y[0]) - (y[1] - y[0]) * (x[2] - x[0]);
    const int p1 = area < 0 ? 2 : 1, p2 = 3 - p1;  // the order that winds clockwise
    if (area < 0) area = -area;
    int32_t x0 = x[0], x1 = x[0], y0 = y[0], y1 = y[0];
    for (int i = 1; i < 3; i++) {
        if (x[i] < x0) x0 = x[i];
        if (x[i] > x1) x1 = x[i];
        if (y[i] < y0) y0 = y[i];
        if (y[i] > y1) y1 = y[i];
    }
    if (area == 0 || x1 - x0 > 1023 || y1 - y0 > 511) return;  // the GPU draws nothing

    const int from[3] = {p1, p2, 0}, to[3] = {p2, 0, p1}, across[3] = {0, p1, p2};
    for (int32_t py = y0; py <= y1 && (past[0] || past[1]); py++) {
        // The covered pixels lo..hi of the row: right of its left edges, which
        // count, and left of its right edges, which do not.
        int32_t lo = x0, hi = x1, row[3] = {};
        for (int e = 0; e < 3; e++) {
            const int32_t dx = x[to[e]] - x[from[e]], dy = y[to[e]] - y[from[e]];
            const int32_t c = row[e] = dx * (py - y[from[e]]) + dy * x[from[e]];  // inside: c - dy * x > 0
            if (dy < 0) {
                const int32_t first = c < 0 ? (-c - dy - 1) / -dy : 0;
                if (first > lo) lo = first;
            } else if (dy > 0) {
                const int32_t last = c > 0 ? (c - 1) / dy : -1;
                if (last < hi) hi = last;
            } else if (c < 0 || (c == 0 && dx < 0)) {
                hi = -1;
            }
        }
        if (lo > hi) continue;
        const int32_t ends[2] = {lo, hi};
        for (int32_t px : ends) {
            int32_t sum[2] = {};
            for (int e = 0; e < 3; e++) {
                const int32_t weight = row[e] - (y[to[e]] - y[from[e]]) * px;
                for (int a = 0; a < 2; a++) sum[a] += weight * uv[across[e]][a];
            }
            // To the nearest texel, a half up.
            for (int a = 0; a < 2; a++)
                if (2 * sum[a] + area >= 2 * area * end[a]) past[a] = false;
        }
    }
    for (int i = 0; i < 3; i++)
        for (int a = 0; a < 2; a++)
            if (past[a]) out.uv[i][a] = (uint8_t)uv[i][a];
}

}  // namespace uitriangle
}  // namespace psxsplash
