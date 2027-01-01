#pragma once

#include <EASTL/array.h>
#include <EASTL/vector.h>

#include <psyqo/bump-allocator.hh>
#include <psyqo/fragments.hh>
#include <psyqo/gpu.hh>
#include <psyqo/kernel.hh>
#include <psyqo/ordering-table.hh>
#include <psyqo/primitives/common.hh>
#include <psyqo/primitives/misc.hh>
#include <psyqo/primitives/triangles.hh>
#include <psyqo/trigonometry.hh>

#include "../world/bvh.hh"
#include "../scene/camera.hh"
#include "capturetag.hh"
#include "../core/gameobject.hh"
#include "../features.hh"
#include "lightcache.hh"
#include "../math/lightmath.hh"
#include "../mesh/lodmath.hh"
#include "roommath.hh"
#include "../core/screenmode.hh"
#include "../effects/shadowmath.hh"
#include "shinemath.hh"
#include "../mesh/skinmesh.hh"
#include "../mesh/terrain.hh"
#include "triclip.hh"

namespace psxsplash {

class UISystem; // Forward declaration
class PaletteCycler; // Forward declaration
class SpriteSystem; // Forward declaration
class TileSystem;   // Forward declaration
class ParticleSystem; // Forward declaration
class NavRegionSystem;
class BackgroundSystem;
#ifdef PSXSPLASH_MEMOVERLAY
class MemOverlay; // Forward declaration
#endif

struct FogConfig {
    bool enabled = false;
    psyqo::Color color = {.r = 0, .g = 0, .b = 0};
    uint8_t density = 5;
    int32_t fogFarSZ = 0;
    // Fade everything to the background colour just before the edge where it
    // stops being drawn (fade.hh edgeDepth), fog on or off: the pack's
    // render flags bit 0.
    bool edgeFade = false;
    // Fog mask CLUTs (CLUT attribute words, 0 = none) for 4bpp and 8bpp
    // textures: entry 0 transparent, every other entry white with STP set.
    // Silhouette shadows use them too, with fog off as well.
    uint16_t maskClut4 = 0;
    uint16_t maskClut8 = 0;
};

// A white texel modulated by colour c gives c * 31 / 128 per 5-bit channel, so
// what is drawn through a fog mask CLUT has ~c / 2 (c * 33 / 64) to give what
// an untextured primitive gives with c.
inline psyqo::Color fogMaskTint(psyqo::Color c) {
    return {
        .r = (uint8_t)((c.r * 33 + 32) >> 6),
        .g = (uint8_t)((c.g * 33 + 32) >> 6),
        .b = (uint8_t)((c.b * 33 + 32) >> 6),
    };
}

// A shiny triangle's reflection texture coordinates at its three corners
// (shinemath.hh), carried through the split and the clipper with its UVs.
struct EnvUV {
    uint8_t u[3], v[3];
};

class Renderer final {
  public:
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

#ifndef OT_SIZE
#define OT_SIZE (2048 * 8)
#endif
#ifndef BUMP_SIZE
#define BUMP_SIZE (8096 * 24)
#endif
    // Used when a splashpack does not carry its own sizes (v24 and older).
    static constexpr uint32_t DEFAULT_ORDERING_TABLE_SIZE = OT_SIZE;
    static constexpr uint32_t DEFAULT_BUMP_ALLOCATOR_SIZE = BUMP_SIZE;

    using OT = psyqo::DynamicOrderingTable<>;
    using Balloc = psyqo::DynamicBumpAllocator<>;

    // Ordering-table depth bands.
    //
    // Depth 0 is drawn LAST, i.e. frontmost; larger depths sit further back.
    // Within a single depth the OT inserts at the head, so the last primitive
    // inserted is the first one drawn.
    //
    // The 2D overlays get slots that 3D geometry can never occupy. Without that,
    // a polygon right in front of the camera lands on the same depth as a sprite
    // and which one survives depends on insertion order - the UI only gets away
    // with sharing depth 0/1 today because it happens to be inserted last.
    //
    //   0 .. UI_DEPTH_MAX                  UI
    //   SPRITE_DEPTH_BASE .. +LAYERS-1     screen-space sprites, layer 0 in front
    //   WORLD_DEPTH_MIN .. OT_SIZE-1       3D geometry
    //
    // Cost: WORLD_DEPTH_MIN (14) OT slots, and near-camera polygons clamp to
    // WORLD_DEPTH_MIN instead of 1 - which is what stops them fighting the HUD.
    static constexpr int UI_DEPTH_MAX = 1;
    static constexpr int SPRITE_DEPTH_BASE = UI_DEPTH_MAX + 1;
    /// How many sprite layers content may use. SpriteSystem::setLayer clamps a
    /// higher layer to SPRITE_LAYERS - 1, so content that assigns more layers
    /// than this gets them merged into the backmost one. Keep this above the
    /// highest layer a game uses.
    ///
    /// Cost is one ordering-table slot per layer, so headroom is cheap.
    static constexpr int SPRITE_LAYERS = 12;
    static constexpr int WORLD_DEPTH_MIN = SPRITE_DEPTH_BASE + SPRITE_LAYERS;

