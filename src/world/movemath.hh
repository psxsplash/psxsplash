#pragma once

#include <stdint.h>

// Stick-driven walking and turning, free of psyqo so that tests/host/test_move.cpp
// can compile this exact code natively.
//
// A stick offset is in [-128, 127] (zero inside the deadzone), the speed is in
// sixteenths of a raw unit per frame (speed16), dt12 is 4096 per 30 fps frame and sin/cos
// are fp12. The whole step is one exact product, and the part below one unit is
// carried to the next tick. Shifting each factor down separately floors every
// partial result toward minus infinity, which makes the negative directions
// (backward, right strafe) faster than the positive ones: with a 4-unit move
// speed, left strafe moved 3 units a tick and right strafe 6.

namespace psxsplash {
namespace movemath {

/// A raw unit per frame is 0.73 m/s at GTE scaling 100, too coarse for a walking
/// speed, so speeds are kept in sixteenths of one.
static constexpr int SPEED_SHIFT = 4;
/// The product's scale below one unit: 7 bits of stick, 12 of dt12, 12 of trig, 4 of speed.
static constexpr int MOVE_SHIFT = 7 + 12 + 12 + SPEED_SHIFT;
/// 7 bits of stick and 12 of dt12.
static constexpr int TURN_SHIFT = 7 + 12;

struct Carry {
    int64_t x = 0;  ///< remainders, in 1 / 2^MOVE_SHIFT unit, within [0, 1) unit
    int64_t z = 0;
};

/// A pack's speed: whole raw units, and the sixteenths the exporter rounded off,
/// in the low 4 bits of `sixteenths` as a signed number, -8 to 7. They are in
/// bytes that were 0 in older packs.
inline int32_t speed16(uint16_t whole, unsigned sixteenths) {
    int32_t part = static_cast<int32_t>((sixteenths & 15) ^ 8) - 8;
    int32_t speed = (whole << SPEED_SHIFT) + part;
    return speed < 0 ? 0 : speed;
}

/// Back to the whole raw units scripts read, rounded as the exporter does.
inline int32_t wholeSpeed(int32_t speed16) { return (speed16 + 8) >> SPEED_SHIFT; }

/// Floors num / 2^shift and leaves the remainder in num.
inline int32_t takeWhole(int64_t& num, int shift) {
    int64_t whole = num >> shift;
    num -= whole << shift;
    return static_cast<int32_t>(whole);
}

/// Moves by the left stick: stickY < 0 walks forward, stickX > 0 strafes right.
/// Facing yaw has sin/cos sinY, cosY; forward is (+sin, +cos) in XZ and right
/// is (+cos, -sin).
inline void walk(int32_t stickX, int32_t stickY, int32_t speed16, int32_t dt12, int32_t sinY, int32_t cosY, Carry& c,
                 int32_t& dx, int32_t& dz) {
    int64_t fwd = -(int64_t)stickY * speed16 * dt12;
    int64_t right = (int64_t)stickX * speed16 * dt12;
    c.x += (int64_t)sinY * fwd + (int64_t)cosY * right;
    c.z += (int64_t)cosY * fwd - (int64_t)sinY * right;
    dx = takeWhole(c.x, MOVE_SHIFT);
    dz = takeWhole(c.z, MOVE_SHIFT);
}

/// Turns by a stick axis at turnSpeed angle units per frame at full deflection;
/// carry is in 1 / 2^TURN_SHIFT angle unit.
inline int32_t turn(int32_t stick, int32_t turnSpeed, int32_t dt12, int64_t& carry) {
    carry += (int64_t)stick * turnSpeed * dt12;
    return takeWhole(carry, TURN_SHIFT);
}

/// turn() with the speed in fp12 pi-units (4 per angle unit), so a turn speed
/// set from Lua or the editor is not rounded to whole angle units. 80 turns
/// exactly as turn() does at 20.
inline int32_t turnFine(int32_t stick, int32_t turnSpeed12, int32_t dt12, int64_t& carry) {
    carry += (int64_t)stick * turnSpeed12 * dt12;
    return takeWhole(carry, TURN_SHIFT + 2);
}

}  // namespace movemath
}  // namespace psxsplash
