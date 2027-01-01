#pragma once

#include <stdint.h>

#include "../math/isqrt.hh"

// Meshes that face the camera (GameObject flag bits 18 and 19). Such an
// object keeps its rotation for everything else (scripts, agents, bounds):
// only the drawing drops its heading, the turn about world Y, and puts the
// camera's in its place. Tilt and roll stay. Its front is local +Z, what
// Entity.GetForward returns.
//
// Both modes turn with the direction the camera looks, not towards the point
// it stands at. One view matrix then serves every object of a mode, and a flat
// mesh has one depth all over (FULL, or UPRIGHT under a level camera), so the
// GPU's affine mapping does not warp it.
namespace psxsplash::facing {

enum Mode : uint32_t {
    OFF = 0,
    UPRIGHT = 1,  // turns about world Y only
    FULL = 2,     // follows the camera's pitch and roll as well
};

/// Less than this (4.12, over the height) and a light is overhead.
constexpr int32_t kMinLightSlope = 64;

/// The object rotation (local to world, rows first, 4.12) without its heading:
/// Ry(-heading) * r, or false when nothing else is in it and the result is the
/// identity, which is most objects. The heading is where the front points on
/// the ground, or where the top does when the front points straight up or down
/// (a mesh modelled lying flat and stood up with an X turn).
inline bool withoutHeading(const int32_t r[9], int32_t out[9]) {
    if (r[3] == 0 && r[5] == 0 && r[4] > 0) return false;
    int32_t s = r[2], c = r[8];
    if (r[5] > 4090 || r[5] < -4090) {  // within 3 degrees of vertical
        s = r[5] > 0 ? -r[1] : r[1];
        c = r[5] > 0 ? -r[7] : r[7];
    }
    const int32_t len = (int32_t)isqrt((uint32_t)(s * s + c * c));
    if (len == 0) return false;
    s = s * 4096 / len;
    c = c * 4096 / len;
    for (int i = 0; i < 3; i++) {
        out[i] = (c * r[i] - s * r[6 + i]) >> 12;
        out[3 + i] = r[3 + i];
        out[6 + i] = (s * r[i] + c * r[6 + i]) >> 12;
    }
    return true;
}

/// The turn an upright object gets under a camera of heading (sin, cos): its
/// front, +Z, against the way the camera looks, (sin, 0, cos).
inline void uprightTurn(int32_t sin, int32_t cos, int32_t out[9]) {
    out[0] = -cos, out[1] = 0, out[2] = -sin;
    out[3] = 0, out[4] = 4096, out[5] = 0;
    out[6] = sin, out[7] = 0, out[8] = -cos;
}

/// The turn a facing object casts its silhouette with: its front towards the
/// light, so the shadow has the picture's whole width and stays put while the
/// camera turns. (sx, sz) is the way the shadow falls on the floor, of any
/// length. False when it falls straight down, where no turn is better.
inline bool lightTurn(int32_t sx, int32_t sz, int32_t out[9]) {
    const int32_t len = (int32_t)isqrt((uint32_t)(sx * sx) + (uint32_t)(sz * sz));
    if (len < kMinLightSlope) return false;
    uprightTurn(sx * 4096 / len, sz * 4096 / len, out);
    return true;
}

/// The turn of a FULL object, under the camera's world-to-view matrix: the
/// view's own axes, turned half way round about its Y.
inline void fullTurn(const int32_t view[9], int32_t out[9]) {
    for (int i = 0; i < 3; i++) {
        out[i * 3 + 0] = -view[i];
        out[i * 3 + 1] = view[3 + i];
        out[i * 3 + 2] = -view[6 + i];
    }
}

}  // namespace psxsplash::facing
