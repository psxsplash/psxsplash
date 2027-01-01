// Host tests for the point-in-room test (src/render/roommath.hh): which room an
// object's position lies in, and whether Room.SetVisible(room, false) hides
// it, and the Room.SetVisible state bookkeeping (hidden / forced counts).
// The renderer uses it for the moving and skinned object passes.

#include "render/roommath.hh"

#include "testing.hh"

using namespace psxsplash::roommath;

namespace {
// The RoomData AABB fields only; roommath is templated on the room type.
struct Box { int32_t aabbMinX, aabbMinY, aabbMinZ, aabbMaxX, aabbMaxY, aabbMaxZ; };
constexpr int32_t U = 4096;  // one unit, 20.12
// West x in [-3,0], East x in [0,3], a closet nested in East.
const Box kRooms[] = {
    {-3 * U, -2 * U, -2 * U, 0, 0, 2 * U},
    {0, -2 * U, -2 * U, 3 * U, 0, 2 * U},
    {2 * U, -U, -U, 3 * U, 0, U},
};
}  // namespace

TEST(position_picks_its_room) {
    CHECK_EQ(roomContaining(kRooms, 3, -U, -U, 0, 0), 0);
    CHECK_EQ(roomContaining(kRooms, 2, U, -U, 0, 0), 1);
    // Nested: the smaller room wins.
    CHECK_EQ(roomContaining(kRooms, 3, 2 * U + U / 2, -U / 2, 0, 0), 2);
    // Outside every room.
    CHECK_EQ(roomContaining(kRooms, 3, 5 * U, -U, 0, 0), -1);
    CHECK_EQ(roomContaining(kRooms, 3, 0, U, 0, 0), -1);
    // The margin grows the box (the renderer's, the player's radius).
    CHECK_EQ(roomContaining(kRooms, 3, 4 * U, -U, 0, 0), -1);
    CHECK_EQ(roomContaining(kRooms, 3, 3 * U + U / 4, -U, -7 * U / 4, U / 2), 1);  // off the closet
}

TEST(cutscene_camera_picks_its_room) {
    // Over East's floor, in the closet's box too: East, whose geometry it films.
    CHECK_EQ(cutsceneRoom(kRooms, 3, 1, 2 * U + U / 2, -U / 2, 0), 1);
    // The floor is another room's, a storey away: the room around the camera.
    CHECK_EQ(cutsceneRoom(kRooms, 3, 0, U, -U, 0), 1);
    CHECK_EQ(cutsceneRoom(kRooms, 3, -1, U, -U, 0), 1);
    // Above every room: the floor's, or none.
    CHECK_EQ(cutsceneRoom(kRooms, 3, 1, U, -9 * U, 0), 1);
    CHECK_EQ(cutsceneRoom(kRooms, 3, -1, U, -9 * U, 0), -1);
}

TEST(hidden_room_hides_only_its_objects) {
    uint8_t hidden[3] = {0, 1, 0};
    CHECK(inHiddenRoom(kRooms, 3, hidden, U, -U, 0));        // in East
    CHECK(!inHiddenRoom(kRooms, 3, hidden, -U, -U, 0));      // in West
    CHECK(!inHiddenRoom(kRooms, 3, hidden, 5 * U, -U, 0));   // in no room
    CHECK(!inHiddenRoom(kRooms, 3, hidden, 2 * U + U / 2, -U / 2, 0));  // closet, visible
    hidden[2] = 1; hidden[1] = 0;
    CHECK(inHiddenRoom(kRooms, 3, hidden, 2 * U + U / 2, -U / 2, 0));
    CHECK(!inHiddenRoom(kRooms, 3, hidden, U, -U, 0));
    // No hidden array: nothing is hidden.
    CHECK(!inHiddenRoom(kRooms, 3, static_cast<const uint8_t*>(nullptr), U, -U, 0));
}

TEST(forced_room_hides_nothing) {
    uint8_t states[3] = {ROOM_NORMAL, ROOM_FORCED, ROOM_HIDDEN};
    CHECK(!inHiddenRoom(kRooms, 3, states, U, -U, 0));                 // East, forced
    CHECK(inHiddenRoom(kRooms, 3, states, 2 * U + U / 2, -U / 2, 0));  // closet, hidden
}

TEST(set_visible_force_states) {
    // Room.SetVisible(room, visible, force)
    CHECK_EQ(roomStateFor(true, false), ROOM_NORMAL);
    CHECK_EQ(roomStateFor(false, false), ROOM_HIDDEN);
    CHECK_EQ(roomStateFor(true, true), ROOM_FORCED);
    CHECK_EQ(roomStateFor(false, true), ROOM_HIDDEN);
}

TEST(set_room_state_keeps_counts) {
    uint8_t states[3] = {0, 0, 0};
    int hidden = 0, forced = 0;
    setRoomState(states, hidden, forced, 1, ROOM_FORCED);
    CHECK_EQ(forced, 1); CHECK_EQ(hidden, 0);
    setRoomState(states, hidden, forced, 1, ROOM_FORCED);  // again: no change
    CHECK_EQ(forced, 1);
    setRoomState(states, hidden, forced, 1, ROOM_HIDDEN);  // forced -> hidden
    CHECK_EQ(forced, 0); CHECK_EQ(hidden, 1);
    setRoomState(states, hidden, forced, 2, ROOM_FORCED);
    setRoomState(states, hidden, forced, 1, ROOM_NORMAL);
    CHECK_EQ(forced, 1); CHECK_EQ(hidden, 0);
    setRoomState(states, hidden, forced, 2, ROOM_NORMAL);  // back to plain portals
    CHECK_EQ(forced, 0); CHECK_EQ(hidden, 0);
    CHECK_EQ(states[0], ROOM_NORMAL); CHECK_EQ(states[1], ROOM_NORMAL); CHECK_EQ(states[2], ROOM_NORMAL);
}

TEST(rooms_load_in_their_start_state) {
    struct R { uint8_t startState; };
    const R rooms[4] = {{ROOM_HIDDEN}, {ROOM_FORCED}, {ROOM_NORMAL}, {7}};  // 7: from a newer pack
    uint8_t states[4] = {0, 0, 0, 0};
    int hidden = 0, forced = 0;
    loadRoomStates(rooms, 4, states, hidden, forced);
    CHECK_EQ(states[0], ROOM_HIDDEN); CHECK_EQ(states[1], ROOM_FORCED);
    CHECK_EQ(states[2], ROOM_NORMAL); CHECK_EQ(states[3], ROOM_NORMAL);
    CHECK_EQ(hidden, 1); CHECK_EQ(forced, 1);
}

int main() { return psxsplash::test::runAll(); }
