// Host tests for command tracks in cutscenes and animations: the shared
// firing window (src/cutscene/commandkeys.hh fireCommandKeys) and the room and Lua
// event keys built on it, compiled natively.

#include <stdio.h>
#include <string.h>

#include "cutscene/commandkeys.hh"

#include "testing.hh"

using namespace psxsplash;

namespace {

CutsceneKeyframe key(uint16_t frame, int16_t a, int16_t b = 0, int16_t c = 0, uint8_t interp = 0) {
    CutsceneKeyframe k;
    k.frameAndInterp = static_cast<uint16_t>((interp << 13) | frame);
    k.values[0] = a;
    k.values[1] = b;
    k.values[2] = c;
    return k;
}

struct RoomLog {
    int n = 0;
    int room[16];
    bool visible[16], force[16];
    void operator()(int r, bool v, bool f) {
        if (n < 16) { room[n] = r; visible[n] = v; force[n] = f; }
        n++;
    }
};

struct EventLog {
    int n = 0;
    int id[16], arg[16];
    void operator()(int i, int a) {
        if (n < 16) { id[n] = i; arg[n] = a; }
        n++;
    }
};

}  // namespace

TEST(command_window_is_inclusive) {
    CutsceneKeyframe keys[] = {key(3, 1), key(4, 2), key(9, 3), key(10, 4)};
    int seen[8], n = 0;
    fireCommandKeys(keys, 4, 4, 9, [&](const CutsceneKeyframe& k) { seen[n++] = k.values[0]; });
    CHECK_EQ(n, 2);
    CHECK_EQ(seen[0], 2);
    CHECK_EQ(seen[1], 3);
}

TEST(command_frame_ignores_interp_bits) {
    CutsceneKeyframe keys[] = {key(7, 1, 0, 0, 4)};
    int n = 0;
    fireCommandKeys(keys, 1, 7, 7, [&](const CutsceneKeyframe&) { n++; });
    CHECK_EQ(n, 1);
}

TEST(command_null_and_empty_window) {
    int n = 0;
    fireCommandKeys(nullptr, 4, 0, 100, [&](const CutsceneKeyframe&) { n++; });
    CutsceneKeyframe keys[] = {key(5, 1)};
    fireCommandKeys(keys, 1, 6, 5, [&](const CutsceneKeyframe&) { n++; });
    CHECK_EQ(n, 0);
}

TEST(room_keys_decode_room_visible_force) {
    // values: room, visible, force; any non-zero is true.
    CutsceneKeyframe keys[] = {key(2, 1, 0, 0), key(4, 0, 1, 1), key(6, 2, 7, -1)};
    RoomLog log;
    fireRoomKeys(keys, 3, 0, 10, 3, [&](int r, bool v, bool f) { log(r, v, f); });
    CHECK_EQ(log.n, 3);
    CHECK_EQ(log.room[0], 1);
    CHECK(!log.visible[0]);
    CHECK(!log.force[0]);
    CHECK_EQ(log.room[1], 0);
    CHECK(log.visible[1]);
    CHECK(log.force[1]);
    CHECK_EQ(log.room[2], 2);
    CHECK(log.visible[2]);
    CHECK(log.force[2]);
}

TEST(room_keys_out_of_range_are_skipped) {
    // As Room.SetVisible: a room past the scene's rooms, or negative, does nothing.
    CutsceneKeyframe keys[] = {key(1, 2), key(1, -1), key(1, 1), key(1, 0)};
    RoomLog log;
    fireRoomKeys(keys, 4, 0, 5, 2, [&](int r, bool v, bool f) { log(r, v, f); });
    CHECK_EQ(log.n, 2);
    CHECK_EQ(log.room[0], 1);
    CHECK_EQ(log.room[1], 0);
    RoomLog none;
    fireRoomKeys(keys, 4, 0, 5, 0, [&](int r, bool v, bool f) { none(r, v, f); });
    CHECK_EQ(none.n, 0);
}

TEST(lua_event_keys_in_order_with_args) {
    CutsceneKeyframe keys[] = {key(0, 3, -7), key(5, 1, 32767), key(5, -2, 0), key(12, 9, 9)};
    EventLog log;
    fireLuaEventKeys(keys, 4, 0, 5, [&](int i, int a) { log(i, a); });
    CHECK_EQ(log.n, 3);
    CHECK_EQ(log.id[0], 3);
    CHECK_EQ(log.arg[0], -7);
    CHECK_EQ(log.id[1], 1);
    CHECK_EQ(log.arg[1], 32767);
    CHECK_EQ(log.id[2], -2);
    CHECK_EQ(log.arg[2], 0);
}

TEST(lua_events_fire_once_across_ticks) {
    // The cursor a player keeps: [from, frame], then from = frame + 1; a slow
    // tick steps over frames, a repeated frame fires nothing.
    CutsceneKeyframe keys[] = {key(2, 1), key(3, 2), key(8, 3)};
    EventLog log;
    uint16_t from = 0;
    const uint16_t frames[] = {0, 1, 1, 5, 5, 9, 9};
    for (uint16_t f : frames) {
        fireLuaEventKeys(keys, 3, from, f, [&](int i, int a) { log(i, a); });
        from = f + 1;
    }
    CHECK_EQ(log.n, 3);
    CHECK_EQ(log.id[0], 1);
    CHECK_EQ(log.id[1], 2);
    CHECK_EQ(log.id[2], 3);
}

int main() { return psxsplash::test::runAll(); }
