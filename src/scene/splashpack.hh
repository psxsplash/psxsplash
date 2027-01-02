#pragma once

#include <EASTL/vector.h>

#include <psyqo/fixed-point.hh>

#include "../world/bvh.hh"
#include "../features.hh"
#include "../world/collision.hh"
#include "../core/gameobject.hh"
#include "../lua/lua.h"
#include "../world/navregion.hh"
#include "../audio/audiomanager.hh"
#include "interactable.hh"
#include "../world/playeractions.hh"
#include "../cutscene/cutscene.hh"
#include "../cutscene/animation.hh"
#include "../mesh/skinmesh.hh"
#include "../ui/uisystem.hh"
#include "../math/lightmath.hh"

namespace psxsplash {

/**
 * Collision data as stored in the binary file (fixed layout for serialization)
 */
struct SPLASHPACKCollider {
    // AABB bounds in fixed-point (24 bytes)
    int32_t minX, minY, minZ;
    int32_t maxX, maxY, maxZ;
    // Collision metadata (8 bytes)
    // 1 = solid to the player. 0 = a hit box (hitbox.hh): layerMask and hits are
    // its groups and the groups it hits, shape is its shape. An engine without
    // hit boxes reads a 0 as a collider that does nothing.
    uint8_t collisionType;
    uint8_t layerMask;
    uint16_t gameObjectIndex;
    uint8_t hits;
    uint8_t shape;
    uint16_t padding;
};
static_assert(sizeof(SPLASHPACKCollider) == 32, "SPLASHPACKCollider must be 32 bytes");

struct SPLASHPACKTriggerBox {
    int32_t minX, minY, minZ;
    int32_t maxX, maxY, maxZ;
    int16_t luaFileIndex;
    uint8_t reverbPreset;  // reverb.hh preset id while the player is inside, 0 = not a reverb zone (was padding)
    uint8_t shape;  // triggershape.hh, 0 = the box itself (was padding)
    // GameObject index + 1 of the entity the box moves with, 0 = fixed in the
    // world (was padding, so older packs read 0). The bounds are still written
    // in world space; the engine keeps them as an offset from where the entity
    // stands at load.
    uint16_t followObject;
    uint16_t padding2;
};
static_assert(sizeof(SPLASHPACKTriggerBox) == 32, "SPLASHPACKTriggerBox must be 32 bytes");
static_assert(offsetof(SPLASHPACKTriggerBox, reverbPreset) == 26, "reverbPreset is the low byte of the old padding word");
static_assert(offsetof(SPLASHPACKTriggerBox, followObject) == 28, "followObject is the low half of the old padding2 word");

/**
 * Agent configuration stored in the splashpack binary.  Replaces the old
 * 8-byte stub with a complete description of movement, vision, hearing,
 * patrol behaviour and per-state animation mappings.
 *
 * Binary layout (28 bytes) is immediately followed by waypointCount x 12-byte
 * Vec3 patrol waypoints stored in fixed-point 20.12 XYZ order.
 *
 * flags bits:
 *   bit 0  - start enabled
 *   bit 1  - vision enabled
 *   bit 2  - hearing enabled
 *   bit 3  - patrol enabled (loops through waypoints when idle)
 */
struct SPLASHPACKAgentV2 {
    uint16_t gameObjectIndex;   ///< Index into game-object array
    uint8_t  flags;             ///< Behaviour flags (see above)
    uint8_t  waypointCount;     ///< Number of 12-byte Vec3 waypoints that follow
    uint16_t moveSpeed;         ///< Per-frame movement speed (fp12)
    uint16_t stopDistance;      ///< Stop-distance to target (fp12)
    uint16_t visionRange;       ///< Vision range (fp12); 0 = no vision
    int16_t  visionCosAngle;    ///< Half-FOV cosine threshold (fp12, -4096..4096)
    uint16_t hearingRange;      ///< Hearing range (fp12); 0 = no hearing
    uint16_t alertTimeout;      ///< Frames before "target lost" fires after LOS break
    uint8_t  stateAnimClip[8];  ///< Skinned-mesh clip index per AgentState (0xFF = none)
    uint8_t  visionRegionDepth; ///< Max nav-region hops for LOS check (0 = same region only)
    uint8_t  moveSpeed16;       ///< What moveSpeed was rounded by, in sixteenths (movemath::speed16)
    uint8_t  reserved[2];
};
static_assert(sizeof(SPLASHPACKAgentV2) == 28, "SPLASHPACKAgentV2 must be 28 bytes");

/**
 * Point light as stored in the splashpack (v24). The light table is a uint16
 * count and a uint16 pad, then `count` of these.
 */
struct SPLASHPACKPointLight {
    int32_t x, y, z;      ///< world position, 20.12
    int32_t radius;       ///< 20.12; the light reaches zero here
    uint16_t intensity;   ///< 4.12, 4096 = 1.0
    uint8_t r, g, b;
    uint8_t flags;        ///< bit 0 = enabled at load
    uint16_t pad;
    uint32_t nameOffset;  ///< null-terminated name, or 0
};
static_assert(sizeof(SPLASHPACKPointLight) == 28, "SPLASHPACKPointLight must be 28 bytes");

// Legacy alias kept so any old code that still uses SPLASHPACKAgent compiles.
using SPLASHPACKAgent = SPLASHPACKAgentV2;

/// One per paletted texture. The words themselves are in the .vram file; clutOffset and pad
/// carry an optional palette cycling record (palettecycle.hh).
struct SPLASHPACKClut {
    uint32_t clutOffset;
    uint16_t clutPackingX;
    uint16_t clutPackingY;
    uint16_t length;
    uint16_t pad;
};
static_assert(sizeof(SPLASHPACKClut) == 12, "SPLASHPACKClut must be 12 bytes");

struct SplashpackSceneSetup {
    int sceneLuaFileIndex;
    eastl::vector<LuaFile *> luaFiles;
    eastl::vector<GameObject *> objects;
    eastl::vector<SPLASHPACKCollider *> colliders;
    eastl::vector<SPLASHPACKTriggerBox *> triggerBoxes;
    eastl::vector<SPLASHPACKAgentV2 *> agents;
    /// Packed fp12 XYZ waypoints for all agents: agent[0]'s waypoints first,
    /// then agent[1]'s, etc.  Points into splashpack data; may be nullptr.
    const int32_t* agentWaypointData = nullptr;

