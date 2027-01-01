// Host tests for levels of detail (src/mesh/lodmath.hh), compiled natively.

#include "mesh/lodmath.hh"

#include "testing.hh"

using namespace psxsplash;
using namespace psxsplash::lodmath;

namespace {
LodRecord three(bool hide) { return {{5, 6, 7, 0}, 3, uint8_t(hide), 0, 0, {1000, 2000, 4000, 0}, 0}; }
uint8_t at(const LodRecord& r, uint32_t d, uint8_t current) { return pick(r, d * d, current); }
}  // namespace

TEST(gap_to_a_range) {
    CHECK_EQ(gap(5, 0, 10), 0u);
    CHECK_EQ(gap(-5, 0, 10), 5u);
    CHECK_EQ(gap(25, 0, 10), 15u);
    CHECK_EQ(gap(1000000, 0, 10), uint32_t(MAX_DISTANCE));
    CHECK_EQ(gap(INT32_MAX, INT32_MIN, INT32_MIN + 1), uint32_t(MAX_DISTANCE));  // the difference wraps
    // Three of the largest fit in 32 bits.
    CHECK(3ull * MAX_DISTANCE * MAX_DISTANCE <= UINT32_MAX);
}

TEST(versions_by_distance) {
    const LodRecord r = three(false);
    CHECK_EQ(at(r, 0, 0), 0);
    CHECK_EQ(at(r, 999, 0), 0);
    CHECK_EQ(at(r, 1000, 0), 1);
    CHECK_EQ(at(r, 1999, 0), 1);
    CHECK_EQ(at(r, 2000, 0), 2);
    CHECK_EQ(at(r, 30000, 0), 2);  // the last one has no end
}

TEST(hides_past_the_last) {
    const LodRecord r = three(true);
    CHECK_EQ(at(r, 3999, 2), 2);
    CHECK_EQ(at(r, 4000, 2), 3);
}

TEST(no_flicker_on_the_line) {
    const LodRecord r = three(false);
    // Out at 1000; back in only below 1000 - 62.
    CHECK_EQ(at(r, 999, 1), 1);
    CHECK_EQ(at(r, 938, 1), 1);
    CHECK_EQ(at(r, 937, 1), 0);
    // A jump over more than one version lands on the right one.
    CHECK_EQ(at(r, 10, 2), 0);
    CHECK_EQ(at(r, 1500, 2), 1);
    CHECK_EQ(at(r, 1990, 2), 2);
}

TEST(records_of_a_broken_pack) {
    LodRecord r = three(false);
    CHECK(valid(r, 8));
    CHECK(!valid(r, 7));
    r.count = 1;
    CHECK(!valid(r, 8));
    r.hideLast = 1;  // only disappears
    CHECK(valid(r, 8));
    CHECK_EQ(at(r, 999, 0), 0);
    CHECK_EQ(at(r, 1000, 0), 1);
    r.count = 5;
    CHECK(!valid(r, 8));
}

int main() { return psxsplash::test::runAll(); }
