#pragma once

#include <stdint.h>

#include "uiblend.hh"
#include "uitriangle.hh"

// The GPU packets of a Triangle canvas element, shared by the ordering table
// path (uisystem.cpp) and the loading screen (loadingscreen.cpp), and free of
// psyqo so tests/host/test_uitriangle.cpp reads the words they send.

namespace psxsplash {
namespace uitriangle {

/// The GP0 words of one command; psyqo takes it as a primitive.
template <int N>
struct Packet {
    uint32_t words[N];
};

/// The draw mode a Triangle needs set before it (GP0 E1). Only that command
/// changes the dither bit, which a shaded or textured triangle follows, and an
/// untextured one also takes its blend mode from it. An opaque flat one needs none.
constexpr bool needsDrawMode(const Shape& s, UIBlend blend) {
    return s.gouraud || s.textured || blend != UIBlend::Opaque;
}

/// The texture page, colour mode and blend of a Triangle, dithering off.
constexpr uint16_t texturePage(const Shape& s, const UITriangleData& t, UIBlend blend) {
    uint32_t page = 0;
    if (s.textured) page = (t.texpageX & 15) | (t.texpageY & 1) << 4 | (t.bitDepth < 2 ? t.bitDepth : 2) << 7;
    if (blend != UIBlend::Opaque) page |= uiblend::gpuMode(blend) << 5;
    return (uint16_t)page;
}

constexpr Packet<1> drawMode(const Shape& s, const UITriangleData& t, UIBlend blend) {
    return {{0xe1000000u | texturePage(s, t, blend)}};
}

/// The triangle's own command: per point its colour (one for all three when
/// flat), its position and its texel, the CLUT beside the first texel and the
/// texture page beside the second.
template <bool Gouraud, bool Textured>
constexpr auto trianglePacket(const Shape& s, const UITriangleData& t, UIBlend blend) {
    Packet<4 + (Gouraud ? 2 : 0) + (Textured ? 3 : 0)> p{};
    const uint32_t beside[3] = {(uint32_t)(t.clutY << 6 | t.clutX) & 0xffff, texturePage(s, t, blend), 0};
    int n = 0;
    for (int i = 0; i < 3; i++) {
        if (i == 0 || Gouraud) p.words[n++] = s.rgb[i][0] | s.rgb[i][1] << 8 | s.rgb[i][2] << 16;
        p.words[n++] = (uint16_t)s.x[i] | (uint32_t)(uint16_t)s.y[i] << 16;
        if (Textured) p.words[n++] = s.uv[i][0] | s.uv[i][1] << 8 | beside[i] << 16;
    }
    p.words[0] |= 0x20000000u | (Gouraud ? 0x10000000u : 0) | (Textured ? 0x04000000u : 0) |
                  (blend != UIBlend::Opaque ? 0x02000000u : 0);
    return p;
}

/// Hands the triangle's one packet to `send`: flat or gouraud, textured or not.
template <typename Send>
constexpr void sendTriangle(const Shape& s, const UITriangleData& t, UIBlend blend, Send&& send) {
    if (s.textured) {
        if (s.gouraud) send(trianglePacket<true, true>(s, t, blend));
        else send(trianglePacket<false, true>(s, t, blend));
    } else {
        if (s.gouraud) send(trianglePacket<true, false>(s, t, blend));
        else send(trianglePacket<false, false>(s, t, blend));
    }
}

}  // namespace uitriangle
}  // namespace psxsplash
