#pragma once

#include <stdint.h>

// Named sample banks: the .SPB file a bank lives in, the preload list a scene's
// .SPU carries after its clips, clip handles, and where a bank goes in sound
// RAM. No psyqo here, so tests/host/test_soundbank.cpp compiles it natively;
// AudioManager does the uploads and SceneManager the disc reads.
//
// .SPB, one bank, read from BANKS/<NAME>.SPB (the name upper-cased, bankName):
//   'S' 'B' version(u8 = 1) 0(u8) clipCount(u16) 0(u16)
//   clipCount x { nameLen(u8) name[nameLen] }, then 0-3 bytes to align 4
//   clipCount x { sizeBytes(u32) sampleRate(u16) loop(u8) flags(u8) ADPCM, align 4 }
// The clip records are the .SPU's; flags bit 0 is the reverb send, and the
// reservation bits the .SPU uses are ignored (the scene's .SPU sets that).
//
// Preload list, optional, after the last clip record of a scene's .SPU:
//   'B' 'K' count(u8) reserve(u8), then count x { nameLen(u8) name[nameLen] }
// reserve is the largest reverb preset the scene uses, as in its clips' flags:
// it keeps the work area free of banks in a scene with no clips of its own.
// An engine that predates banks stops reading after the clips and never sees it.

namespace psxsplash::soundbank {

constexpr int kNameMax = 15;  // bank and clip names, bytes
constexpr int kMaxBanks = 8;  // loaded at once
constexpr uint8_t kVersion = 1;

// A clip handle is its slot in AudioManager's table and the generation the slot
// had when the clip was loaded into it. Scene clips are generation 0, so a scene
// clip's handle is its index, as before banks. A handle kept past an unload
// names a slot whose generation moved on, and is refused.
inline int handle(int slot, uint16_t generation) { return slot | (int(generation) << 8); }
inline int handleSlot(int h) { return h & 0xFF; }
inline uint16_t handleGeneration(int h) { return uint16_t((h >> 8) & 0xFFFF); }
// Bank generations run 1-65535 and skip 0, which is the scene's.
inline uint16_t nextGeneration(uint16_t g) { return g == 65535 ? 1 : uint16_t(g + 1); }

// Letters, digits, '_' and '-', 1 to kNameMax of them: the name is part of a
// file name on the disc, and '/' separates a bank from a clip in Audio.Play.
inline bool validName(const char* s) {
    if (!s) return false;
    int n = 0;
    for (; s[n]; n++) {
        char c = s[n];
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (!ok || n >= kNameMax) return false;
    }
    return n > 0;
}

// A bank's name as it is kept and filed: validName, letters upper-cased, so
// "forest" and "FOREST" are one bank, BANKS/FOREST.SPB (the archive's keys are
// case-sensitive). out holds kNameMax + 1. False for an invalid name.
inline bool bankName(const char* s, char* out) {
    if (!validName(s)) return false;
    int n = 0;
    for (; s[n]; n++) out[n] = (s[n] >= 'a' && s[n] <= 'z') ? char(s[n] - 'a' + 'A') : s[n];
    out[n] = 0;
    return true;
}

inline bool nameEquals(const char* a, const uint8_t* b, uint8_t bLen) {
    for (int i = 0; i < bLen; i++)
        if (a[i] != char(b[i])) return false;
    return a[bLen] == 0;
}

inline uint16_t le16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
inline uint32_t le32(const uint8_t* p) { return uint32_t(p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24)); }

// Offset rounded up to 4, the alignment of every clip record.
inline uint32_t align4(uint32_t o) { return (o + 3) & ~3u; }

// The ADPCM AudioManager uploads: a VAG header, if the data carries one, is
// skipped; the length is padded to whole 16-byte blocks in sound RAM.
inline uint32_t adpcmOffset(const uint8_t* data, uint32_t size) {
    return (size >= 48 && data[0] == 'V' && data[1] == 'A' && data[2] == 'G' && data[3] == 'p') ? 48 : 0;
}
inline uint32_t spuBytes(const uint8_t* data, uint32_t size) {
    uint32_t body = size - adpcmOffset(data, size);
    return (body + 15) & ~15u;
}

struct Clip {
    const uint8_t* name;  // not terminated
    uint8_t nameLen;
    const uint8_t* data;
    uint32_t size;
    uint16_t sampleRate;
    bool loop;
    uint8_t flags;
};

// A .SPB checked end to end before anything is uploaded: every name valid and
// every record inside the file. spuTotal is the sound RAM the bank takes,
// namesTotal what its names need with a terminator each.
struct Bank {
    const uint8_t* file = nullptr;
    uint32_t size = 0;
    uint16_t clipCount = 0;
    uint32_t recordsAt = 0;
    uint32_t spuTotal = 0;
    uint32_t namesTotal = 0;

