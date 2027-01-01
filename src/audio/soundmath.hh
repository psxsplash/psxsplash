#pragma once

// How loud a sound in the scene is in each ear, from its place, the camera's
// place and the camera's right axis. psyqo-free so the host tests compile it
// natively.
//
// Two spheres around the sound: full volume inside the inner one, silence
// outside the outer one. Distances are scaled so that the outer radius has 15
// bits. Everything inside the sphere then fits 15 bits too, and three squares
// fit an unsigned 32: no 64-bit math, whatever the size of the scene.

#include <stdint.h>

#include "../math/isqrt.hh"

namespace psxsplash {
namespace soundmath {

// Gains go from 0 to ONE.
static constexpr int32_t ONE_BITS = 14;
static constexpr int32_t ONE = 1 << ONE_BITS;

// Sides fade out towards the camera from here on at the latest, 0.5 m at a GTE
// scaling of 100.
static constexpr int32_t CENTER_RAW = 20;

struct Range {
    uint32_t outerRaw;  // 20.12, at least 1
    uint16_t inner;     // scaled, at most outer
    uint16_t outer;     // scaled, 16384 to 32767
    uint16_t center;    // scaled, the sides fade out inside it, inner or more
    int8_t shift;       // scaled = raw << shift, or raw >> -shift
};

// The camera: where it is, 20.12, and its right axis in the scene, 4.12.
struct Listener {
    int32_t at[3];
    int16_t right[3];
};

inline uint32_t scaled(uint32_t raw, int shift) { return shift >= 0 ? raw << shift : raw >> -shift; }

inline Range makeRange(int32_t nearRaw, int32_t farRaw) {
    if (farRaw < 1) farRaw = 1;
    if (nearRaw < 0) nearRaw = 0;
    if (nearRaw > farRaw) nearRaw = farRaw;
    int shift = 0;
    while (scaled(uint32_t(farRaw), shift) > 32767) shift--;
    while (scaled(uint32_t(farRaw), shift) < 16384) shift++;
    int32_t centerRaw = nearRaw > CENTER_RAW ? nearRaw : CENTER_RAW;
    if (centerRaw > farRaw) centerRaw = farRaw;
    return {uint32_t(farRaw), uint16_t(scaled(uint32_t(nearRaw), shift)), uint16_t(scaled(uint32_t(farRaw), shift)),
            uint16_t(scaled(uint32_t(centerRaw), shift)), int8_t(shift)};
}

// The gain of each ear. Ahead, behind and at the camera both get all of it. To
// one side the other ear loses its part, down to nothing at a right angle.
// Close to the camera, and in the inner sphere, the sides fade out, so a sound
// that passes does not jump from ear to ear.
// Returns false, with both at 0, when the sound cannot be heard.
inline bool gains(const int32_t source[3], const Listener& camera, const Range& range, bool squared, bool pan,
                  int32_t& left, int32_t& right) {
    left = right = 0;
    int32_t d[3];
    uint32_t sum = 0;
    for (int i = 0; i < 3; i++) {
        // Unsigned, so two places far apart cannot wrap around to close ones.
        const bool negative = source[i] < camera.at[i];
        const uint32_t raw = negative ? uint32_t(camera.at[i]) - uint32_t(source[i]) : uint32_t(source[i]) - uint32_t(camera.at[i]);
        if (raw >= range.outerRaw) return false;
        const uint32_t v = scaled(raw, range.shift);
        sum += v * v;
        d[i] = negative ? -int32_t(v) : int32_t(v);
    }
    const int32_t distance = int32_t(isqrt(sum));
    if (distance >= range.outer) return false;

    int32_t gain = ONE;
    if (distance > range.inner) {
        gain = ((range.outer - distance) << ONE_BITS) / (range.outer - range.inner);
        if (squared) gain = (gain * gain) >> ONE_BITS;
        if (gain == 0) return false;
    }
    left = right = gain;
    if (!pan) return true;

    const int32_t reach = distance > range.center ? distance : range.center;
    if (reach == 0) return true;
    // The right axis has 12 bits: -4096 is hard left, 4096 hard right.
    int32_t side = (d[0] * camera.right[0] + d[1] * camera.right[1] + d[2] * camera.right[2]) / reach;
    if (side > 4096) side = 4096;
    if (side < -4096) side = -4096;
    if (side > 0) {
        left = (gain * (4096 - side)) >> 12;
    } else {
        right = (gain * (4096 + side)) >> 12;
    }
    return true;
}

}  // namespace soundmath
}  // namespace psxsplash