    // New component arrays
    eastl::vector<Interactable *> interactables;
    /// Storage for interactables read from packs older than v27, whose
    /// records are shorter than Interactable. Empty for newer packs.
    eastl::vector<Interactable> legacyInteractables;

    eastl::vector<const char *> objectNames;

    // Audio clips (v10+): ADPCM data with metadata
    struct AudioClipSetup {
        const uint8_t* adpcmData;
        uint32_t sizeBytes;
        uint16_t sampleRate;
        bool loop;
        uint16_t nearRaw;   // Audio.PlayAt's distances, 20.12; both 0 = the engine's
        uint16_t farRaw;
        const char* name;   // Points into splashpack data (null-terminated)
    };
    eastl::vector<AudioClipSetup> audioClips;

    eastl::vector<const char*> audioClipNames;

    BVHManager bvh;  // Spatial acceleration structure for culling
    NavRegionSystem navRegions;    
    /// Render buffer sizes (v25+), 0 for the engine default.
    uint32_t orderingTableSize = 0;
    uint32_t bumpAllocatorSize = 0;
    psyqo::GTE::PackedVec3 playerStartPosition;
    psyqo::GTE::PackedVec3 playerStartRotation;
    psyqo::FixedPoint<12, uint16_t> playerHeight;

    // Scene type: 0=exterior (BVH culling), 1=interior (room/portal culling)
    uint16_t sceneType = 0;
    uint16_t projectionH = 0;  // 0 = the scene does not set it

    // Fog configuration (v11+)
    bool fogEnabled = false;
    uint8_t fogR = 0, fogG = 0, fogB = 0;
    uint8_t fogDensity = 5;
    bool edgeFade = false;
    uint8_t reverbDefault = 0;  // reverb.hh preset id, 0 = off
    bool cdReverb = false;
    uint16_t fogMaskClut4 = 0, fogMaskClut8 = 0;

    const RoomData* rooms = nullptr;
    uint16_t roomCount = 0;
    const PortalData* portals = nullptr;
    uint16_t portalCount = 0;
    const TriangleRef* roomTriRefs = nullptr;
    uint16_t roomTriRefCount = 0;
    const RoomCell* roomCells = nullptr;
    uint16_t roomCellCount = 0;
    const RoomPortalRef* roomPortalRefs = nullptr;
    uint16_t roomPortalRefCount = 0;

