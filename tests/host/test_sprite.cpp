// Host tests for the sprite math (src/sprites/spritemath.cpp), compiled natively.
//
// The rendering needs a PlayStation. This does not — and this is where the bugs
// actually are: off-by-one frame advances, wrap-around on a sheet's grid, and
// yaw sectors that snap to the wrong direction. All of that is arithmetic, so
// all of it is checkable here rather than by squinting at an emulator.

#include "render/texrect.hh"
#include "sprites/spritemath.hh"

#include "testing.hh"

using namespace psxsplash;
using namespace psxsplash::spritemath;

namespace {

/// 4 columns x 2 rows of 16x16 cells, based at texel (32, 64) in its page.
SpriteSheet makeSheet() {
    SpriteSheet s{};
    s.name = "test";
    s.u0 = 32;
    s.v0 = 64;
    s.cellW = 16;
    s.cellH = 16;
    s.cols = 4;
    s.rows = 2;
    return s;
}

}  // namespace

// ---------------------------------------------------------------------------
// advanceAnim
// ---------------------------------------------------------------------------

TEST(anim_holds_frame_until_duration_elapses) {
    // duration 3 => the frame must survive two ticks and change on the third.
    auto t1 = advanceAnim(0, 0, 4, 3, true);
    CHECK_EQ(t1.frame, 0);
    CHECK_EQ(t1.timer, 1);
    CHECK(!t1.finished);

    auto t2 = advanceAnim(t1.frame, t1.timer, 4, 3, true);
    CHECK_EQ(t2.frame, 0);
    CHECK_EQ(t2.timer, 2);

    auto t3 = advanceAnim(t2.frame, t2.timer, 4, 3, true);
    CHECK_EQ(t3.frame, 1);
    CHECK_EQ(t3.timer, 0);
    CHECK(!t3.finished);
}

TEST(anim_duration_one_advances_every_tick) {
    auto t = advanceAnim(0, 0, 4, 1, true);
    CHECK_EQ(t.frame, 1);
    CHECK_EQ(t.timer, 0);
}

TEST(anim_loops_back_to_zero_and_never_finishes) {
    auto t = advanceAnim(3, 0, 4, 1, true);  // last frame of a 4-frame loop
    CHECK_EQ(t.frame, 0);
    CHECK(!t.finished);
}

TEST(anim_without_loop_holds_last_frame_and_reports_finished) {
    auto t = advanceAnim(3, 0, 4, 1, false);
    CHECK_EQ(t.frame, 3);  // holds, does not wrap
    CHECK(t.finished);
}

TEST(anim_finished_only_fires_at_the_end_not_before) {
    for (uint8_t f = 0; f < 3; f++) {
        auto t = advanceAnim(f, 0, 4, 1, false);
        CHECK(!t.finished);
    }
}

TEST(anim_single_frame_nonlooping_finishes_after_its_duration) {
    auto t1 = advanceAnim(0, 0, 1, 2, false);
    CHECK(!t1.finished);  // still dwelling
    auto t2 = advanceAnim(t1.frame, t1.timer, 1, 2, false);
    CHECK(t2.finished);
}

TEST(anim_zero_duration_advances_instead_of_freezing) {
    // Bad exporter data must degrade to a fast animation, never to a hang.
    auto t = advanceAnim(0, 0, 4, 0, true);
    CHECK_EQ(t.frame, 1);
}

TEST(anim_zero_frames_is_finished_not_a_divide_by_zero) {
    auto t = advanceAnim(0, 0, 0, 4, true);
    CHECK_EQ(t.frame, 0);
    CHECK(t.finished);
}

TEST(anim_full_cycle_takes_frameCount_times_duration_ticks) {
    // The property that matters to a designer: a 4-frame anim held 3 frames each
    // returns to frame 0 after exactly 12 ticks.
    uint8_t frame = 0, timer = 0;
    int ticks = 0;
    for (int i = 0; i < 12; i++) {
        auto t = advanceAnim(frame, timer, 4, 3, true);
        frame = t.frame;
        timer = t.timer;
        ticks++;
    }
    CHECK_EQ(ticks, 12);
    CHECK_EQ(frame, 0);
    CHECK_EQ(timer, 0);
}

