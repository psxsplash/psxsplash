#pragma once

// The splashpack's tables as they lie in the file, read by splashpack.cpp.

#include <stdint.h>

#include "splashpack.hh"
#include "splashpackversion.hh"

namespace psxsplash {

// SPLASHPACKFileHeader::renderFlags. The byte was padding the editor wrote 0,
// so older packs carry 0 in every bit: no edge fade, no reverb.
constexpr uint8_t kRenderFlagEdgeFade = 1 << 0;
constexpr uint8_t kRenderFlagReverbShift = 1;     // scene default reverb preset (reverb.hh), 0 = off
constexpr uint8_t kRenderFlagReverbMask = 0x1E;   // bits 1-4
constexpr uint8_t kRenderFlagCdReverb = 1 << 7;   // CD music feeds the reverb (SPU ATTR bit 2)

struct SPLASHPACKFileHeader {
    char magic[2];
    uint16_t version;
    uint16_t luaFileCount;
    uint16_t gameObjectCount;
    uint16_t textureAtlasCount;
    uint16_t clutCount;
    uint16_t colliderCount;
    uint16_t interactableCount;
    psyqo::GTE::PackedVec3 playerStartPos;
    psyqo::GTE::PackedVec3 playerStartRot;
    psyqo::FixedPoint<12, uint16_t> playerHeight;
    uint16_t sceneLuaFileIndex;
    uint16_t bvhNodeCount;
    uint16_t bvhTriangleRefCount;
    uint8_t sceneType;
    // What moveSpeed (low 4 bits) and sprintSpeed (high 4) were rounded by, in
    // sixteenths (movemath::speed16). Was the high byte of sceneType, always 0.
    uint8_t speed16;
    uint16_t triggerBoxCount;
    uint16_t worldCollisionMeshCount;
    // The scene's starting projection H (Camera.SetH), authored for 240 lines,
    // 0 = the engine default. Was worldCollisionTriCount, which every exporter
    // wrote 0 and no engine read. Taken only when worldCollisionMeshCount is 0.
    uint16_t projectionH;
    uint16_t navRegionCount;
    uint16_t navPortalCount;
    uint16_t moveSpeed;
    uint16_t sprintSpeed;
    uint16_t jumpVelocity;
    uint16_t gravity;
    uint16_t playerRadius;
    // CLUT attribute words (y << 6 | x / 16) of the fog mask palettes for 4bpp
    // and 8bpp cutout textures, or 0 when the pack has none (these were pad
    // fields, so older packs read as none).
    uint16_t fogMaskClut4;
    uint32_t nameTableOffset;
    uint16_t audioClipCount;
    uint16_t fogMaskClut8;
    uint32_t audioTableOffset;
    uint8_t fogEnabled;
    uint8_t fogR, fogG, fogB;
    uint8_t fogDensity;
    // kRenderFlag* above: bit 0 edge fade (Renderer FogConfig::edgeFade),
    // bits 1-4 scene default reverb preset, bit 7 CD music reverb. Was padding
    // the editor wrote 0, so older packs read as off.
    uint8_t renderFlags;
    uint16_t roomCount;
    uint16_t portalCount;
    uint16_t roomTriRefCount;
    uint16_t cutsceneCount;
    uint16_t roomCellCount;
    uint32_t cutsceneTableOffset;
    uint16_t uiCanvasCount;
    uint8_t  uiFontCount;
    uint8_t  videoMode;      // screenmode.hh; 0 (320x240) in packs older than the field
    uint32_t uiTableOffset;
    // The features no scene and no script of the game needs (usedfeatures.hh). Was
    // pixelDataOffset, which every exporter wrote 0.
    uint32_t unusedFeatures;
    uint16_t animationCount;
    uint16_t roomPortalRefCount;
    uint32_t animationTableOffset;
    uint16_t skinnedMeshCount;
    uint16_t agentCount;
    uint32_t skinTableOffset;
    // --- v21 additions (appended; existing fields above are unchanged) ---
    uint32_t memcardTableOffset;  // offset to SPLASHPACKMemcard, or 0 if none
    uint32_t streamTableOffset;   // offset to SPLASHPACKStreamTable, or 0 if the world is not streamed
    // --- v22 additions (appended; existing fields above are unchanged) ---
    uint32_t spriteTableOffset;   // offset to the sheet+anim tables, or 0 if none
    uint16_t spriteSheetCount;
    uint16_t spriteAnimCount;
    // Authored network scene id (FNV-1a32 of the exporter's SceneNetworkId).
    // 0 means "not authored": the runtime falls back to the derived hash, which
    // is what keeps pre-v22 packs on the network.
    uint32_t sceneHash;
    // --- v23 ---
    // Offset to the tilemap header (SPLASHPACKTilemap), or 0 if none. This is the
    // word that was reservedV22: the header does not grow, and a v22 pack left it
    // 0, so it reads as "no tilemap" without any version-size special case.
    uint32_t tilemapTableOffset;
    // --- v24 (appended; the header grows from 144 to 148) ---
    // Offset to the point light table, or 0 if none.
    uint32_t lightTableOffset;
    // --- v25 (appended; the header grows from 148 to 156) ---
    // Ordering table buckets and bump allocator bytes, 0 for the engine
    // default. Every scene of a game carries the same values.
    uint32_t orderingTableSize;
    uint32_t bumpAllocatorSize;
    // --- v28 (appended; the header grows from 156 to 160) ---
    // Offset to the shadow table, or 0 if none. SplashEdit writes v27 for a
    // scene without shadows, so this word only exists when it is used.
    uint32_t shadowTableOffset;
    // --- v29 (appended; the header grows from 160 to 164) ---
    // Offset to the baked background table (BackgroundTableHeader), or 0 if none.
    uint32_t backgroundTableOffset;
    // --- v30 (appended; the header grows from 164 to 168) ---
    // Offset to the shine table (shinemath.hh), or 0 if none.
    uint32_t shineTableOffset;
    // --- v32 (appended; the header grows from 168 to 172) ---
    // Offset to the particle emitter table, or 0 if none.
    uint32_t particleTableOffset;
    // --- v33 (appended; the header grows from 172 to 176) ---
    // Player controls; 0 in each means the engine default.
    uint16_t turnSpeed;       // fp12 pi-units per 30fps frame at full stick
    uint8_t sprintMode;       // playeractions::SprintMode
    uint8_t stickThreshold;   // stick deflection (1..127) that presses a direction
    // --- v35 (appended; the header grows from 176 to 180) ---
    // Offset to the spawn pool table (spawnpool.hh), or 0 if none.
    uint32_t spawnPoolTableOffset;
    // --- v36 (appended; the header grows from 180 to 184) ---
    // Offset to the terrain table (terrain.hh), or 0 if none.
    uint32_t terrainTableOffset;
    // --- v38 (appended; the header grows from 184 to 188) ---
    // Offset to the table of levels of detail (lodmath.hh), or 0 if none.
    uint32_t lodTableOffset;
    // --- v39 (appended; the header grows from 188 to 192) ---
    // Offset to the sounds the scene starts with (startsound.hh), or 0 if none.
    uint32_t startSoundTableOffset;
    // --- v40 (appended; the header grows from 192 to 196) ---
    // Offset to the platforms that move (movingplatform.hh), or 0 if none.
    uint32_t movingPlatformTableOffset;
};
static_assert(sizeof(SPLASHPACKFileHeader) == splashpackHeaderSize(kSplashpackNewestVersion),
              "SPLASHPACKFileHeader must be the newest version's header size");
// Historical sizes and splashpackHeaderSize(): splashpackversion.hh.

// Memory card save configuration (v21+). Fixed-size so the binary layout is
// trivial to match exactly on both the C# writer and the C++ reader. Region
// and product code build the Sony filename; the title is shown by the BIOS;
// the CLUT + icon frames are the BIOS save icon.
struct SPLASHPACKMemcard {
    char region[2];               // 0x00 e.g. "BA"/"BE"/"BI"
    char product[10];             // 0x02 e.g. "SLUS-00000"
    char title[32];               // 0x0C ASCII, zero-padded
    uint8_t iconFrameCount;       // 0x2C 1..3
    uint8_t mcPad0;               // 0x2D
    uint16_t mcPad1;              // 0x2E alignment
    uint16_t clut[16];            // 0x30 16-colour palette, BGR555
    uint8_t iconPixels[3][128];   // 0x50 up to 3 frames of 16x16 4bpp
};
static_assert(sizeof(SPLASHPACKMemcard) == 464, "SPLASHPACKMemcard must be 464 bytes");

struct SPLASHPACKTextureAtlas {
    uint32_t polygonsOffset;
    uint16_t width, height;
    uint16_t x, y;
};

}  // namespace psxsplash