    /// The GPU display configuration of a video mode (screenmode.hh). main.cpp
    /// boots with VIDEO_MODE_320x240; SetVideoMode switches between scenes.
    static psyqo::GPU::Configuration GpuConfig(uint8_t videoMode);
    /// Black-fills every framebuffer of the current mode: both 320x240 buffers,
    /// or the one 640x480 interlaced buffer.
    static void ClearFramebuffers(psyqo::GPU& gpu);

    static void Init(psyqo::GPU& gpuInstance);
    /// Switches the display to `videoMode` when it differs from the current
    /// one: resets the GPU display mode, re-enables the display, recentres the
    /// GTE, clears the framebuffers and empties the frame still waiting to be
    /// sent, which was drawn for the old mode. Call between frames only (a
    /// scene load); the previous frame's DMA chain is waited for first.
    void SetVideoMode(uint8_t videoMode);
    /// Allocates the ordering tables and bump allocators. Only the first call
    /// allocates: a scene load happens while the GPU still owes the previous
    /// frame's chain and an ordering-table clear on these buffers, so they are
    /// never freed. Every scene of a game carries the same sizes, the largest
    /// any of them needs; a later scene asking for more is an export mistake.
    void Configure(uint32_t otSize, uint32_t bumpSize);
    /// Sizes the frustum culling output for a scene's BVH, one range of
    /// triangles a leaf. The buffer only grows.
    void ReserveVisibleRanges(uint32_t count);
    uint32_t OrderingTableSize() const { return m_otSize; }
    uint32_t BumpAllocatorSize() const { return m_bumpSize; }
    /// Most bump allocator bytes any frame has used so far.
    uint32_t PeakBumpUse() const { return m_peakBump; }
    /// Largest ordering-table depth any triangle has asked for so far, drawn or not.
    int32_t PeakDepth() const { return m_peakZ; }
    void SetCamera(Camera& camera);
    void SetFog(const FogConfig& fog);

    void Render(eastl::vector<GameObject*>& objects);
    void RenderWithBVH(eastl::vector<GameObject*>& objects, const BVHManager& bvh);
    void RenderWithRooms(eastl::vector<GameObject*>& objects,
                         const RoomData* rooms, int roomCount,
                         const PortalData* portals, int portalCount,
                         const TriangleRef* roomTriRefs,
                         const RoomCell* cells = nullptr,
                         const RoomPortalRef* roomPortalRefs = nullptr,
                         int cameraRoom = -1, int32_t roomMargin = 0);
    // The room the last RenderWithRooms drew from (after its AABB fallback, to
    // which roomMargin is how far outside a room still counts as in it), -1 when
    // none contained the camera.
    int lastCameraRoom() const { return m_lastCameraRoom; }
    // One roommath::RoomState byte per room (Room.SetVisible). A hidden room's
    // geometry is not drawn and portals do not lead into it, nor are the
    // moving and skinned objects whose position lies in it. A forced room is
    // drawn every frame whether or not a portal leads there. The counts say
    // whether any room is hidden / forced, so with none the passes pay one
    // compare; states may be nullptr when both are zero.
    void SetRoomStates(const uint8_t* states, int hiddenCount, int forcedCount) {
        m_roomStates = (hiddenCount || forcedCount) ? states : nullptr;
        m_anyHiddenRoom = m_roomStates && hiddenCount;
        m_anyForcedRoom = m_roomStates && forcedCount;
    }

    void VramUpload(const uint16_t* imageData, int16_t posX, int16_t posY,
                    int16_t width, int16_t height);