// ---------------------------------------------------------------------------
// frameToUV
// ---------------------------------------------------------------------------

TEST(uv_frame_zero_is_the_sheet_origin) {
    SpriteSheet s = makeSheet();
    uint8_t u, v;
    frameToUV(s, 0, u, v);
    CHECK_EQ(u, 32);
    CHECK_EQ(v, 64);
}

TEST(uv_walks_across_the_row) {
    SpriteSheet s = makeSheet();
    uint8_t u, v;
    frameToUV(s, 2, u, v);
    CHECK_EQ(u, 32 + 2 * 16);
    CHECK_EQ(v, 64);
}

TEST(uv_wraps_to_the_next_row_after_the_last_column) {
    SpriteSheet s = makeSheet();
    uint8_t u, v;
    frameToUV(s, 4, u, v);  // cols == 4, so frame 4 starts row 1
    CHECK_EQ(u, 32);
    CHECK_EQ(v, 64 + 16);
}

TEST(uv_last_cell_of_the_grid) {
    SpriteSheet s = makeSheet();
    uint8_t u, v;
    frameToUV(s, 7, u, v);
    CHECK_EQ(u, 32 + 3 * 16);
    CHECK_EQ(v, 64 + 16);
}

TEST(uv_zero_cols_does_not_divide_by_zero) {
    SpriteSheet s = makeSheet();
    s.cols = 0;
    uint8_t u, v;
    frameToUV(s, 3, u, v);  // must not crash; degenerates to one cell per row
    CHECK_EQ(u, 32);
    CHECK_EQ(v, (uint8_t)(64 + 3 * 16));
}

// ---------------------------------------------------------------------------
// facingFromYaw
// ---------------------------------------------------------------------------

TEST(facing_yaw_zero_is_direction_zero) {
    CHECK_EQ(facingFromYaw(0, 8), 0);
}

TEST(facing_rounds_to_nearest_sector_not_down) {
    // With 8 directions each sector is 256 raw units, and direction d owns the
    // half-open interval [d*256 - 128, d*256 + 128) — centred on its own angle
    // rather than starting there. Ties round up, so both edges of direction 0
    // resolve consistently: +128 leaves it upward, and -128 enters it.
    CHECK_EQ(facingFromYaw(127, 8), 0);
    CHECK_EQ(facingFromYaw(128, 8), 1);
    CHECK_EQ(facingFromYaw(-128, 8), 0);
    CHECK_EQ(facingFromYaw(-129, 8), 7);  // one below the edge falls back a sector
}

TEST(facing_quarter_turn_with_four_directions) {
    // Full turn is 2048, so a quarter turn is 512.
    CHECK_EQ(facingFromYaw(512, 4), 1);
    CHECK_EQ(facingFromYaw(1024, 4), 2);
    CHECK_EQ(facingFromYaw(1536, 4), 3);
}

TEST(facing_wraps_at_a_full_turn) {
    CHECK_EQ(facingFromYaw(2048, 8), 0);
    CHECK_EQ(facingFromYaw(2048 + 512, 8), facingFromYaw(512, 8));
}

TEST(facing_handles_negative_yaw) {
    // C's % keeps the dividend's sign; a naive implementation returns garbage
    // or indexes out of the animation table here.
    CHECK_EQ(facingFromYaw(-512, 4), 3);
    CHECK_EQ(facingFromYaw(-2048, 8), 0);
    CHECK_EQ(facingFromYaw(-4096 - 512, 4), 3);
}

TEST(facing_is_always_in_range_for_every_yaw) {
    // The result indexes an animation table, so an out-of-range value is a
    // wild read. Sweep a full turn either side at every direction count.
    for (uint8_t dirs = 1; dirs <= 16; dirs++) {
        for (int32_t yaw = -4096; yaw <= 4096; yaw += 7) {
            uint8_t d = facingFromYaw(yaw, dirs);
            if (d >= dirs) {
                CHECK_EQ(d, 0);  // reports the offending value
                return;
            }
        }
    }
    CHECK(true);
}