    bool parse(const uint8_t* f, uint32_t n) {
        file = f;
        size = n;
        if (!f || n < 8 || f[0] != 'S' || f[1] != 'B' || f[2] != kVersion) return false;
        clipCount = le16(f + 4);
        if (clipCount == 0) return false;
        uint32_t o = 8;
        namesTotal = 0;
        for (uint16_t i = 0; i < clipCount; i++) {
            if (o >= n) return false;
            uint8_t len = f[o++];
            if (len == 0 || len > kNameMax || o + len > n) return false;
            for (uint8_t k = 0; k < len; k++) {
                char c = char(f[o + k]);
                bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
                if (!ok) return false;
            }
            o += len;
            namesTotal += len + 1u;
        }
        recordsAt = align4(o);
        o = recordsAt;
        spuTotal = 0;
        for (uint16_t i = 0; i < clipCount; i++) {
            if (o + 8 > n) return false;
            uint32_t sz = le32(f + o);
            if (sz == 0 || sz > n - o - 8 || spuBytes(f + o + 8, sz) == 0) return false;
            spuTotal += spuBytes(f + o + 8, sz);
            o = align4(o + 8 + sz);
        }
        return true;
    }

    // Clip i, names and records walked in step; call with i = 0, 1, ... in order.
    struct Cursor {
        uint32_t nameAt = 8;
        uint32_t recordAt = 0;
    };
    Cursor begin() const { return Cursor{8, recordsAt}; }
    Clip next(Cursor& c) const {
        Clip clip;
        clip.nameLen = file[c.nameAt];
        clip.name = file + c.nameAt + 1;
        c.nameAt += 1u + clip.nameLen;
        const uint8_t* r = file + c.recordAt;
        clip.size = le32(r);
        clip.sampleRate = le16(r + 4);
        clip.loop = r[6] != 0;
        clip.flags = r[7];
        clip.data = r + 8;
        c.recordAt = align4(c.recordAt + 8 + clip.size);
        return clip;
    }
};

// The preload list after a scene .SPU's clips, or count 0 when there is none.
// Returns false only for a list that is there and broken.
struct Preloads {
    const uint8_t* file = nullptr;
    uint32_t at = 0;
    uint8_t count = 0;
    uint8_t reserve = 0;

    // `afterClips` is the offset just past the last clip record (aligned 4).
    bool parse(const uint8_t* f, uint32_t n, uint32_t afterClips) {
        file = f;
        count = 0;
        reserve = 0;
        if (afterClips + 4 > n || f[afterClips] != 'B' || f[afterClips + 1] != 'K') return true;
        uint8_t c = f[afterClips + 2];
        uint32_t o = afterClips + 4;
        for (uint8_t i = 0; i < c; i++) {
            if (o >= n) return false;
            uint8_t len = f[o];
            if (len == 0 || len > kNameMax || o + 1 + len > n) return false;
            o += 1u + len;
        }
        at = afterClips + 4;
        count = c;
        reserve = f[afterClips + 3];
        return true;
    }
    // Copies the name at offset o (start at `at`) into out[kNameMax + 1] and
    // moves o to the next one.
    void next(uint32_t& o, char* out) const {
        uint8_t len = file[o];
        for (uint8_t k = 0; k < len; k++) out[k] = char(file[o + 1 + k]);
        out[len] = 0;
        o += 1u + len;
    }
};

// Offset just past the clip records of a scene .SPU ('S' 'A' clipCount, then
// the records), or 0 when one runs past the end of the file.
inline uint32_t sceneClipsEnd(const uint8_t* f, uint32_t n) {
    if (n < 4) return 0;
    uint16_t count = le16(f + 2);
    uint32_t o = 4;
    for (uint16_t i = 0; i < count; i++) {
        if (o + 8 > n) return 0;
        uint32_t sz = le32(f + o);
        if (sz > n - o - 8) return 0;
        o = align4(o + 8 + sz);
    }
    return o;
}

struct Span {
    uint32_t addr;
    uint32_t bytes;
};

// The lowest 16-byte aligned address in [base, limit) where `bytes` fits
// between the spans already in use (in any order), or 0 when it does not fit
// anywhere. 0 is never a valid answer: base is above the SPU's own area.
inline uint32_t firstFit(const Span* used, int count, uint32_t bytes, uint32_t base, uint32_t limit) {
    uint32_t at = (base + 15) & ~15u;
    for (;;) {
        if (at + bytes > limit || at + bytes < at) return 0;
        // The span that overlaps [at, at + bytes) and starts lowest, if any.
        const Span* hit = nullptr;
        for (int i = 0; i < count; i++) {
            const Span& s = used[i];
            if (s.bytes == 0) continue;
            if (s.addr < at + bytes && at < s.addr + s.bytes && (!hit || s.addr < hit->addr)) hit = &s;
        }
        if (!hit) return at;
        at = (hit->addr + hit->bytes + 15) & ~15u;
    }
}

}  // namespace psxsplash::soundbank
