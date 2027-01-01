// Host tests for particle tracks in cutscenes and animations: which keyframes
// fire for a window of frames (src/cutscene/particleevent.hh), compiled natively.

#include <stdio.h>
#include <string.h>

#include "cutscene/particleevent.hh"

#include "testing.hh"

using namespace psxsplash;

namespace {

CutsceneKeyframe key(uint16_t frame, ParticleAction action, int16_t count = 0, uint8_t interp = 0) {
    CutsceneKeyframe k;
    k.frameAndInterp = static_cast<uint16_t>((interp << 13) | frame);
    k.values[0] = static_cast<int16_t>(action);
    k.values[1] = count;
    k.values[2] = 0;
    return k;
}

struct Log {
    int n = 0;
    ParticleAction action[16];
    uint32_t count[16];
    void operator()(ParticleAction a, uint32_t c) {
        if (n < 16) { action[n] = a; count[n] = c; }
        n++;
    }
};

// The firing loop a player runs: apply at `frame`, then the next window
// starts one past it.
struct Player {
    uint16_t from = 0;
    void apply(const CutsceneKeyframe* keys, int count, uint16_t frame, Log& log) {
        fireParticleKeys(keys, count, from, frame, [&](ParticleAction a, uint32_t c) { log(a, c); });
        from = frame + 1;
    }
};

}  // namespace

TEST(fires_keys_in_window) {
    CutsceneKeyframe keys[] = {key(0, ParticleAction::Play), key(10, ParticleAction::Burst, 12), key(20, ParticleAction::Stop)};
    Log log;
    fireParticleKeys(keys, 3, 0, 10, [&](ParticleAction a, uint32_t c) { log(a, c); });
    CHECK_EQ(log.n, 2);
    CHECK(log.action[0] == ParticleAction::Play);
    CHECK(log.action[1] == ParticleAction::Burst);
    CHECK_EQ(log.count[1], 12u);
}

TEST(each_key_fires_once_frame_by_frame) {
    CutsceneKeyframe keys[] = {key(0, ParticleAction::Play), key(5, ParticleAction::Burst, 3), key(9, ParticleAction::Stop)};
    Player p;
    Log log;
    for (uint16_t f = 0; f <= 12; f++) p.apply(keys, 3, f, log);
    CHECK_EQ(log.n, 3);
    CHECK(log.action[0] == ParticleAction::Play);
    CHECK(log.action[1] == ParticleAction::Burst);
    CHECK(log.action[2] == ParticleAction::Stop);
}

TEST(same_frame_applied_twice_fires_once) {
    // Slow frames apply the same whole frame again (only the sub-frame moved),
    // and a non-looping end lands on the last frame a second time.
    CutsceneKeyframe keys[] = {key(4, ParticleAction::Burst, 8)};
    Player p;
    Log log;
    p.apply(keys, 1, 3, log);
    p.apply(keys, 1, 4, log);
    p.apply(keys, 1, 4, log);
    CHECK_EQ(log.n, 1);
}

TEST(stepping_over_frames_still_fires) {
    // dt12 can carry several frames in one tick.
    CutsceneKeyframe keys[] = {key(2, ParticleAction::Play), key(3, ParticleAction::Burst, 5), key(7, ParticleAction::Stop)};
    Player p;
    Log log;
    p.apply(keys, 3, 0, log);
    p.apply(keys, 3, 6, log);
    CHECK_EQ(log.n, 2);
    p.apply(keys, 3, 9, log);
    CHECK_EQ(log.n, 3);
    CHECK(log.action[2] == ParticleAction::Stop);
}

TEST(loop_refires) {
    CutsceneKeyframe keys[] = {key(0, ParticleAction::Burst, 4)};
    Player p;
    Log log;
    p.apply(keys, 1, 0, log);
    p.apply(keys, 1, 5, log);
    p.from = 0;  // what the player does when it wraps
    p.apply(keys, 1, 0, log);
    CHECK_EQ(log.n, 2);
}

TEST(interp_bits_and_unknown_actions) {
    // The frame is the low 13 bits whatever the interpolation bits say;
    // an action past Clear, or negative, is skipped; a negative count is 0.
    CutsceneKeyframe keys[] = {key(6, ParticleAction::Clear, 0, 1), key(6, static_cast<ParticleAction>(7)),
                               key(6, static_cast<ParticleAction>(-1)), key(6, ParticleAction::Burst, -5)};
    Log log;
    fireParticleKeys(keys, 4, 6, 6, [&](ParticleAction a, uint32_t c) { log(a, c); });
    CHECK_EQ(log.n, 2);
    CHECK(log.action[0] == ParticleAction::Clear);
    CHECK(log.action[1] == ParticleAction::Burst);
    CHECK_EQ(log.count[1], 0u);
}

TEST(null_and_empty_window) {
    Log log;
    fireParticleKeys(nullptr, 3, 0, 100, [&](ParticleAction a, uint32_t c) { log(a, c); });
    CutsceneKeyframe keys[] = {key(5, ParticleAction::Play)};
    fireParticleKeys(keys, 1, 6, 5, [&](ParticleAction a, uint32_t c) { log(a, c); });
    CHECK_EQ(log.n, 0);
}

int main() { return psxsplash::test::runAll(); }