    void SetUISystem(UISystem* ui) { m_uiSystem = ui; }
    void SetPaletteCycler(PaletteCycler* cycler) { m_paletteCycler = cycler; }
    void SetSpriteSystem(SpriteSystem* sprites) { m_spriteSystem = sprites; }
    void SetTileSystem(TileSystem* tiles) { m_tileSystem = tiles; }
    void SetBackgroundSystem(BackgroundSystem* bg) { m_backgroundSystem = bg; }
    /// Billboard particles (particlesystem.hh), drawn among the 3D geometry.
    void SetParticleSystem(ParticleSystem* particles) { m_particleSystem = particles; }
#ifdef PSXSPLASH_MEMOVERLAY
    void SetMemOverlay(MemOverlay* overlay) { m_memOverlay = overlay; }
#endif
    psyqo::GPU& getGPU() { return m_gpu; }

#if PSXSPLASH_FEATURE_SKIN
    void SetSkinData(const SkinAnimSet* sets, const SkinAnimState* states, int count) {
        m_skinSets = sets; m_skinStates = states; m_skinCount = count;
    }
#endif

#if PSXSPLASH_FEATURE_LIGHTS
    /// The scene's point lights. Read every frame, so Lua edits take effect on
    /// the next one. nullptr / 0 turns dynamic lighting off.
    void SetPointLights(const PointLight* lights, int count) {
        m_lights = lights; m_lightCount = count;
    }
    /// Memory for the lit colours of the scene's meshes (lightcache.hh), after
    /// SetPointLights() and before freeLightCache() at the scene's end. All of a
    /// scene's objects are one array in splashpack data.
    void allocateLightCache(GameObject* const* objects, uint32_t count);
    void freeLightCache();
#endif

#if PSXSPLASH_FEATURE_SHADOWS
    /// The scene's shadows and its sun's slopes (shadowmath.hh). nullptr / 0
    /// draws none.
    void SetShadows(const ShadowRecord* shadows, int count, int32_t sunSlopeX = 0, int32_t sunSlopeZ = 0) {
        m_shadows = shadows; m_shadowCount = count; m_shadowDrawCount = 0;
        m_sunSlopeX = sunSlopeX; m_sunSlopeZ = sunSlopeZ;
    }
    /// The floor shadows land on. nullptr (or nav not loaded) puts each blob
    /// flat under its object's bounds.
    void SetShadowFloor(const NavRegionSystem* nav) { m_shadowNav = nav; }
    /// The scene's levels of detail: a shadow belongs to an object's first
    /// version, and whichever version is drawn has to stay in front of it.
    void SetLods(const LodRecord* lods, int count) { m_lods = lods; m_lodCount = count; }
#endif

#if PSXSPLASH_FEATURE_TERRAIN
    /// The scene's heightmap terrains (terrain.hh). nullptr / 0 draws none.
    void SetTerrains(const Terrain* terrains, int count) { m_terrains = terrains; m_terrainCount = count; }
#endif

#if PSXSPLASH_FEATURE_SHINE
    /// Shine records by object index (byObject[i] for the object at
    /// firstObject + i, all of a scene's objects being one array in
    /// splashpack data), or nullptr when nothing shines.
    void SetShine(const ShineRecord* const* byObject, const GameObject* firstObject, uint16_t count) {
        m_shineByObject = byObject; m_shineFirstObject = firstObject; m_shineObjectCount = count;
        m_objShine = nullptr;
    }
#endif

    static Renderer& GetInstance() {
        psyqo::Kernel::assert(instance != nullptr,
                              "Access to renderer was tried without prior initialization");
        return *instance;
    }

  private:
    static Renderer* instance;

    Renderer(psyqo::GPU& gpuInstance) : m_gpu(gpuInstance) {}
    ~Renderer() {}

    Camera* m_currentCamera = nullptr;
    psyqo::GPU& m_gpu;
    psyqo::Trig<> m_trig;

    // The clear of the frame being built. Progressive: the buffer the next
    // flip draws to. Interlaced: the single buffer (getNextClear would name y
    // 256, which is not a buffer in that mode).
    void frameClear(psyqo::Prim::FastFill& ff);
    // Camera H for the GTE and the CPU projections, scaled to the screen height.
    int32_t screenProjH() const;

    OT* m_ots[2] = {nullptr, nullptr};
    psyqo::Fragments::SimpleFragment<psyqo::Prim::FastFill> m_clear[2];
    Balloc* m_ballocs[2] = {nullptr, nullptr};
    uint32_t m_otSize = 0;

