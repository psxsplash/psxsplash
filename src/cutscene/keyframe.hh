#pragma once

// The cutscene/animation keyframe as the splashpack stores it, kept free of
// psyqo so interpolation.cpp compiles natively in tests/host.

#include <stdint.h>

namespace psxsplash {

enum class InterpMode : uint8_t {
    Linear    = 0, 
    Step      = 1, 
    EaseIn    = 2, 
    EaseOut   = 3, 
    EaseInOut = 4, 
};

struct CutsceneKeyframe {
    // Upper 3 bits = InterpMode (0-7), lower 13 bits = frame number (0-8191).
    // At 30fps, max frame 8191 ~ 4.5 minutes.
    uint16_t frameAndInterp;
    int16_t  values[3];

    uint16_t getFrame() const { return frameAndInterp & 0x1FFF; }
    InterpMode getInterp() const { return static_cast<InterpMode>(frameAndInterp >> 13); }
};
static_assert(sizeof(CutsceneKeyframe) == 8, "CutsceneKeyframe must be 8 bytes");

}  // namespace psxsplash
