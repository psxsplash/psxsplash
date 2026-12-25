#pragma once

// Particle tracks in cutscenes and animations (TrackType::ParticleEvent). The
// track's target is a particle emitter, by its index in the scene's particle
// table, carried in the track record's pad byte the way light tracks carry a
// light index. Each keyframe is a one-shot command fired once when playback
// reaches its frame: values[0] is the action, values[1] the particle count for
// a burst. Interpolation bits are ignored.
//
// Free of psyqo so the firing rule compiles in tests/host.

#include <stdint.h>

#include "commandkeys.hh"

namespace psxsplash {

enum class ParticleAction : int16_t {
    Stop  = 0,
    Play  = 1,
    Burst = 2,
    Clear = 3,
};

/// Calls fire(action, count) for every keyframe whose frame lies in
/// [from, to], in keyframe order (the window rule is commandkeys.hh
/// fireCommandKeys, shared by all command tracks). Unknown actions are skipped.
template <typename Fire>
void fireParticleKeys(const CutsceneKeyframe* keys, int count, uint16_t from, uint16_t to, Fire&& fire) {
    fireCommandKeys(keys, count, from, to, [&](const CutsceneKeyframe& k) {
        const int16_t action = k.values[0];
        if (action < 0 || action > static_cast<int16_t>(ParticleAction::Clear)) return;
        const int16_t n = k.values[1];
        fire(static_cast<ParticleAction>(action), n > 0 ? static_cast<uint32_t>(n) : 0u);
    });
}

}  // namespace psxsplash
