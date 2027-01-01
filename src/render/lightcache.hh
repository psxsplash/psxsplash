#pragma once

#include <stdint.h>

#include "../math/lightmath.hh"

// Lit colours kept from one frame to the next. While neither a mesh nor a light
// that reaches it changes, its triangles come out the same every frame, so each
// is lit once and read back after that. A mesh whose light flickers or moves
// every frame is lit every frame, as without a cache, for the price of
// comparing what it depends on.
//
// Free of psyqo so tests/host/test_light.cpp can compile it.

namespace psxsplash {
namespace lightcache {

/// A triangle's three corner colours as lit, packed 0x00BBGGRR. The first one's
/// top byte is the generation it was stored in.
struct Lit {
    uint32_t c[3];
};

/// Everything the lit colours depend on: the lights reaching the mesh, where it
/// is, the box that sets the scale of the light math, and its triangles.
struct Inputs {
    static constexpr int kPerLight = 6, kOfMesh = 3 + 9 + 6 + 2;
    uint32_t w[kOfMesh + MAX_LIGHTS_PER_MESH * kPerLight];
};

/// One runtime-lit mesh.
struct Entry {
    Lit* triangles;
    Inputs inputs;       ///< as they were when its triangles were lit
    uint32_t frame;      ///< the last frame begin() ran in
    uint16_t triCount;
    uint8_t generation;  ///< 1..255, a triangle of another one is stale
    bool ready;          ///< the mesh and its lights are as they were last time
    bool reached;        ///< a light reaches it
};

/// The mesh is about to be drawn, for the first time in this frame.
inline void begin(Entry& e, uint32_t frame, const PointLight* lights, int lightCount, const int32_t position[3],
                  const int32_t rot[9], const int32_t aabbMin[3], const int32_t aabbMax[3], const void* triangles) {
    e.frame = frame;
    uint32_t* w = e.inputs.w + Inputs::kOfMesh;
    uint32_t changed = 0;
    auto put = [&](uint32_t v) {
        changed |= *w ^ v;
        *w++ = v;
    };
    uint32_t n = 0;
    for (int i = 0; i < lightCount && n < (uint32_t)MAX_LIGHTS_PER_MESH; i++) {
        const PointLight& l = lights[i];
        if (!l.enabled || !lightmath::sphereTouchesAABB(l.x, l.y, l.z, l.radius, aabbMin, aabbMax)) continue;
        n++;
        put((uint32_t)l.x);
        put((uint32_t)l.y);
        put((uint32_t)l.z);
        put((uint32_t)l.radius);
        put(l.intensity | (uint32_t)i << 16);
        put(l.r | (uint32_t)l.g << 8 | (uint32_t)l.b << 16);
    }
    e.reached = n > 0;
    // Out of reach the rest is left alone: a light that goes off and on again
    // finds the colours it left.
    if (n == 0) return;
    w = e.inputs.w;
    put(n);
    put((uint32_t)(uintptr_t)triangles);
    for (int j = 0; j < 3; j++) {
        put((uint32_t)position[j]);
        put((uint32_t)aabbMin[j]);
        put((uint32_t)aabbMax[j]);
    }
    for (int j = 0; j < 9; j++) put((uint32_t)rot[j]);
    e.ready = changed == 0;
    if (e.ready) return;
    if (++e.generation == 0) {
        // Round again: a triangle from 255 changes ago must not look fresh.
        for (int i = 0; i < e.triCount; i++) e.triangles[i].c[0] = 0;
        e.generation = 1;
    }
}

/// The triangle as lit before, or nullptr when that is stale.
inline const Lit* find(const Entry& e, uint32_t tri) {
    const Lit& l = e.triangles[tri];
    return (l.c[0] >> 24) == e.generation ? &l : nullptr;
}

inline void store(Entry& e, uint32_t tri, uint32_t a, uint32_t b, uint32_t c) {
    e.triangles[tri] = {{(a & 0xFFFFFF) | (uint32_t)e.generation << 24, b, c}};
}

}  // namespace lightcache
}  // namespace psxsplash
