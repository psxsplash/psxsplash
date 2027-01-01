// Host tests for the Triangle canvas element's arithmetic (src/ui/uitriangle.hh)
// and the GPU words it draws with (src/ui/uitriangledraw.hh), compiled natively.

#include "ui/uitriangle.hh"
#include "ui/uitriangledraw.hh"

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

// A texture of `size` x `size` texels at u0, v0 laid over the rect, as the
// exporter writes it.
static void layOver(UITriangleData& t, int size, int u0, int v0) {
    t.flags = UITRIANGLE_TEXTURED;
    for (int i = 0; i < 3; i++)
        for (int a = 0; a < 2; a++) {
            int texel = (t.points[i][a] * size + 2048) >> 12;
            if (texel == size) texel--, t.flags |= UITRIANGLE_UV_END(i, a);
            t.uv[i][a] = (uint8_t)((a ? v0 : u0) + texel);
        }
}

// The largest texel on axis `a` over every pixel the GPU fills, one by one.
static int largestTexel(const UITriangleData& t, int w, int h, const int uv[3][2], int a) {
    long long x[3], y[3], c[3];
    for (int i = 0; i < 3; i++) x[i] = scalePoint(0, w, t.points[i][0]), y[i] = scalePoint(0, h, t.points[i][1]), c[i] = uv[i][a];
    long long area = (x[1] - x[0]) * (y[2] - y[0]) - (y[1] - y[0]) * (x[2] - x[0]);
    if (area < 0) {
        area = -area;
        long long* const v[3] = {x, y, c};
        for (long long* p : v) {
            const long long keep = p[1];
            p[1] = p[2], p[2] = keep;
        }
    }
    int largest = -1;
    if (area == 0) return largest;
    for (int py = 0; py <= h; py++)
        for (int px = 0; px <= w; px++) {
            long long sum = 0;
            bool in = true;
            for (int i = 0; i < 3; i++) {
                const int p = (i + 1) % 3, q = (i + 2) % 3;
                const long long dx = x[q] - x[p], dy = y[q] - y[p], e = dx * (py - y[p]) - dy * (px - x[p]);
                in = in && (e > 0 || (e == 0 && (dy < 0 || (dy == 0 && dx > 0))));
                sum += e * c[i];
            }
            const int texel = in ? (int)((2 * sum + area) / (2 * area)) : -1;
            if (texel > largest) largest = texel;
        }
    return largest;
}

TEST(texels_end_one_past_the_last_while_none_is_sampled) {
    UITriangleData t = filling();
    layOver(t, 32, 64, 96);
    CHECK_EQ(t.uv[1][0], 95); CHECK_EQ(t.uv[1][1], 127);
    Texels px{};
    fitTexels(t, 32, 32, px);  // 1:1
    CHECK_EQ(px.uv[0][0], 80); CHECK_EQ(px.uv[0][1], 96);
    CHECK_EQ(px.uv[1][0], 96); CHECK_EQ(px.uv[1][1], 128);
    CHECK_EQ(px.uv[2][0], 64); CHECK_EQ(px.uv[2][1], 128);
    fitTexels(t, 64, 64, px);  // resized to 2x: the last texel
    CHECK_EQ(px.uv[1][1], 127); CHECK_EQ(px.uv[2][1], 127);
    fitTexels(t, 32, 32, px);  // and back
    CHECK_EQ(px.uv[1][0], 96); CHECK_EQ(px.uv[2][1], 128);
    // Below 2x, but skewed by the points' rounding: 63 px, points at pixels.
    const int at[3][2] = {{63, 63}, {0, 63}, {63, 1}};
    for (int i = 0; i < 3; i++)
        for (int a = 0; a < 2; a++) t.points[i][a] = (int16_t)((4096 * at[i][a] + 31) / 63);
    layOver(t, 32, 0, 0);
    fitTexels(t, 63, 63, px);
    CHECK_EQ(px.uv[0][1], 31); CHECK_EQ(px.uv[1][1], 31);
    // A byte ends at 255.
    t = filling();
    layOver(t, 32, 224, 0);
    px = {};
    fitTexels(t, 32, 32, px);
    CHECK_EQ(px.uv[1][0], 255); CHECK_EQ(px.uv[1][1], 32);
}

TEST(texels_stay_inside_and_reach_the_last_one) {
    uint32_t seed = 1;
    auto random = [&](int n) { return (int)((seed = seed * 1664525u + 1013904223u) >> 8) % n; };
    int inside = 0, wrong = 0;
    for (int k = 0; k < 20000; k++) {
        UITriangleData t = filling();
        const int w = 1 + random(100), h = 1 + random(100), size = 8 << random(3);
        for (int i = 0; i < 3; i++)
            for (int a = 0; a < 2; a++) t.points[i][a] = (int16_t)(random(3) ? random(4097) : 4096 * random(2));
        layOver(t, size, 0, 0);
        if (random(2)) {  // its own texels: the points' in another order
            const uint8_t flags = t.flags;
            t.flags = UITRIANGLE_TEXTURED;
            uint8_t uv[3][2];
            memcpy(uv, t.uv, sizeof uv);
            for (int i = 0; i < 3; i++)
                for (int a = 0; a < 2; a++) {
                    t.uv[i][a] = uv[(i + 1) % 3][a];
                    if (flags & UITRIANGLE_UV_END((i + 1) % 3, a)) t.flags |= UITRIANGLE_UV_END(i, a);
                }
        }
        Texels px{};
        fitTexels(t, w, h, px);
        int picked[3][2], longer[3][2];
        for (int i = 0; i < 3; i++)
            for (int a = 0; a < 2; a++) {
                picked[i][a] = px.uv[i][a];
                longer[i][a] = t.uv[i][a] + ((t.flags & UITRIANGLE_UV_END(i, a)) != 0);
            }
        for (int a = 0; a < 2; a++) {
            const int full = largestTexel(t, w, h, longer, a), got = largestTexel(t, w, h, picked, a);
            // As far as one past the end reaches, less only the texel that is not the texture's.
            const int want = full >= size ? size - 1 : full;
            wrong += got != want;
            inside += full >= 0 && full < size;
        }
    }
    CHECK_EQ(wrong, 0);
    CHECK(inside > 1000);
}