    // What every Render* path does first and last. beginFrame resets this
    // frame's OT and allocator and puts the dither page under everything; it
    // returns the parity they are picked by. endFrame adds the 2D layers and
    // overlays, chains the frame to the GPU and draws the text.
    uint8_t beginFrame();
    void endFrame(uint8_t parity);
    // Objects that moved since the BVH or room data was built: culled by their
    // own AABB, then drawn whole. Objects in a hidden room are skipped.
    void renderMovedObjects(eastl::vector<GameObject*>& objects, const Frustum& frustum,
                            const psyqo::Vec3& cameraPosition, int32_t fogFarSZ, OT& ot, Balloc& balloc);
    uint32_t m_bumpSize = 0;
    uint32_t m_peakBump = 0;
    int32_t m_peakZ = 0;
    int32_t m_reportedZ = 0;
    uint32_t m_reportedBump = 0;
    // Triangles the renderer lost or bent since the last report, by cause:
    // dropped past the ordering table, `skinNear` skinned ones whose view-space
    // edges do not fit the 16 bits the clipper takes them in (they went
    // through the static path's clipper otherwise, and so count in `clip` and
    // `split` too), `leaf` (no longer counted: kept for the report's format),
    // and `clamp` (no longer counted either: nothing clamps). Out of `tris` considered;
    // `clip` counts the ones that went through clipTriangle (not a loss),
    // `split` the ones split against affine warp (not a loss either), `eqLo`
    // and `eqHi` the lowest and highest split threshold the frames used, in
    // quarter pixels, and `refused` the splits refused to keep the bump
    // allocator from running out (drawn warped; may leave a T-junction), and
    // `full` the triangles not drawn because the bump allocator was too full.
    struct LostCounts {
        uint32_t ot = 0, skinNear = 0, leaf = 0, clamp = 0, tris = 0, clip = 0, split = 0, refused = 0, full = 0;
        uint32_t eqLo = 0xffffffff, eqHi = 0;
    };
    LostCounts m_lost;
    void reportPeaks();
    void notePeakBump(const Balloc& balloc) {
        if (balloc.used() > m_peakBump) m_peakBump = balloc.used();
    }

    FogConfig m_fog;
    // This frame's fade edge in SZ units (fade.hh edgeDepth), 0 = edge fade off.
    int32_t m_edgeSZ = 0;
    // This frame's depth below which nothing fades (fade.hh fadeStart).
    int32_t m_fadeStartSZ = 0x7fffffff;
    void beginFade(int32_t fogFarSZ);
    static void fadeTriangle(int32_t sz0, int32_t sz1, int32_t sz2, int32_t fogFarSZ, int32_t edge, int32_t fogIR[3]);
    psyqo::Color m_clearcolor = {.r = 0, .g = 0, .b = 0};

    UISystem* m_uiSystem = nullptr;
    PaletteCycler* m_paletteCycler = nullptr;
    SpriteSystem* m_spriteSystem = nullptr;
    TileSystem* m_tileSystem = nullptr;
    BackgroundSystem* m_backgroundSystem = nullptr;
    ParticleSystem* m_particleSystem = nullptr;
#ifdef PSXSPLASH_MEMOVERLAY
    MemOverlay* m_memOverlay = nullptr;
#endif

#if PSXSPLASH_FEATURE_SKIN
    const SkinAnimSet* m_skinSets = nullptr;
    const SkinAnimState* m_skinStates = nullptr;
    int m_skinCount = 0;
    // Scratch for the skin being drawn, or casting a silhouette: one bone each.
    static psyqo::Matrix33 s_composedRots[SKINMESH_MAX_BONES];
    static psyqo::Vec3 s_composedTrans[SKINMESH_MAX_BONES];
    static BakedBoneMatrix s_lerpedBones[SKINMESH_MAX_BONES];
#endif

#if PSXSPLASH_FEATURE_LIGHTS
    const PointLight* m_lights = nullptr;
    int m_lightCount = 0;
    // Whether a light reaches the object setupObjectTransform last loaded, and
    // those that do. With its colours in the cache they are prepared only when a
    // triangle is missing there.
    lightmath::ObjectLights m_objLights;
    bool m_objLit = false;
    bool m_objLightsSmooth = false;

    // The lit colours kept from frame to frame, by object, nullptr for one that
    // has none. The most they take, and what they leave of the heap to the rest
    // of the game.
    static constexpr uint32_t LIGHT_CACHE_MAX = 64 * 1024;
    static constexpr uint32_t LIGHT_CACHE_LEAVE_FREE = 256 * 1024;
    lightcache::Entry** m_litByObject = nullptr;
    const GameObject* m_litFirstObject = nullptr;
    uint32_t m_litObjectCount = 0;
    lightcache::Entry* m_objCache = nullptr;  // this object's, while its colours stand
    const GameObject* m_litObject = nullptr;

