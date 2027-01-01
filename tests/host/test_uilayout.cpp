// Host tests for the anchor arithmetic of canvas elements (src/ui/uilayout.hh),
// compiled natively.

#include "ui/uilayout.hh"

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

TEST(a_text_is_as_wide_as_its_characters) {
    CHECK_EQ(textWidth("", nullptr), 0);
    CHECK_EQ(textWidth("Score 0", nullptr), 56);
    uint8_t advances[96] = {};
    advances[' ' - 32] = 3; advances['i' - 32] = 4; advances['M' - 32] = 9; advances['?' - 32] = 7;
    CHECK_EQ(textWidth("Mi i", advances), 9 + 4 + 3 + 4);
    CHECK_EQ(textWidth("\x01\xe9", advances), 14);  // drawn as question marks
}

TEST(a_text_is_aligned_in_its_rect) {
    CHECK_EQ(alignedX(TextAlign::Left, 10, 100, 40), 10);
    CHECK_EQ(alignedX(TextAlign::Centre, 10, 100, 40), 40);
    CHECK_EQ(alignedX(TextAlign::Centre, 10, 100, 41), 39);
    CHECK_EQ(alignedX(TextAlign::Right, 10, 100, 40), 70);
    CHECK_EQ(alignedX(TextAlign::Centre, 10, 20, 40), 0);
    CHECK_EQ(alignedX(TextAlign::Right, 10, 20, 40), -10);
}

int main() { return psxsplash::test::runAll(); }
