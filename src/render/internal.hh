#pragma once

// What renderer.cpp and the files of src/render share.

#include <EASTL/vector.h>

#include <psyqo/fixed-point.hh>
#include <psyqo/gte-kernels.hh>
#include <psyqo/gte-registers.hh>
#include <psyqo/trigonometry.hh>

#include "../otdepth.hh"
#include "../renderer.hh"
#include "../scratchstack.hh"
#include "../screenmode.hh"

using psxsplash::offScratchpad;
using psxsplash::onScratchpadStack;

using namespace psyqo::fixed_point_literals;
using namespace psyqo::trig_literals;
using namespace psyqo::GTE;
using psxsplash::currentScreen;
using psxsplash::ScreenMode;

// The triangles the renderer loses or bends (m_lost, printed by reportPeaks).
// A few adds a frame, kept in every build: the same engine is the editor's
// and the disc's, and only its report is the editor's.
#define RENDER_LOST(...) __VA_ARGS__

// A branch that few triangles take. The compiler moves it to the end of the
// function, so that what every triangle runs stays together: the instruction
// cache is 4 KB, and the paths of one triangle add up to more than twice that.
#define UNLIKELY(x) __builtin_expect(!!(x), 0)
// Functions a triangle goes through one after the other, next to each other in
// RAM and in this order, so that they do not evict each other either: the loops
// over triangles end where processProjected, which they call, begins.
#define TRIANGLE_PATH __attribute__((section(".text.psxsplash_triangle"), no_reorder))

// Whether the object's box touches the frustum.
static inline bool inView(const psxsplash::Frustum& frustum, const psxsplash::GameObject& obj) {
    psxsplash::BVHNode box;
    box.minX = obj.aabbMinX; box.minY = obj.aabbMinY; box.minZ = obj.aabbMinZ;
    box.maxX = obj.aabbMaxX; box.maxY = obj.aabbMaxY; box.maxZ = obj.aabbMaxZ;
    return frustum.testAABB(box);
}