TEST(facing_zero_directions_does_not_divide_by_zero) {
    CHECK_EQ(facingFromYaw(500, 0), 0);
}

// ---------------------------------------------------------------------------
// texrect
// ---------------------------------------------------------------------------

namespace {

struct Rect {
    struct { int16_t x, y; } position, size;
    struct { uint8_t u, v; } texInfo;
};

/// The texel the GPU shows at column `i` of a rectangle, as measured on consoles.
int shownTexel(int u, int i, int bitDepth) {
    const int line = 16 >> bitDepth;
    if (!(u & 1) || !(i & 1)) return u + i;
    return (u + i) % line ? u + i : u + i - 1;
}

bool exact(const Rect& r, int x0, int u0, int bitDepth) {
    for (int i = 0; i < r.size.x; i++)
        if (shownTexel(r.texInfo.u, i, bitDepth) - u0 != r.position.x + i - x0) return false;
    return true;
}

}  // namespace

TEST(texrect_cuts_exactly_the_rectangles_which_show_a_wrong_texel) {
    int cuts = 0, wrong = 0;
    for (int depth = 0; depth < 3; depth++)
        for (int u = 0; u < 256; u++)
            for (int w = 1; u + w <= 256; w++) {
                Rect a{{100, 20}, {int16_t(w), 8}, {uint8_t(u), 3}};
                const bool cut = texrect::needsCut(uint8_t(u), w, uint8_t(depth));
                if (cut == exact(a, 100, u, depth)) wrong++;
                if (!cut) continue;
                cuts++;
                Rect b;
                texrect::cut(a, b);
                if (!exact(a, 100, u, depth) || !exact(b, 100, u, depth)) wrong++;
                if (a.size.x != 1 || b.position.x != 101 || b.size.x != w - 1 || b.size.y != 8 || b.texInfo.v != 3) wrong++;
            }
    CHECK_EQ(wrong, 0);
    CHECK(cuts > 1000);
}

TEST(texrect_ends_show_every_texel) {
    // What the GPU draws: pixel i of n has the coordinate from + i * (to - from) / n, rounded.
    const auto shown = [](texrect::Ends e, int i, int n) {
        return int(double(e.from) + double(i) * (int(e.to) - int(e.from)) / n + 0.5);
    };
    for (int flip = 0; flip < 2; flip++)
        for (int count = 1; count <= 32; count++) {
            const texrect::Ends e = texrect::ends(40, count, count, flip);
            bool ok = true;
            for (int i = 0; i < count; i++) ok = ok && shown(e, i, count) == (flip ? 40 + count - 1 - i : 40 + i);
            CHECK(ok);
        }
    // Twice the size: no texel of a neighbour.
    for (int flip = 0; flip < 2; flip++)
        for (int i = 0; i < 64; i++) {
            const int t = shown(texrect::ends(40, 16, 64, flip), i, 64);
            CHECK(t >= 40 && t < 56);
        }
    // In parts: every place in the page, the edges included.
    int wrong = 0, twice = 0;
    for (int flip = 0; flip < 2; flip++)
        for (int count = 1; count <= 32; count++)
            for (int first = 0; first + count <= 256; first++) {
                const texrect::Parts p = texrect::parts(first, count, count, flip);
                int at = 0;
                for (int k = 0; k < p.count; k++) {
                    if (p.part[k].at != at) wrong++;
                    for (int i = 0; i < p.part[k].size; i++, at++)
                        if (shown(p.part[k].ends, i, p.part[k].size) != (flip ? first + count - 1 - at : first + at)) wrong++;
                }
                if (at != count) wrong++;
                twice += p.count == 2;
            }
    CHECK_EQ(wrong, 0);
    CHECK_EQ(twice, 62);
    CHECK_EQ(texrect::parts(0, 16, 32, true).count, 1);
    // No room for one past the end.
    CHECK_EQ(texrect::ends(240, 16, 16, false).to, 255);
    CHECK_EQ(texrect::ends(0, 16, 16, true).to, 0);
}

int main() { return psxsplash::test::runAll(); }
