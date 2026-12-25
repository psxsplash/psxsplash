// Host tests for the anchor arithmetic of canvas elements (src/uilayout.hh),
// compiled natively.

#include "uilayout.hh"

#include "testing.hh"

using namespace psxsplash;
using namespace psxsplash::uilayout;

// The fields of UIElement that moveTo touches.
struct Element {
    int16_t x, y, w, h;
    uint8_t anchorMinX, anchorMinY, anchorMaxX, anchorMaxY;
};

TEST(a_stretched_size_is_the_span_and_the_offset) {
    CHECK_EQ(stretchedSize(0, 0, 320, 64), 64);
    CHECK_EQ(stretchedSize(128, 128, 320, 64), 64);
    CHECK_EQ(stretchedSize(64, 192, 320, 0), 160);
    CHECK_EQ(stretchedSize(0, 255, 320, 2), 320);
    CHECK_EQ(stretchedSize(0, 128, 240, -20), 100);
}

TEST(moving_keeps_the_size) {
    Element e{0, 0, 2, -8, 0, 64, 255, 192};  // stretched on both axes
    moveTo(e, 30, -5, 320, 240);
    CHECK_EQ(e.x, 30); CHECK_EQ(e.y, -5);
    CHECK_EQ(e.w, 320); CHECK_EQ(e.h, 112);
    CHECK_EQ(e.anchorMinX, 0); CHECK_EQ(e.anchorMinY, 0); CHECK_EQ(e.anchorMaxX, 0); CHECK_EQ(e.anchorMaxY, 0);
    moveTo(e, 31, 6, 320, 240);  // again
    CHECK_EQ(e.x, 31); CHECK_EQ(e.w, 320); CHECK_EQ(e.h, 112);
    Element p{4, 4, 50, 60, 128, 128, 128, 128};  // anchored to a point
    moveTo(p, 7, 8, 320, 240);
    CHECK_EQ(p.x, 7); CHECK_EQ(p.w, 50); CHECK_EQ(p.h, 60);
}

int main() { return psxsplash::test::runAll(); }