    // Per scene light, its colour for every quantised t
    // (lightmath::lutColour), rebuilt only when Lua changes its colour.
    struct ColourLut {
        uint32_t key = 0xFFFFFFFF;  ///< r | g << 8 | b << 16, plus intensity below
        uint16_t intensity = 0;
        uint32_t rgb[lightmath::kColourLutSize];
    };
    ColourLut m_colourLuts[MAX_SCENE_LIGHTS];
    const uint32_t* colourLutFor(int sceneIndex);
    void prepareObjectLights(const GameObject* obj, const psyqo::Matrix33& drawn);
    void beginObjectLights(const GameObject* obj, const psyqo::Matrix33& drawn);
    void lightTriangle(const Tri& tri, psyqo::Color c[3]);
#endif

#if PSXSPLASH_FEATURE_SHADOWS
    const ShadowRecord* m_shadows = nullptr;
    int m_shadowCount = 0;
    int32_t m_sunSlopeX = 0, m_sunSlopeZ = 0;
    const NavRegionSystem* m_shadowNav = nullptr;
    const LodRecord* m_lods = nullptr;
    int m_lodCount = 0;
    // A shadow that will be drawn this frame: its bucket and darkness, and for
    // a blob its fan, for a silhouette the flatten matrix and the floor point
    // it is relative to (shadowmath.hh).
    struct ShadowDraw {
        const GameObject* obj;
        const GameObject* drawn;  // obj, or its version for this distance
        int32_t bucket;
        uint8_t dark;
        uint8_t mode;
        uint16_t objectIndex;
        psyqo::Vertex sxy[1 + shadowmath::kRimVerts];
        int16_t flat[9];
        int32_t floorX, floorY, floorZ;
        int32_t cut, minX, maxX;  // where its footprint ends in view space (shadowmath::depthCut)
    };
    psyqo::Vec3 m_shadowCameraPosition;
    // A silhouette's triangles, between its mask passes.
    void renderSilhouette(const ShadowDraw& d, OT& ot, Balloc& balloc);
    psyqo::Vec3 loadCameraRotation(int32_t x, int32_t y, int32_t z, const psyqo::Vec3& cameraPosition);
    void prepareSilhouette(const ShadowRecord& rec, GameObject* obj, int32_t cx, int32_t middle, int32_t cz,
                           int32_t floorY, uint16_t region, int32_t fade, const psyqo::Vec3& cameraPosition,
                           int32_t fogFarSZ);
    // Rotation and translation for vertices in a frame with rotation rot
    // and origin pos (world space): flattened, then through the camera.
    // Also returns them, for a skin's per-bone transforms.
    void silhouetteTransform(const ShadowDraw& d, const psyqo::Matrix33& rot, const psyqo::Vec3& pos,
                             psyqo::Matrix33& outRot, psyqo::Vec3& outTrans);
    ShadowDraw m_shadowDraws[MAX_SCENE_SHADOWS];
    int m_shadowDrawCount = 0;
    // The deepest bucket the current object's triangles may take: one in
    // front of its own blob, so the blob never darkens its caster.
    static constexpr int32_t kNoCasterCap = 0x7FFFFFFF;
    int32_t m_casterCap = kNoCasterCap;
    void setCasterCap(const GameObject* obj) {
        m_casterCap = kNoCasterCap;
        for (int i = 0; i < m_shadowDrawCount; i++)
            if (m_shadowDraws[i].drawn == obj && m_shadowDraws[i].bucket - 1 < m_casterCap)
                m_casterCap = m_shadowDraws[i].bucket - 1;
    }
    // Before the meshes: everything a blob needs but the ordering table, and
    // the caps its caster's triangles take from it.
    void prepareShadows(eastl::vector<GameObject*>& objects, const psyqo::Vec3& cameraPosition, int32_t fogFarSZ);
    // After the meshes: the blobs prepareShadows kept.
    void renderShadows(OT& ot, Balloc& balloc);
#endif

#if PSXSPLASH_FEATURE_TERRAIN
    const Terrain* m_terrains = nullptr;
    int m_terrainCount = 0;
    static constexpr int kMaxTerrainPatches = 128;
    TerrainPatch m_terrainPatches[kMaxTerrainPatches];
    void renderTerrains(eastl::vector<GameObject*>& objects, const Frustum& frustum, int32_t fogFarSZ, OT& ot,
                        Balloc& balloc);
    // baseX, baseZ: what the GTE's translation stands for, from the grid's corner.
    void renderTerrainPatch(const Terrain& t, const TerrainPatch& patch, int32_t baseX, int32_t baseZ,
                            psyqo::PrimPieces::UVCoords scroll, int32_t fogFarSZ, OT& ot, Balloc& balloc);
    // A quad processTriangle draws: its corners in drawing order.
    struct SlowQuad {
        const TerrainLayer* layer;
        uint32_t rgb[4];
        int16_t x[4], y[4], z[4];
        uint8_t u[4], v[4];
        uint8_t id[4];  // equal for corners a coarse side folded together
    };
    __attribute__((noinline)) void drawSlowTerrainQuad(const SlowQuad& q, int32_t fogFarSZ, OT& ot, Balloc& balloc);
    __attribute__((noinline)) void tagTerrainQuad(psyqo::Fragments::ChainEntry& frag, unsigned bytes, int quad, int32_t zIndex,
                                                  Balloc& balloc, int kind = kCaptureTagMain);
#endif

#if PSXSPLASH_FEATURE_SHINE
    const ShineRecord* const* m_shineByObject = nullptr;
    const GameObject* m_shineFirstObject = nullptr;
    uint16_t m_shineObjectCount = 0;
    // The shine record of the object setupObjectTransform last loaded, and
    // its polygons (a top-level triangle's index is its offset from them).
    const ShineRecord* m_objShine = nullptr;
    const Tri* m_objPolys = nullptr;
    // Its overlay's constant pieces: texture page with the blend, CLUT, grey.
    psyqo::PrimPieces::TPageAttr m_shineTPage;
    psyqo::PrimPieces::ClutIndex m_shineClut;
    uint32_t m_shineGrey = 0;
    bool m_shineHalf = false;
    // The reflection UVs of tri's corners, from its vertex normals; false
    // when tri is not one of the object's own triangles. Clobbers IR1-3 and
    // MAC1-3, not V0-V2.
    bool computeEnvUV(const Tri& tri, EnvUV& out);
    // The reflection overlay over a projected triangle, drawn after the
    // triangle at zIndex and before its fog pass (fogPass: one follows).
    void insertShinePass(const psyqo::Vertex& a, const psyqo::Vertex& b, const psyqo::Vertex& c, const EnvUV& env,
                         const int32_t fogIR[3], bool fogPass, OT& ot, Balloc& balloc, int32_t zIndex);
    void beginShineFrame(OT& ot, Balloc& balloc);
#endif

