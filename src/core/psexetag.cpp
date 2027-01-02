// The engine's program tag: nugget copies the .psexe.tag section into the
// PS-X EXE header at 0x7A0 (96 bytes available), so a tool can tell an engine
// build from any other executable, and which one, by reading the header. All
// values come from the same defines the build uses.
//
// Layout, little-endian, offsets from the start of the tag:
//    0  char[8]  id            "PSXSPLSH"
//    8  u16      tag version   1
//   10  u8       loader kind   0 PCdrv, 1 CD-ROM, 2 archive (the only loader
//                              there is; it reads the drive or PCdrv at boot)
//   11  u8       reserved      0
//   12  u32      feature bits  see below
//   16  u16      oldest splashpack version this engine reads
//   18  u16      newest splashpack version this engine reads
//   20  u32      OT_SIZE       ordering table entries
//   24  u32      BUMP_SIZE     bump allocator bytes
//   28  u32      bytes below the heap's start that go to the heap once the
//                boot logo has played, 0 in a build without it
//   32  u32[16]  what a game can get for its heap when it doesn't use a feature:
//                the feature's bit number << 24 | bytes. 0 after the last
// That fills the 96 bytes.
//
// Feature bits: 0..16 are the PSXSPLASH_FEATURE_* subsystems in the order of
// ALL_FEATURES in the Makefile (bootlogo net ui sprites skin cutscene lights
// streaming memcard nav agents collision shadows backgrounds shine particles
// movie). 17 memoverlay, 18 fpsoverlay, 19 roomdebug, 20 profiler,
// 21 sio1echo, 22 nettest, 23 stream selftest, 24 stream log, 25 loads Lua
// bytecode with numbers that have a point (always set), 26 music, 27 terrain,
// 28 frees what a splashpack says the game doesn't use (always set).

#include <stdint.h>

#include "../features.hh"
#include "../render/renderer.hh"
#include "../scene/splashpackversion.hh"

namespace {

constexpr uint32_t bit(bool on, unsigned n) { return on ? (1u << n) : 0u; }

constexpr uint32_t kFeatures =
    bit(PSXSPLASH_FEATURE_BOOTLOGO, 0) | bit(PSXSPLASH_FEATURE_NET, 1) | bit(PSXSPLASH_FEATURE_UI, 2) |
    bit(PSXSPLASH_FEATURE_SPRITES, 3) | bit(PSXSPLASH_FEATURE_SKIN, 4) | bit(PSXSPLASH_FEATURE_CUTSCENE, 5) |
    bit(PSXSPLASH_FEATURE_LIGHTS, 6) | bit(PSXSPLASH_FEATURE_STREAMING, 7) | bit(PSXSPLASH_FEATURE_MEMCARD, 8) |
    bit(PSXSPLASH_FEATURE_NAV, 9) | bit(PSXSPLASH_FEATURE_AGENTS, 10) | bit(PSXSPLASH_FEATURE_COLLISION, 11) |
    bit(PSXSPLASH_FEATURE_SHADOWS, 12) | bit(PSXSPLASH_FEATURE_BACKGROUNDS, 13) | bit(PSXSPLASH_FEATURE_SHINE, 14) |
    bit(PSXSPLASH_FEATURE_PARTICLES, 15) | bit(PSXSPLASH_FEATURE_MOVIE, 16) | bit(true, 25) |
    bit(PSXSPLASH_FEATURE_MUSIC, 26) | bit(PSXSPLASH_FEATURE_TERRAIN, 27) | bit(true, 28)
#ifdef PSXSPLASH_MEMOVERLAY
    | bit(true, 17)
#endif
#ifdef PSXSPLASH_FPSOVERLAY
    | bit(true, 18)
#endif
#ifdef PSXSPLASH_ROOM_DEBUG
    | bit(true, 19)
#endif
#ifdef PSXSPLASH_PROFILER
    | bit(true, 20)
#endif
#ifdef PSXSPLASH_SIO1_ECHO
    | bit(true, 21)
#endif
#ifdef PSXSPLASH_NETTEST
    | bit(true, 22)
#endif
#ifdef PSXSPLASH_STREAM_SELFTEST
    | bit(true, 23)
#endif
#ifdef PSXSPLASH_STREAM_LOG
    | bit(true, 24)
#endif
    ;

struct [[gnu::packed]] EngineTag {
    char id[8];
    uint16_t tagVersion;
    uint8_t loaderKind;
    uint8_t reserved;
    uint32_t features;
    uint16_t splashpackOldest;
    uint16_t splashpackNewest;
    uint32_t otSize;
    uint32_t bumpSize;
    // Addresses of linker symbols, which are the numbers.
    const char* givenBack;
    const char* unusedSizes[16];
};
static_assert(sizeof(EngineTag) == 96, "EngineTag layout");
static_assert(sizeof(EngineTag) <= 96, "the PS-X EXE header holds a 96-byte tag");

}  // namespace

extern "C" {
// reclaim.ld
extern const char __boot_logo_size;
extern const char __unused_net_tag, __unused_movie_tag, __unused_agents_tag, __unused_memcard_tag, __unused_music_tag;
extern const char __unused_cutscene_tag, __unused_skin_tag, __unused_sprites_tag, __unused_particles_tag;
extern const char __unused_terrain_tag, __unused_shadows_tag;
// Nothing references it; `used` keeps it through compilation and the linker
// script KEEPs the section.
[[gnu::section(".psexe.tag"), gnu::used]] const EngineTag g_psxsplashTag = {
    {'P', 'S', 'X', 'S', 'P', 'L', 'S', 'H'}, 1, 2, 0, kFeatures,
    psxsplash::kSplashpackOldestVersion, psxsplash::kSplashpackNewestVersion,
    OT_SIZE, BUMP_SIZE,
#if PSXSPLASH_FEATURE_BOOTLOGO
    &__boot_logo_size,
#else
    nullptr,
#endif
    {&__unused_net_tag, &__unused_movie_tag, &__unused_agents_tag, &__unused_memcard_tag, &__unused_music_tag,
     &__unused_cutscene_tag, &__unused_skin_tag, &__unused_sprites_tag, &__unused_particles_tag, &__unused_terrain_tag,
     &__unused_shadows_tag},
};
}
