#pragma once

#include <stdint.h>

// Splashpack header sizes per format version, free of psyqo so that
// tests/host/test_shadow.cpp can check the mapping natively. splashpack.cpp
// static_asserts its header struct against the newest size.

namespace psxsplash {

// The header has only ever grown by appending, so an older pack is parsed by
// starting the cursor at the size it had back then.
static constexpr uint32_t kSplashpackHeaderSizeV20 = 120;
static constexpr uint32_t kSplashpackHeaderSizeV21 = 128;
static constexpr uint32_t kSplashpackHeaderSizeV22 = 144;
static constexpr uint32_t kSplashpackHeaderSizeV24 = 148;
static constexpr uint32_t kSplashpackHeaderSizeV25 = 156;  // v25..v27
static constexpr uint32_t kSplashpackHeaderSizeV28 = 160;  // + shadowTableOffset
static constexpr uint32_t kSplashpackHeaderSizeV29 = 164;  // + backgroundTableOffset
static constexpr uint32_t kSplashpackHeaderSizeV30 = 168;  // + shineTableOffset, v30..v31
static constexpr uint32_t kSplashpackHeaderSizeV32 = 172;  // + particleTableOffset
static constexpr uint32_t kSplashpackHeaderSizeV33 = 176;  // + turnSpeed, sprintMode, stickThreshold, v33..v34
static constexpr uint32_t kSplashpackHeaderSizeV35 = 180;  // + spawnPoolTableOffset
static constexpr uint32_t kSplashpackHeaderSizeV36 = 184;  // + terrainTableOffset, v36..v37
static constexpr uint32_t kSplashpackHeaderSizeV38 = 188;  // + lodTableOffset
static constexpr uint32_t kSplashpackHeaderSizeV39 = 192;  // + startSoundTableOffset
static constexpr uint32_t kSplashpackHeaderSizeV40 = 196;  // + movingPlatformTableOffset

// The oldest and newest formats this engine reads. A newer pack has fields
// this engine does not know where to find, so it is refused rather than
// parsed as if it were the newest one. Bump the newest with the format.
// v31 changes no layout: a skin may carry more than 16 clips (up to
// SKINMESH_MAX_CLIPS). Nor does v34: a triangle may carry BLEND_FLAG and a
// blend mode (mesh.hh), which an older engine would draw opaque. Nor does v37:
// a mesh may be a CompactMesh (compactmesh.hh).
static constexpr uint16_t kSplashpackOldestVersion = 20;
#define PSXSPLASH_SPLASHPACK_NEWEST 40
static constexpr uint16_t kSplashpackNewestVersion = PSXSPLASH_SPLASHPACK_NEWEST;

constexpr bool splashpackVersionSupported(uint16_t version) {
    return version >= kSplashpackOldestVersion && version <= kSplashpackNewestVersion;
}

constexpr uint32_t splashpackHeaderSize(uint16_t version) {
    if (version >= 40) return kSplashpackHeaderSizeV40;
    if (version >= 39) return kSplashpackHeaderSizeV39;
    if (version >= 38) return kSplashpackHeaderSizeV38;
    if (version >= 36) return kSplashpackHeaderSizeV36;
    if (version >= 35) return kSplashpackHeaderSizeV35;
    if (version >= 33) return kSplashpackHeaderSizeV33;
    if (version >= 32) return kSplashpackHeaderSizeV32;
    if (version >= 30) return kSplashpackHeaderSizeV30;
    if (version >= 29) return kSplashpackHeaderSizeV29;
    if (version >= 28) return kSplashpackHeaderSizeV28;
    if (version >= 25) return kSplashpackHeaderSizeV25;
    if (version >= 24) return kSplashpackHeaderSizeV24;
    if (version >= 22) return kSplashpackHeaderSizeV22;
    if (version >= 21) return kSplashpackHeaderSizeV21;
    return kSplashpackHeaderSizeV20;
}

}  // namespace psxsplash
