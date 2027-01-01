// Host tests for hit boxes (src/world/hitbox.hh, src/world/triggershape.hh), compiled
// natively: which pairs are looked at, when an event is reported and what a
// callback may do.

#include <stdlib.h>

#include <string>
#include <vector>

#include "world/hitbox.hh"
#include "testing.hh"

using namespace psxsplash;

namespace {

constexpr uint8_t A = 1, B = 2, C = 4;
constexpr int32_t FAR_AWAY = 1000000;

// Objects in a row on X, each a box of half-width 50 unless told otherwise.
struct World {
    struct Object {
        int32_t at[3];
        bool on = true;
        bool wasOff = false;
    };
    std::vector<Object> objects;
    std::vector<uint32_t> storage;
    HitBoxes boxes;
    std::string log;
    int32_t playerLo[3] = {FAR_AWAY, 0, 0}, playerHi[3] = {FAR_AWAY + 10, 10, 10};

    explicit World(int capacity) : storage(HitBoxes::bytesFor(capacity) / 4 + 1, 0xdeadbeef) {
        storage.back() = 0x12345678;
        boxes.attach(storage.data(), capacity);
    }
    ~World() { CHECK_EQ(storage.back(), 0x12345678u); }

    int add(int32_t x, uint8_t groups, uint8_t hits, uint8_t shape = triggershape::BOX, int32_t half = 50) {
        const int32_t lo[3] = {-half, -half, -half}, hi[3] = {half, half, half};
        const int id = int(objects.size());
        objects.push_back({{x, 0, 0}});
        boxes.add(uint16_t(id), lo, hi, shape, groups, hits);
        return id;
    }
    void off(int id) {
        objects[id].on = false;
        objects[id].wasOff = true;
    }

    template <typename Begins>
    const std::string& frame(Begins&& extra) {
        log.clear();
        boxes.update(
            [this](uint32_t object, int32_t* at, bool& wasOff) {
                for (int i = 0; i < 3; i++) at[i] = objects[object].at[i];
                wasOff = objects[object].wasOff;
                objects[object].wasOff = false;
                return objects[object].on;
            },
            playerLo, playerHi);
        auto n = [](uint32_t v) { return std::to_string(v); };
        boxes.dispatch(
            [this](uint32_t object) { return objects[object].on && !objects[object].wasOff; },
            [&](uint32_t self, uint32_t other) {
                log += "+" + n(self) + ">" + n(other) + " ";
                extra(int(self), int(other));
            },
            [&](uint32_t self, uint32_t other) {
                log += "-" + n(self) + ">" + n(other) + " ";
                extra(int(self), int(other));
            },
            [&](uint32_t self) { log += "p" + n(self) + " "; });
        return log;
    }
    const std::string& frame() {
        return frame([](int, int) {});
    }
};

bool is(const std::string& got, const char* want) {
    if (got == want) return true;
    printf("    got \"%s\", not \"%s\"\n", got.c_str(), want);
    return false;
}

}  // namespace

// What splashedit-ng's RAM meter counts (core/budget.hh).
TEST(bytes) {
    CHECK_EQ(HitBoxes::bytesFor(3), 216u);
    CHECK_EQ(HitBoxes::bytesFor(40), 3200u);
    CHECK_EQ(HitBoxes::bytesFor(HitBoxes::MAX), 12288u);
}

TEST(only_the_side_that_hits_is_told) {
    World w(4);
    w.add(0, A, 0);    // an enemy
    w.add(60, B, A);   // a shot that hits A
    w.add(-60, C, B);  // hits B, out of reach of it
    CHECK(is(w.frame(), "+1>0 "));
    CHECK(is(w.frame(), ""));  // once
    CHECK(w.boxes.touching(0, 1));
    CHECK(w.boxes.touching(1, 0));
    CHECK(!w.boxes.touching(0, 2));  // they overlap, neither hits the other
    w.objects[1].at[0] = 500;
    CHECK(is(w.frame(), "-1>0 "));
    CHECK(!w.boxes.touching(0, 1));
    CHECK(is(w.frame(), ""));
}

