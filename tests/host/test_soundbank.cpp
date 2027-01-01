// Host tests for named sample banks (src/audio/soundbank.hh): the .SPB and preload
// list readers, clip handles, and where a bank goes in sound RAM.

#include "audio/soundbank.hh"

#include <vector>

#include "testing.hh"

using namespace psxsplash::soundbank;

namespace {

struct Writer {
    std::vector<uint8_t> b;
    void u8(uint8_t v) { b.push_back(v); }
    void u16(uint16_t v) { u8(v & 0xFF); u8(v >> 8); }
    void u32(uint32_t v) { u16(v & 0xFFFF); u16(v >> 16); }
    void str(const char* s) { u8(uint8_t(strlen(s))); for (; *s; s++) u8(uint8_t(*s)); }
    void align() { while (b.size() & 3) u8(0); }
    void clip(uint32_t size, uint16_t rate, bool loop, uint8_t flags) {
        u32(size); u16(rate); u8(loop); u8(flags);
        for (uint32_t i = 0; i < size; i++) u8(uint8_t(i));
        align();
    }
};

std::vector<uint8_t> bank(std::initializer_list<const char*> names, std::initializer_list<uint32_t> sizes) {
    Writer w;
    w.u8('S'); w.u8('B'); w.u8(kVersion); w.u8(0);
    w.u16(uint16_t(names.size())); w.u16(0);
    for (const char* n : names) w.str(n);
    w.align();
    int i = 0;
    for (uint32_t s : sizes) w.clip(s, uint16_t(11025 * (i + 1)), i == 1, i == 0 ? 1 : 0), i++;
    return w.b;
}

}  // namespace

TEST(bank_reads_names_and_records_in_step) {
    auto f = bank({"door", "step_2", "Wind-L"}, {32, 20, 64});
    Bank b;
    CHECK(b.parse(f.data(), uint32_t(f.size())));
    CHECK_EQ(b.clipCount, 3);
    CHECK_EQ(b.spuTotal, 32u + 32u + 64u);  // 20 bytes take two 16-byte blocks
    CHECK_EQ(b.namesTotal, 5u + 7u + 7u);
    Bank::Cursor c = b.begin();
    Clip a = b.next(c);
    CHECK(nameEquals("door", a.name, a.nameLen));
    CHECK_EQ(a.size, 32u);
    CHECK_EQ(a.sampleRate, 11025);
    CHECK(!a.loop);
    CHECK_EQ(a.flags, 1);
    CHECK_EQ(a.data[5], 5);
    Clip s = b.next(c);
    CHECK(nameEquals("step_2", s.name, s.nameLen));
    CHECK(s.loop);
    CHECK_EQ(s.size, 20u);
    Clip w = b.next(c);
    CHECK(nameEquals("Wind-L", w.name, w.nameLen));
    CHECK_EQ(w.data[63], 63);
    CHECK_EQ(c.recordAt, uint32_t(f.size()));
}

TEST(bank_refuses_what_it_cannot_read) {
    auto good = bank({"a"}, {16});
    Bank b;
    CHECK(b.parse(good.data(), uint32_t(good.size())));
    // Truncated anywhere: refused, never read past the end.
    for (size_t n = 0; n < good.size(); n++) CHECK(!b.parse(good.data(), uint32_t(n)));
    auto v = good; v[2] = 2;  // a version this engine does not read
    CHECK(!b.parse(v.data(), uint32_t(v.size())));
    auto m = good; m[1] = 'A';  // a scene .SPU is not a bank
    CHECK(!b.parse(m.data(), uint32_t(m.size())));
    auto slash = bank({"a/b"}, {16});  // '/' separates bank from clip
    CHECK(!b.parse(slash.data(), uint32_t(slash.size())));
    auto empty = bank({}, {});
    CHECK(!b.parse(empty.data(), uint32_t(empty.size())));
    auto zero = bank({"a"}, {0});
    CHECK(!b.parse(zero.data(), uint32_t(zero.size())));
    // A clip that is a VAG header and nothing else has no samples to play.
    auto header = bank({"a"}, {48});
    uint8_t* data = header.data() + header.size() - 48;
    CHECK(b.parse(header.data(), uint32_t(header.size())));
    data[0] = 'V'; data[1] = 'A'; data[2] = 'G'; data[3] = 'p';
    CHECK(!b.parse(header.data(), uint32_t(header.size())));
}