    int32_t moveSpeed16;                             // Sixteenths of a raw unit per frame (movemath::speed16)
    int32_t sprintSpeed16;
    // v33: 0 in all three means the engine default.
    int32_t turnSpeed = 0;                           // fp12 pi-units per frame at full stick
    playeractions::SprintMode sprintMode = playeractions::SprintMode::Hold;
    uint8_t stickThreshold = 0;                      // stick deflection that presses a direction
    psyqo::FixedPoint<12, uint16_t> jumpVelocity;    // Per-second initial velocity (fp12)
    psyqo::FixedPoint<12, uint16_t> gravity;          // Per-second^2 acceleration (fp12)
    psyqo::FixedPoint<12, uint16_t> playerRadius;    // Collision radius (fp12)

#if PSXSPLASH_FEATURE_CUTSCENE
    /// MAX_CUTSCENES and MAX_ANIMATIONS entries to load into, owned by the
    /// caller like loadedSkinAnimSets below.
    Cutscene* loadedCutscenes = nullptr;
    Animation* loadedAnimations = nullptr;
#endif
    int cutsceneCount = 0;
    int animationCount = 0;

#if PSXSPLASH_FEATURE_SKIN
    /// MAX_SKINNED_MESHES sets to load into, owned by the caller (the
    /// SceneManager's own array, so no copy of them sits on the stack).
    SkinAnimSet* loadedSkinAnimSets = nullptr;
#endif
    int skinnedMeshCount = 0;

    const SPLASHPACKClut* cluts = nullptr;  ///< CLUT table (resident, in the pack)
    uint16_t clutCount = 0;

    uint16_t uiCanvasCount = 0;
    uint8_t  uiFontCount = 0;
    /// screenmode.hh VIDEO_MODE_*: 320x240 progressive or 640x480 interlaced.
    uint8_t  videoMode = 0;
    uint32_t uiTableOffset = 0;

    // --- v22 ---
    uint16_t spriteSheetCount = 0;
    uint16_t spriteAnimCount = 0;
    uint32_t spriteTableOffset = 0;
    /// Authored network scene id. 0 means "not authored" - the caller falls back
    /// to the derived hash, which is why older packs keep working.
    uint32_t sceneHash = 0;

    // --- v23 ---
    /// Offset to the tilemap header (SPLASHPACKTilemap), or 0 if the scene has no
    /// tilemap. Reuses the v22 reserved header word, so the header size is
    /// unchanged and a v22 pack (which left that word 0) reads as "no tilemap".
    uint32_t tilemapTableOffset = 0;

    // --- v24 ---
    /// Points into splashpack data; count 0 when the scene has no point lights.
    const SPLASHPACKPointLight* pointLights = nullptr;
    uint16_t pointLightCount = 0;
    /// Offset to the streamed-geometry table (SPLASHPACKStreamTable), or 0.
    uint32_t streamTableOffset = 0;

    // --- v28 ---
    /// The shadow table (shadowmath.hh: u16 count, the sun's slopes, ShadowRecords),
    /// or nullptr when the scene has no shadows.
    const uint8_t* shadowTable = nullptr;

    // --- v29 ---
    /// Offset to the baked background table (backgroundmath.hh), or 0.
    uint32_t backgroundTableOffset = 0;

    // --- v30 ---
    /// The shine table (shinemath.hh), or nullptr when nothing shines.
    const uint8_t* shineTable = nullptr;

    // --- v32 ---
    // Particle emitter table (v32+, particlemath.hh), or nullptr.
    const uint8_t* particleTable = nullptr;

    // --- v35 ---
    // Spawn pool table (v35+, spawnpool.hh), validated, or nullptr.
    const uint8_t* spawnPoolTable = nullptr;

    // --- v36 ---
    // Terrain table (v36+, terrain.hh) as an offset into the pack, 0 = none.
    uint32_t terrainTableOffset = 0;

    // --- v38 ---
    /// The levels of detail (lodmath.hh: u16 count, u16 pad, LodRecords), or
    /// nullptr. Its records keep the version drawn, so it is written to.
    uint8_t* lodTable = nullptr;

    // --- v39 ---
    // The sounds the scene starts with (startsound.hh), or nullptr.
    const uint8_t* startSoundTable = nullptr;

    // --- v40 ---
    // The platforms that move (movingplatform.hh), or nullptr.
    const uint8_t* movingPlatformTable = nullptr;
};

class SplashPackLoader {
  public:
    /// The header's word for features::setUnused, which comes before the rest.
    static uint32_t unusedFeatures(const uint8_t *data);
    void LoadSplashpack(uint8_t *data, SplashpackSceneSetup &setup);
};

}  // namespace psxsplash
