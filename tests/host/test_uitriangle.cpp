// Host tests for the Triangle canvas element's arithmetic (src/uitriangle.hh),
// compiled natively.

#include "uitriangle.hh"

#include <string.h>

#include "testing.hh"

using namespace psxsplash;
using namespace psxsplash::uitriangle;

// Apex up, filling its rect, neutral colours, untextured.
static UITriangleData filling() {
    UITriangleData t;
    memset(&t, 0, sizeof t);
    t.points[0][0] = 2048, t.points[0][1] = 0;
    t.points[1][0] = 4096, t.points[1][1] = 4096;
    t.points[2][0] = 0, t.points[2][1] = 4096;
    memset(t.colors, 128, sizeof t.colors);
    return t;
}

TEST(points_are_fractions_of_the_rect) {
    CHECK_EQ(scalePoint(10, 64, 0), 10);
    CHECK_EQ(scalePoint(10, 64, 2048), 42);
    CHECK_EQ(scalePoint(10, 64, 4096), 74);
    // To the nearest pixel, a half up: 0.5 of 33 is 16.5.
    CHECK_EQ(scalePoint(0, 33, 2048), 17);
    CHECK_EQ(scalePoint(0, 33, 2047), 16);
    CHECK_EQ(scalePoint(-20, 33, 2048), -3);
    // The largest rect the format holds does not overflow.
    CHECK_EQ(scalePoint(0, 32767, 4096), 32767);
}

TEST(a_whole_pixel_survives_the_fraction) {
    // The editor stores pixel p of a w wide rect as round(4096 * p / w).
    for (int w = 1; w <= 1023; w++)
        for (int p = 0; p <= w; p += (w > 64 ? 7 : 1)) CHECK_EQ(scalePoint(5, w, (4096 * p + w / 2) / w), 5 + p);
}

TEST(colours_multiply_around_128) {
    CHECK_EQ(mulColor(200, 128), 200);
    CHECK_EQ(mulColor(255, 128), 255);
    CHECK_EQ(mulColor(200, 64), 100);
    CHECK_EQ(mulColor(100, 255), 199);
    CHECK_EQ(mulColor(200, 255), 255);  // 398 clamps
    CHECK_EQ(mulColor(200, 0), 0);
    CHECK_EQ(mulColor(0, 255), 0);
}

TEST(a_triangle_follows_its_rect) {
    const UITriangleData t = filling();
    Shape s;
    CHECK(resolve(t, 100, 50, 64, 48, 240, 120, 60, s));
    CHECK_EQ(s.x[0], 132); CHECK_EQ(s.y[0], 50);
    CHECK_EQ(s.x[1], 164); CHECK_EQ(s.y[1], 98);
    CHECK_EQ(s.x[2], 100); CHECK_EQ(s.y[2], 98);
    CHECK(!s.gouraud);
    CHECK(!s.textured);
    CHECK_EQ(s.rgb[0][0], 240); CHECK_EQ(s.rgb[1][1], 120); CHECK_EQ(s.rgb[2][2], 60);
    // Moved partly off the screen it keeps its shape.
    CHECK(resolve(t, -40, 50, 64, 48, 240, 120, 60, s));
    CHECK_EQ(s.x[0], -8); CHECK_EQ(s.x[1], 24); CHECK_EQ(s.x[2], -40);
    // Twice the size, twice the triangle.
    CHECK(resolve(t, 100, 50, 128, 96, 240, 120, 60, s));
    CHECK_EQ(s.x[0], 164); CHECK_EQ(s.x[1], 228); CHECK_EQ(s.y[1], 146);
}

TEST(point_colours_make_it_gouraud) {
    UITriangleData t = filling();
    t.colors[1][2] = 64;
    t.flags = UITRIANGLE_TEXTURED;
    Shape s;
    CHECK(resolve(t, 0, 0, 16, 16, 128, 128, 128, s));
    CHECK(s.gouraud);
    CHECK(s.textured);
    CHECK_EQ(s.rgb[0][2], 128);
    CHECK_EQ(s.rgb[1][2], 64);
    CHECK_EQ(s.rgb[2][2], 128);
    // Equal once multiplied and clamped: flat.
    t.colors[1][2] = 128;
    t.colors[0][0] = 255, t.colors[1][0] = 254, t.colors[2][0] = 200;
    CHECK(resolve(t, 0, 0, 16, 16, 255, 128, 128, s));
    CHECK(!s.gouraud);
}

TEST(points_past_the_gpu_range_are_not_drawn) {
    const UITriangleData t = filling();
    Shape s;
    CHECK(resolve(t, -1024, 0, 64, 48, 1, 2, 3, s));
    CHECK(!resolve(t, -1025, 0, 64, 48, 1, 2, 3, s));
    CHECK(resolve(t, 1023 - 64, 0, 64, 48, 1, 2, 3, s));
    CHECK(!resolve(t, 1024 - 64, 0, 64, 48, 1, 2, 3, s));
    CHECK(!resolve(t, 0, -1025, 64, 48, 1, 2, 3, s));
    CHECK(!resolve(t, 0, 1000, 64, 48, 1, 2, 3, s));
}

int main() { return psxsplash::test::runAll(); }