// The words sent for `t` in a 40 x 40 rect at 10, -20, and its draw mode (0 = none).
struct Sent {
    uint32_t words[9];
    int count = 0;
};
static Sent sent(const UITriangleData& t, UIBlend blend, uint8_t r, uint8_t g, uint8_t b, uint32_t* mode) {
    Shape s;
    Texels px{};
    CHECK(resolve(t, 10, -20, 40, 40, r, g, b, s));
    fitTexels(t, 40, 40, px);
    memcpy(s.uv, px.uv, sizeof s.uv);
    *mode = needsDrawMode(s, blend) ? drawMode(s, t, blend).words[0] : 0;
    Sent out;
    sendTriangle(s, t, blend, [&](const auto& p) {
        out.count = (int)(sizeof p / 4);
        memcpy(out.words, p.words, sizeof p);
    });
    return out;
}

static UITriangleData texturedAt() {
    UITriangleData t = filling();
    t.flags = UITRIANGLE_TEXTURED;
    t.texpageX = 11, t.texpageY = 1, t.bitDepth = 1;
    t.clutX = 5, t.clutY = 300;
    const uint8_t uv[3][2] = {{1, 2}, {3, 4}, {5, 6}};
    memcpy(t.uv, uv, sizeof uv);
    return t;
}

// The points: 30, -20; 50, 20; 10, 20.
static constexpr uint32_t kA = 0xffec001e, kB = 0x00140032, kC = 0x0014000a;

TEST(packet_flat) {
    uint32_t mode;
    Sent p = sent(filling(), UIBlend::Opaque, 0x11, 0x22, 0x33, &mode);
    CHECK_EQ(p.count, 4);
    CHECK_EQ(p.words[0], 0x20332211u);
    CHECK_EQ(p.words[1], kA); CHECK_EQ(p.words[2], kB); CHECK_EQ(p.words[3], kC);
    CHECK_EQ(mode, 0u);
    p = sent(filling(), UIBlend::Subtract, 0x11, 0x22, 0x33, &mode);
    CHECK_EQ(p.words[0], 0x22332211u);
    CHECK_EQ(mode, 0xe1000040u);
}

TEST(packet_gouraud) {
    UITriangleData t = filling();
    t.colors[1][0] = 64;
    t.colors[2][2] = 0;
    uint32_t mode;
    const Sent p = sent(t, UIBlend::Opaque, 0x80, 0x40, 0x20, &mode);
    CHECK_EQ(p.count, 6);
    CHECK_EQ(p.words[0], 0x30204080u); CHECK_EQ(p.words[1], kA);
    CHECK_EQ(p.words[2], 0x00204040u); CHECK_EQ(p.words[3], kB);
    CHECK_EQ(p.words[4], 0x00004080u); CHECK_EQ(p.words[5], kC);
    CHECK_EQ(mode, 0xe1000000u);  // dithering off
}

TEST(packet_textured) {
    UITriangleData t = texturedAt();
    uint32_t mode;
    Sent p = sent(t, UIBlend::Opaque, 0x80, 0x80, 0x80, &mode);
    CHECK_EQ(p.count, 7);
    CHECK_EQ(p.words[0], 0x24808080u);
    CHECK_EQ(p.words[1], kA); CHECK_EQ(p.words[2], 0x4b050201u);  // CLUT 5, 300
    CHECK_EQ(p.words[3], kB); CHECK_EQ(p.words[4], 0x009b0403u);  // page 11, 1, 8 bit
    CHECK_EQ(p.words[5], kC); CHECK_EQ(p.words[6], 0x00000605u);
    CHECK_EQ(mode, 0xe100009bu);
    p = sent(t, UIBlend::AddQuarter, 0x80, 0x80, 0x80, &mode);
    CHECK_EQ(p.words[0], 0x26808080u);
    CHECK_EQ(p.words[4], 0x00fb0403u);
    CHECK_EQ(mode, 0xe10000fbu);
}

TEST(packet_gouraud_textured) {
    UITriangleData t = texturedAt();
    t.colors[2][1] = 255;
    t.bitDepth = 2;
    uint32_t mode;
    const Sent p = sent(t, UIBlend::Half, 0x80, 0x40, 0x20, &mode);
    CHECK_EQ(p.count, 9);
    CHECK_EQ(p.words[0], 0x36204080u); CHECK_EQ(p.words[1], kA); CHECK_EQ(p.words[2], 0x4b050201u);
    CHECK_EQ(p.words[3], 0x00204080u); CHECK_EQ(p.words[4], kB); CHECK_EQ(p.words[5], 0x011b0403u);
    CHECK_EQ(p.words[6], 0x00207f80u); CHECK_EQ(p.words[7], kC); CHECK_EQ(p.words[8], 0x00000605u);
    CHECK_EQ(mode, 0xe100011bu);
}

int main() { return psxsplash::test::runAll(); }
