#pragma once

#include <stdint.h>

#include "../features.hh"

// What of the engine a game uses. SplashEdit knows, and writes the features no
// scene and no script of the game needs into every splashpack. The memory of those
// that are a piece of the image of their own (reclaim.ld) goes to the heap when
// the first scene loads. From then on nothing may call into them.

namespace psxsplash {

/// The bits of the splashpack header's unusedFeatures, which are those of the
/// features in the engine's tag (psexetag.cpp).
enum class Feature : uint8_t {
    Net = 1,
    Sprites = 3,
    Skin = 4,
    Cutscene = 5,
    MemCard = 8,
    Agents = 10,
    Shadows = 12,
    Particles = 15,
    Movie = 16,
    Music = 26,
    Terrain = 27,
};

namespace features {

extern uint32_t g_gone;

/// False once the feature's memory was given away.
inline bool used(Feature f) { return !(g_gone & (1u << static_cast<unsigned>(f))); }

/// Gives away what a splashpack says the game doesn't use. The first call
/// decides. A later pack of the same game says the same, so one that needs a
/// feature that is gone stops the engine with a message.
void setUnused(uint32_t unused);

}  // namespace features
}  // namespace psxsplash