    RefRange* m_visibleRanges = nullptr;
    uint32_t m_visibleCapacity = 0;
    int m_frameCount = 0;
    int m_lastCameraRoom = -1;
    const uint8_t* m_roomStates = nullptr;  // nullptr when every room is ROOM_NORMAL
    bool m_anyHiddenRoom = false;
    bool m_anyForcedRoom = false;
    // Set by RenderWithRooms for its object and shadow passes while a room is hidden,
    // nullptr otherwise: the rooms (catch-all excluded) inHiddenRoom tests.
    const RoomData* m_hideRooms = nullptr;
    int m_hideRoomCount = 0;
    // A moving or skinned object (not in the room tri-refs) whose position
    // lies in a hidden room. An object in no room is never hidden.
    bool inHiddenRoom(const GameObject* obj) const {
        if (m_hideRooms == nullptr) return false;
        return roommath::inHiddenRoom(m_hideRooms, m_hideRoomCount, m_roomStates,
                                      obj->position.x.value, obj->position.y.value, obj->position.z.value);
    }

    // Capture tags (capturetag.hh). m_tagOn is latched from g_captureTag once
    // per frame; the rest is the object being drawn, set per object only while
    // it is on. m_tagRoot is the triangle a split triangle's pieces came from.
    bool m_tagOn = false;
    uint16_t m_tagObj = 0;
    uint16_t m_tagPolyCount = 0;
    uint16_t m_tagRoot = 0;
    const Tri* m_tagPolys = nullptr;
    uint32_t m_tagCount = 0;
    uint32_t m_tagSkipped = 0;
    void beginCaptureTags();
    void endCaptureTags();
    // The palette cycler's CLUT uploads, first in the frame's chain.
    void emitPaletteUploads(OT& ot, Balloc& balloc);
    // One predictable branch per object while off.
    void tagObject(size_t index, const GameObject* obj) {
        const bool compact = obj->isCompact();
        tagObject(index, compact ? nullptr : obj->polygons, compact ? 0 : obj->polyCount);
    }
    void tagObject(size_t index, const Tri* polys, uint16_t polyCount) {
        if (__builtin_expect(m_tagOn, 0)) {
            m_tagObj = index > 0xffff ? 0xffff : (uint16_t)index;
            m_tagPolys = polys;
            m_tagPolyCount = polyCount;
        }
    }
    // tri is about to be split or clipped: its pieces are copies, tagged with
    // the triangle they came from. A tri that is a piece itself changes nothing.
    void tagPiecesOf(const Tri& tri) {
        if (&tri >= m_tagPolys && &tri < m_tagPolys + m_tagPolyCount) m_tagRoot = uint16_t(&tri - m_tagPolys);
    }
    // The two words appendCaptureTag adds after a fragment.
    struct CaptureTagWords {
        uint32_t w[2];
    };
    // Appends the tag words to frag, the last fragment allocated and just
    // inserted at zIndex. Out of line: only reached while tagging.
    __attribute__((noinline)) void appendCaptureTag(psyqo::Fragments::ChainEntry& frag, unsigned fragBytes,
                                                    const Tri& tri, int32_t zIndex, unsigned kind, Balloc& balloc);