TEST(vag_header_is_not_uploaded) {
    uint8_t vag[64] = {'V', 'A', 'G', 'p'};
    CHECK_EQ(adpcmOffset(vag, 64), 48u);
    CHECK_EQ(spuBytes(vag, 64), 16u);
    uint8_t raw[64] = {};
    CHECK_EQ(adpcmOffset(raw, 64), 0u);
    CHECK_EQ(spuBytes(raw, 40), 48u);
}

TEST(names) {
    CHECK(validName("forest"));
    CHECK(validName("BOSS_2-intro"));
    CHECK(validName("123456789012345"));
    CHECK(!validName("1234567890123456"));
    CHECK(!validName(""));
    CHECK(!validName(nullptr));
    CHECK(!validName("a/b"));
    CHECK(!validName("a.b"));
    CHECK(!validName("a b"));
    char key[kNameMax + 1];
    CHECK(bankName("Forest_2-b", key));
    CHECK(strcmp(key, "FOREST_2-B") == 0);
    CHECK(!bankName("a/b", key));
}

TEST(handles_keep_scene_indices_and_refuse_stale_ones) {
    for (int i = 0; i < 128; i++) CHECK_EQ(handle(i, 0), i);  // a scene clip's handle is its index
    int h = handle(7, 3);
    CHECK_EQ(handleSlot(h), 7);
    CHECK_EQ(handleGeneration(h), 3);
    CHECK_EQ(handleGeneration(handle(127, 65535)), 65535);
    CHECK(h != handle(7, nextGeneration(3)));
    CHECK_EQ(nextGeneration(65535), 1);  // bank generations never wrap onto the scene's 0
    CHECK_EQ(nextGeneration(0), 1);
}

TEST(preload_list_after_the_scene_clips) {
    Writer w;
    w.u8('S'); w.u8('A'); w.u16(2);
    w.clip(32, 22050, false, 0);
    w.clip(16, 22050, true, 0);
    uint32_t clipsEnd = uint32_t(w.b.size());
    CHECK_EQ(sceneClipsEnd(w.b.data(), uint32_t(w.b.size())), clipsEnd);

    // An old .SPU: nothing after the clips, nothing to preload.
    Preloads p;
    CHECK(p.parse(w.b.data(), uint32_t(w.b.size()), clipsEnd));
    CHECK_EQ(p.count, 0);

    w.u8('B'); w.u8('K'); w.u8(2); w.u8(7);
    w.str("music");
    w.str("forest");
    CHECK(p.parse(w.b.data(), uint32_t(w.b.size()), clipsEnd));
    CHECK_EQ(p.count, 2);
    CHECK_EQ(p.reserve, 7);
    char name[kNameMax + 1];
    uint32_t at = p.at;
    p.next(at, name);
    CHECK(strcmp(name, "music") == 0);
    p.next(at, name);
    CHECK(strcmp(name, "forest") == 0);
    CHECK_EQ(at, uint32_t(w.b.size()));

    // A list cut short is broken, not empty.
    CHECK(!p.parse(w.b.data(), uint32_t(w.b.size()) - 1, clipsEnd));
    // A clip running past the end of the file.
    CHECK_EQ(sceneClipsEnd(w.b.data(), 40), 0u);
}

TEST(first_fit_between_banks) {
    const uint32_t base = 0x2000, limit = 0x80000;
    CHECK_EQ(firstFit(nullptr, 0, 0x100, base, limit), base);
    CHECK_EQ(firstFit(nullptr, 0, 0x100, 0x2004, limit), 0x2010u);  // 16-byte blocks
    Span used[3] = {{0x2000, 0x1000}, {0x5000, 0x1000}, {0x3000, 0x800}};
    // Gaps: 0x3800-0x5000 (0x1800) and 0x6000 up. Spans in any order.
    CHECK_EQ(firstFit(used, 3, 0x1800, base, limit), 0x3800u);
    CHECK_EQ(firstFit(used, 3, 0x1810, base, limit), 0x6000u);
    // Nothing fits under the limit: 0, never an address that overlaps.
    CHECK_EQ(firstFit(used, 3, 0x7A001, base, limit), 0u);
    CHECK_EQ(firstFit(used, 3, 0x7A000, base, limit), 0x6000u);
    // An unloaded bank leaves a zero span, which takes no room.
    Span freed[2] = {{0x2000, 0}, {0x2400, 0x100}};
    CHECK_EQ(firstFit(freed, 2, 0x400, base, limit), base);
    CHECK_EQ(firstFit(freed, 2, 0x401, base, limit), 0x2500u);
    // Overflow of addr + bytes is no fit.
    CHECK_EQ(firstFit(nullptr, 0, 0xFFFFFFF0u, base, 0xFFFFFFFFu), 0u);
}

int main() { return psxsplash::test::runAll(); }
