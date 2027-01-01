#pragma once

#include <stdint.h>

// The sounds a scene starts with (v39+): props that play their audio clip
// without a script, as Audio.PlayAt with the clip's own near and far would.
// The table is a uint16 count and a uint16 pad, then `count` of these.

namespace psxsplash {

struct StartSound {
    static constexpr uint16_t NO_OBJECT = 0xFFFF;

    uint16_t clip;
    uint16_t object;  ///< the game object it follows, or NO_OBJECT: it stays at x, y, z
    int32_t x, y, z;  ///< world position, 20.12
    uint8_t volume;   ///< 0-128
    uint8_t pad[3];
};
static_assert(sizeof(StartSound) == 20, "StartSound must be 20 bytes");

}  // namespace psxsplash