TEST(both_sides_when_both_hit) {
    World w(2);
    w.add(0, A, B);
    w.add(100, B, A);  // edges touch
    CHECK(is(w.frame(), "+0>1 +1>0 "));
    w.objects[0].at[0] = -1;
    CHECK(is(w.frame(), "-0>1 -1>0 "));
}

TEST(a_shot_that_turns_itself_off_reaches_one_target) {
    World w(4);
    w.add(0, B, A);  // the shot comes first in the table
    w.add(20, A, B);
    w.add(40, A, B);
    CHECK(is(w.frame([&](int self, int) {
                 if (self == 0) w.off(0);
             }),
             "+0>1 +1>0 "));
    // The one it hit is told that it is gone; the other never heard of it.
    CHECK(!w.boxes.touching(0, 2));
    CHECK(is(w.frame(), "-1>0 "));
    CHECK(is(w.frame(), ""));
}

TEST(off_and_on_again_in_one_frame_is_a_new_contact) {
    World w(2);
    w.add(0, A, 0);
    w.add(10, B, A);
    CHECK(is(w.frame(), "+1>0 "));
    // Despawned, and spawned again at point-blank range before the next check.
    w.off(1);
    w.objects[1].on = true;
    CHECK(is(w.frame(), "+1>0 "));
    CHECK(is(w.frame(), ""));
    // The same for the one that is hit: the shot hears both.
    w.off(0);
    w.objects[0].on = true;
    CHECK(is(w.frame(), "-1>0 +1>0 "));
}

TEST(an_object_that_goes_off_ends_its_contacts) {
    World w(2);
    w.add(0, A, B);
    w.add(10, B, 0);
    CHECK(is(w.frame(), "+0>1 "));
    w.objects[1].on = false;
    CHECK(is(w.frame(), "-0>1 "));
    w.objects[1].on = true;
    CHECK(is(w.frame(), "+0>1 "));
    w.objects[0].on = false;
    CHECK(is(w.frame(), ""));  // an object that is off hears nothing
}

TEST(an_object_that_is_off_hears_nothing_more_this_frame) {
    World w(3);
    w.add(0, A, B);
    w.add(10, B, 0);
    w.add(200, B, 0);
    CHECK(is(w.frame(), "+0>1 "));
    // 1 leaves as 2 arrives; the first event switches 0 off.
    w.objects[1].at[0] = 900;
    w.objects[2].at[0] = 0;
    CHECK(is(w.frame([&](int self, int) { w.off(self); }), "-0>1 "));
    CHECK(is(w.frame(), ""));
}

TEST(groups_changed_in_a_callback_count_from_the_next_frame) {
    World w(3);
    w.add(0, A, B);
    w.add(10, B, 0);
    w.add(20, B, 0);
    // The first shot sets 0 out of reach of the second.
    CHECK(is(w.frame([&](int, int) { w.boxes.setMasks(0, A, 0); }), "+0>1 "));
    CHECK(is(w.frame(), ""));
    // A target that starts to hit back is told of a new contact, not an old one.
    w.boxes.setMasks(0, A, B);
    CHECK(is(w.frame([&](int, int other) { w.boxes.setMasks(other, B, A); }), "+0>1 +0>2 "));
    CHECK(is(w.frame(), "+0>1 +1>0 +0>2 +2>0 "));
    CHECK(is(w.frame(), ""));
}

TEST(changing_groups_forgets_the_contact) {
    World w(2);
    w.add(0, A, B);
    w.add(10, B, 0);
    CHECK(is(w.frame(), "+0>1 "));
    w.boxes.setMasks(0, A, B);  // no change
    CHECK(is(w.frame(), ""));
    w.boxes.setMasks(1, 0, 0);
    CHECK(is(w.frame(), ""));  // no end event
    w.boxes.setMasks(1, B, 0);
    CHECK(is(w.frame(), "+0>1 "));
    w.boxes.setMasks(1, B | C, 0);
    CHECK(is(w.frame(), "+0>1 "));
    CHECK_EQ(w.boxes.box(1).groups, B | C);
    w.boxes.setMasks(1, 0xff, 0);  // the player bit is not a group
    CHECK_EQ(w.boxes.box(1).groups, 0x7f);
}

