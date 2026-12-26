#pragma once

#include <stdint.h>

// The normals of a triangle's second and third vertices, for a mesh lit per
// vertex at runtime. Tri carries one 4.12 normal, its first vertex's; these two
// go in its spare bytes, the `user` bytes of colorA, colorB, colorC and then the
// 16-bit `user` of uvC: 40 bits, v1's normal in the low 20 and v2's in the high
// 20. All zero means the triangle has one normal for all three, which is also
// what every splashpack older than this has there.
//
// A normal is x and y in 7 bits and z in 6, signed, x lowest: at most 1.2
// degrees off. Free of psyqo so tests/host/test_light.cpp can compile it.

namespace psxsplash {
namespace vertexnormal {

static constexpr int kBits = 20;

// Steps to 4.12: 63 * 65 = 4095 and 31 * 132 = 4092.
inline int32_t x(uint32_t n) { return ((int32_t)(n << 25) >> 25) * 65; }
inline int32_t y(uint32_t n) { return ((int32_t)(n << 18) >> 25) * 65; }
inline int32_t z(uint32_t n) { return ((int32_t)(n << 12) >> 26) * 132; }

}  // namespace vertexnormal
}  // namespace psxsplash