    psyqo::Vec3 computeCameraViewPos();
    void prepareFacing();
    void composeFacing(const GameObject* obj, const psyqo::Matrix33& turn, psyqo::Matrix33* out);
    // facing.hh, by mode (UPRIGHT, FULL): world to world, and with the view on top.
    psyqo::Matrix33 m_facingTurn[2], m_facingView[2];
    void setupObjectTransform(GameObject* obj, const psyqo::Vec3& cameraPosition);

    // The additive fog pass over a textured triangle.
    void insertFogPass(const Tri& tri, const psyqo::Vertex& a, const psyqo::Vertex& b, const psyqo::Vertex& c,
                       psyqo::PrimPieces::UVCoords uvOffset, const int32_t fogIR[3], int shift,
                       OT& ot, Balloc& balloc, int32_t zIndex);
    // A texture page that sets the blend mode, at zIndex.
    void insertBlend(psyqo::Prim::TPageAttr::SemiTrans mode, OT& ot, Balloc& balloc, int32_t zIndex);

    // The object the last triangle reference was of, and whether it is drawn:
    // then its transform is loaded.
    struct RefObject {
        int index = -1;
        bool drawn = false;
    };
    // The triangles of `ranges` of BVH or room references whose objects are in
    // view. `last` carries the object from one call to the next.
    void drawRefs(eastl::vector<GameObject*>& objects, const TriangleRef* refs, const RefRange* ranges, int rangeCount, RefObject& last,
                  const Frustum& frustum, const psyqo::Vec3& cameraPosition, int32_t fogFarSZ, OT& ot, Balloc& balloc);
    // Every triangle of obj, whose transform is loaded.
    void drawObject(GameObject* obj, int32_t fogFarSZ, OT& ot, Balloc& balloc);
    __attribute__((always_inline)) inline void processTriangle(Tri& tri, int32_t fogFarSZ, OT& ot, Balloc& balloc,
                                                               psyqo::PrimPieces::UVCoords uvOffset, int depth = 0,
                                                               const EnvUV* env = nullptr) {
        loadCorners(tri);
        processProjected(tri, fogFarSZ, ot, balloc, uvOffset, depth, env);
    }
    // Triangle i of the compact mesh open in reader.
    __attribute__((always_inline)) inline void drawCompact(CompactReader& reader, uint32_t i, int32_t fogFarSZ, OT& ot,
                                                           Balloc& balloc, psyqo::PrimPieces::UVCoords uvOffset,
                                                           bool tagOn) {
        // The reader reuses its one Tri, so a tag cannot tell the index from its address.
        if (__builtin_expect(tagOn, 0)) m_tagRoot = uint16_t(i);
        processProjected(reader.corners(i), fogFarSZ, ot, balloc, uvOffset);
    }
    // tri, whose corners are in V0-V2.
    void processProjected(Tri& tri, int32_t fogFarSZ, OT& ot, Balloc& balloc, psyqo::PrimPieces::UVCoords uvOffset,
                          int depth = 0, const EnvUV* env = nullptr);
    // Splits tri at the midpoints of the edges in `edges` (bit i: corner i to
    // corner i + 1) into 2, 3 or 4 children and draws them through
    // processTriangle at depth + 1; or returns false, leaving tri to the
    // caller, when the bump allocator is nearly full.
    bool splitTriangle(const Tri& tri, unsigned edges, int32_t fogFarSZ, OT& ot, Balloc& balloc,
                       psyqo::PrimPieces::UVCoords uvOffset, int depth, const EnvUV* env);
    // Fog, lights and the primitives of one projected triangle (both paths;
    // inlined into both, so the per-triangle path pays no call for it).
    __attribute__((always_inline)) inline void emitTriangle(const Tri& tri, const psyqo::Vertex& p0, const psyqo::Vertex& p1, const psyqo::Vertex& p2,
                      const int32_t sz[3], int32_t zIndex, int32_t fogFarSZ, OT& ot, Balloc& balloc,
                      psyqo::PrimPieces::UVCoords uvOffset, const EnvUV* env = nullptr);
    // Clips tri, whose vertices are loaded in V0-V2 and projected by the GTE
    // into `projected`, to the near plane and the rasterizer's safe box, and
    // draws the pieces, projected in software where the GTE could not.
    void clipTriangle(const Tri& tri, const psyqo::Vertex projected[3], int32_t fogFarSZ, OT& ot,
                      Balloc& balloc, psyqo::PrimPieces::UVCoords uvOffset, const EnvUV* env);
    // The GTE projects a vertex exactly only from SZ = (H >> 1) + 1: at
    // SZ <= H/2 its H/SZ division overflows and SXY comes out as if H/SZ were
    // 2. Triangles with a vertex nearer than that are clipped and projected
    // in software. No margin is needed: SZ is the GTE's own integer.
    int32_t m_nearSZ = ((kReferenceScreenLines / 2) >> 1) + 1;
    // The clipper's near plane, in SZ units; and the inset of its box from the
    // rasterizer's safe box, in pixels, for the rounding of the projection.
    static constexpr int32_t CLIP_NEAR_Z = 8;
    static constexpr int32_t CLIP_BOX_MARGIN = 4;
    void setProjectionH(int32_t h);
    // Affine-warp split. The GPU interpolates texture coordinates linearly on
    // screen; along an edge of screen length L between view depths z0 and z1
    // the texel the 3D midpoint carries lands L*|z1 - z0| / (2*(z0 + z1))
    // pixels from the screen midpoint where it belongs. An edge further off
    // than m_splitQ quarter pixels is split at its model-space midpoint,
    // decided from its two endpoints alone, so both triangles sharing it agree;
    // down to SPLIT_DEPTH levels. 8 pixels (SPLIT_ERR_Q) clear the near
    // chevrons; 4 pixels cost frames without a visible difference near the
    // camera. One level: an edge crossing the near plane warps by hundreds of
    // pixels and qualifies at any threshold, so only the depth bounds how far
    // those are cut. In the courtyard walk the first level keeps the near
    // pillars and walls straight where the unsplit triangle bends them; two
    // or three levels redraw about 3% of the pixels at the heaviest poses,
    // for 1.9 to 2.3 times the splits.
    static constexpr int32_t SPLIT_ERR_Q = 32;
    static constexpr int SPLIT_DEPTH = 1;
    // Only edges with an end nearer than SPLIT_NEAR halves of H are split:
    // the corners the GTE cannot project, the warp the old near-plane
    // subdivision hid. Each child there is a clipped triangle, and 2H or 4H
    // cost the lamplighter 3 to 8 ms a frame. Farther geometry keeps the GPU's
    // affine mapping and pays a single compare.
    static constexpr int32_t SPLIT_NEAR = 1;
    int32_t m_splitZ = 0;
    // The threshold is one value for a whole frame, so no split is refused
    // halfway through one (which would open a T-junction against a neighbour
    // split earlier). Between frames beginSplitFrame moves it: a frame that
    // made more than SPLIT_BUDGET children raises it by a quarter, up to
    // SPLIT_ERR_Q_MAX; one under half the budget lowers it by an eighth, down
    // to SPLIT_ERR_Q; in between it holds. 1024 keeps it at the base in the
    // courtyard, lamplighter and walk worlds. At 512 it rose to 10 pixels in
    // the courtyard, and at the walk worlds' end it sat at the ceiling while
    // their children fell only a tenth: there most splits are of edges
    // crossing the near plane, which qualify at any threshold.
    static constexpr int32_t SPLIT_BUDGET = 1024;
    static constexpr int32_t SPLIT_ERR_Q_MAX = 8 * SPLIT_ERR_Q;
    int32_t m_splitQ = SPLIT_ERR_Q;
    int32_t m_splitKids = 0;
    void beginSplitFrame();
    int32_t m_projH = 0;

#if PSXSPLASH_FEATURE_SKIN
    void renderSkinnedObjects(eastl::vector<GameObject*>& objects,
                              const psyqo::Vec3& cameraPosition,
                              int32_t fogFarSZ,
                              OT& ot,
                              Balloc& balloc,
                              const Frustum* frustum = nullptr);
#endif

#if defined(PSXSPLASH_PROFILER)
  public:
    // While the perf map walks, reportPeaks prints nothing: its printf runs
    // inside the measured rendering section. Peaks keep being tracked, so a
    // peak that grew is printed at the first report after release.
    void setReportsHeld(bool held) { m_reportsHeld = held; }

  private:
    bool m_reportsHeld = false;
    bool reportsHeld() const { return m_reportsHeld; }
#else
    static constexpr bool reportsHeld() { return false; }
#endif
};

}  // namespace psxsplash