TEST(the_player) {
    World w(3);
    w.add(0, A, HitBoxes::HITS_PLAYER);
    w.add(0, HitBoxes::HITS_PLAYER, A);  // "in" the player bit means nothing
    CHECK(is(w.frame(), "+1>0 "));
    w.playerLo[0] = 40, w.playerHi[0] = 60;
    CHECK(is(w.frame(), "p0 "));
    CHECK(is(w.frame(), ""));
    w.off(0);
    w.objects[0].on = true;
    CHECK(is(w.frame(), "-1>0 +1>0 p0 "));
    w.playerLo[0] = 51;
    CHECK(is(w.frame(), ""));
    w.playerLo[0] = 40;
    CHECK(is(w.frame(), "p0 "));
}

TEST(shapes) {
    using namespace triggershape;
    // The corners of two cubes meet; the round shapes inside them do not.
    const uint8_t shapes[] = {BOX, SPHERE, CYLINDER};
    for (uint8_t a : shapes) {
        for (uint8_t b : shapes) {
            World w(2);
            w.add(0, A, B, a);
            w.add(90, B, 0, b);
            w.objects[1].at[2] = 90;
            const bool corner = a == BOX && b == BOX;
            CHECK_EQ(w.frame() == "+0>1 ", corner);
            w.objects[1].at[2] = 0;  // side by side, 10 deep
            w.frame();
            CHECK(w.boxes.touching(0, 1));
            // Up and to the side: only two spheres miss.
            w.objects[1].at[0] = 80;
            w.objects[1].at[1] = 80;
            w.frame();
            CHECK_EQ(w.boxes.touching(0, 1), !(a == SPHERE && b == SPHERE));
        }
    }
}

// Every pair of a full table against a plain search, with things moving,
// turning off and on and changing groups.
TEST(random_against_brute_force) {
    srand(1);
    for (int count : {1, 31, 32, 33, 64, 100, HitBoxes::MAX}) {
        World w(count);
        for (int i = 0; i < count; i++) w.add(rand() % 3000, rand() & 7, rand() & 7, rand() % 3);
        std::vector<char> was(count * count, 0);
        for (int f = 0; f < 60; f++) {
            for (auto& o : w.objects) {
                for (int k = 0; k < 3; k++) o.at[k] = (o.at[k] + rand() % 61 - 30) % 3000;
                if (rand() % 20 == 0) o.on = !o.on;
            }
            std::vector<char> now(count * count, 0);
            std::string want;
            auto n = [](int v) { return std::to_string(v); };
            for (int i = 0; i < count; i++) {
                for (int j = i + 1; j < count; j++) {
                    const HitBox &a = w.boxes.box(i), &b = w.boxes.box(j);
                    const bool ij = a.hits & b.groups, ji = b.hits & a.groups;
                    int32_t lo[2][3], hi[2][3];
                    bool touch = w.objects[i].on && w.objects[j].on && (ij || ji);
                    for (int k = 0; k < 3; k++) {
                        lo[0][k] = w.objects[i].at[k] - 50, hi[0][k] = w.objects[i].at[k] + 50;
                        lo[1][k] = w.objects[j].at[k] - 50, hi[1][k] = w.objects[j].at[k] + 50;
                        touch = touch && lo[0][k] <= hi[1][k] && hi[0][k] >= lo[1][k];
                    }
                    using namespace triggershape;
                    if (touch && a.shape != BOX && b.shape != BOX) {
                        touch = roundsTouch(a.shape, lo[0], hi[0], b.shape, lo[1], hi[1]);
                    } else if (touch) {
                        touch = touches(a.shape, lo[0], hi[0], lo[1], hi[1]) && touches(b.shape, lo[1], hi[1], lo[0], hi[0]);
                    }
                    now[i * count + j] = touch;
                    const bool before = was[i * count + j];
                    if (before && !touch) {
                        if (ij && w.objects[i].on) want += "-" + n(i) + ">" + n(j) + " ";
                        if (ji && w.objects[j].on) want += "-" + n(j) + ">" + n(i) + " ";
                    }
                    if (touch && !before) {
                        if (ij) want += "+" + n(i) + ">" + n(j) + " ";
                        if (ji) want += "+" + n(j) + ">" + n(i) + " ";
                    }
                }
            }
            CHECK(w.frame() == want);
            was = now;
        }
    }
}

int main() { return psxsplash::test::runAll(); }
