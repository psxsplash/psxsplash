// Host tests for the point-in-room test (src/roommath.hh): which room an
// object's position lies in, and whether Room.SetVisible(room, false) hides
// it. The renderer uses it for the moving and skinned object passes.

#include "roommath.hh"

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
    // The margin grows the box (the camera fallback's 0.5 unit).
    CHECK_EQ(roomContaining(kRooms, 3, 4 * U, -U, 0, 0), -1);
    CHECK_EQ(roomContaining(kRooms, 3, 3 * U + U / 4, -U, -7 * U / 4, U / 2), 1);  // off the closet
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

int main() { return psxsplash::test::runAll(); }
