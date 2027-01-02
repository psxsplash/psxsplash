#pragma once

#include <stdint.h>

// Which texels a textured rectangle and a textured polygon show. Free of psyqo,
// so tests/host/test_sprite.cpp compiles it natively.
//
// The GPU draws a textured rectangle in pairs of pixels. The second of a pair is
// the texel right of the first, or the first once more when that one is in the
// next line of the texture cache. From an even U that never happens. From an odd
// one it shows a wrong texel at every 16th (4 bpp), 8th (8 bpp) or 4th (15 bpp).

namespace psxsplash {
namespace texrect {

/// Whether a rectangle of `width` texels from `u` shows a wrong one.
/// bitDepth: 0 = 4bpp, 1 = 8bpp, 2 = 16bpp.
constexpr bool needsCut(uint8_t u, int width, uint8_t bitDepth) {
    const int shift = 4 - (bitDepth < 2 ? bitDepth : 2);
    return (u & 1) && (u >> shift) != ((u + width - 1) >> shift);
}

/// Cuts `rect` to its first column and makes `rest` what is right of it, which
/// starts at an even U. Both are psyqo::Prim::Sprite.
template <typename Sprite>
inline void cut(Sprite& rect, Sprite& rest) {
    rest = rect;
    rest.position.x = int16_t(rest.position.x + 1);
    rest.size.x = int16_t(rest.size.x - 1);
    rest.texInfo.u = uint8_t(rest.texInfo.u + 1);
    rect.size.x = 1;
}

/// The coordinates at the two ends of a polygon which shows `count` texels from
/// `first` on `drawn` pixels. The GPU leaves out a polygon's last column and
/// rounds the coordinate to nearest, so one past the last texel shows all of
/// them below twice the size. From there on the last pixel would round onto the
/// neighbour: the last texel then. That one also where a byte has no room for
/// the one past it, and a texel is lost.
struct Ends {
    uint8_t from, to;
};
constexpr Ends ends(int first, int count, int drawn, bool flip) {
    const int last = first + count - 1;
    const bool past = drawn < 2 * count;
    if (flip) return {uint8_t(last), uint8_t(past && first > 0 ? first - 1 : first)};
    return {uint8_t(first), uint8_t(past && last < 255 ? last + 1 : last)};
}

/// The same for a polygon that can be drawn in two parts along this axis: at its
/// own size it then shows every texel wherever it is in the texture page.
struct Part {
    int16_t at, size;  // pixels
    Ends ends;
};
struct Parts {
    Part part[2];
    int count;
};
constexpr Parts parts(int first, int count, int drawn, bool flip) {
    const bool room = flip ? first > 0 : first + count < 256;
    if (room || drawn != count || count < 2) return {{{0, int16_t(drawn), ends(first, count, drawn, flip)}, {}}, 1};
    const uint8_t a = uint8_t(flip ? first + count - 1 : first), b = uint8_t(flip ? first : first + count - 1);
    return {{{0, int16_t(count - 1), {a, b}}, {int16_t(count - 1), 1, {b, b}}}, 2};
}

}  // namespace texrect
}  // namespace psxsplash
