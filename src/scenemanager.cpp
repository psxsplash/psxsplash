#include "scenemanager.hh"

#include <utility>

#include "collision.hh"
#include "profiler.hh"
#include "renderer.hh"
#include "screenfx.hh"
#include "splashpack.hh"
#include "songplayer.hh"
#include "startsound.hh"
#include "streq.hh"
#include "luaapi.hh"
#include "luadebug.hh"
#include "loadingscreen.hh"
#include "gtemath.hh"
#include "inspectblock.hh"
#include "interactmath.hh"
#include "networkmanager.hh"
#include "memorycardmanager.hh"
#if defined(PSXSPLASH_PROFILER)
#include "common/syscalls/syscalls.h"
#endif

#include <psyqo/atan2.hh>
#include <psyqo/primitives/misc.hh>
#include <psyqo/soft-math.hh>
#include <psyqo/trigonometry.hh>

#include "cdromhelper.hh"
#include "fileloader_archive.hh"

#if PSXSPLASH_FEATURE_STREAMING
#include "streamreader.hh"
#include "streamselftest.hh"
#include "worldstreamer.hh"
#endif

#include "lua.h"

using namespace psyqo::trig_literals;

using namespace psyqo::fixed_point_literals;

using namespace psxsplash;

// Static member definition
psyqo::Font<>* psxsplash::SceneManager::s_font = nullptr;

Random psxsplash::SceneManager::m_random;
Random psxsplash::SceneManager::m_randomGenerator;

// Default player collision radius: ~0.5 world units at GTE 100 -> 20 in 20.12
static constexpr int32_t PLAYER_RADIUS = 20;

// Interaction system state
static psyqo::Trig<> s_interactTrig;
static int s_activePromptCanvas = -1;  // Currently shown prompt canvas index (-1 = none)

static psyqo::Angle s_fastAtan2(int32_t sinVal, int32_t cosVal) {
    psyqo::Angle result;
    if (cosVal == 0 && sinVal == 0) {
        result.value = 0;
        return result;
    }

    int32_t absS = sinVal < 0 ? -sinVal : sinVal;
    int32_t absC = cosVal < 0 ? -cosVal : cosVal;
    int32_t minV = absS < absC ? absS : absC;
    int32_t maxV = absS > absC ? absS : absC;
    int32_t angle = (minV * 256) / maxV;

    if (absS > absC) angle = 512 - angle;
    if (cosVal < 0) angle = 1024 - angle;
    if (sinVal < 0) angle = -angle;

    result.value = angle;
    return result;
}

// Found by the editor scanning RAM for its magic; layout in inspectblock.hh.
__attribute__((used, aligned(4))) static volatile psxsplash::InspectBlock g_inspect = {
    {'P', 'S', 'X', 'S', 'P', 'I', 'N', 'S'}, 1, 0, 0, 0, nullptr, 0, nullptr, nullptr, nullptr,
    sizeof(psxsplash::GameObject)};

void psxsplash::SceneManager::InitializeScene(uint8_t* splashpackData, LoadingScreen* loading) {
    auto& gpu = Renderer::GetInstance().getGPU();

    L.Reset();

    // A new scene starts with no fade, flash, shake, bars or trail.
    ScreenFx::get().reset();

    // Deliberately NO m_audio.initHardware() here.
    //
    // The SPU is already programmed: our only caller is LoadScene, whose Step 2
    // calls m_audio.init() before uploading the ADPCM, and nothing between that
    // and this point touches an SPU register (SilenceDrive only masks CD-ROM
    // IRQs), so a second psyqo::SPU::initialize() would only reset the voices
    // and rewrite the 16-byte dummy sample at 0x1000 again.

    // Null when the image is read over PCdrv with no audio disc in the drive: no CD-DA.
    m_music.setCDRomDevice(FileLoaderArchive::Get().getCDDADevice());

    // Register the Lua API
    CutscenePlayer* cutscenePlayer = nullptr;
    AnimationPlayer* animationPlayer = nullptr;
    UISystem* uiSystem = nullptr;
    SpriteSystem* spriteSystem = nullptr;
    TileSystem* tileSystem = nullptr;
    ParticleSystem* particleSystem = nullptr;
#if PSXSPLASH_FEATURE_CUTSCENE
    cutscenePlayer = &m_cutscenePlayer;
    animationPlayer = &m_animationPlayer;
#endif
#if PSXSPLASH_FEATURE_UI
    uiSystem = &m_uiSystem;
#endif
#if PSXSPLASH_FEATURE_SPRITES
    spriteSystem = &m_spriteSystem;
    tileSystem = &m_tileSystem;
#endif
#if PSXSPLASH_FEATURE_PARTICLES
    particleSystem = &m_particleSystem;
#endif
    LuaAPI::RegisterAll(L.getState(), this, cutscenePlayer, animationPlayer, uiSystem, spriteSystem,
                        tileSystem, particleSystem);
    // Breakpoints, when an editor asked for them, from the scripts' first line on.
    LuaDebugger::Get().attach(L.getState().getState());

#ifdef PSXSPLASH_PROFILER
    debug::Profiler::getInstance().initialize(s_font);
#endif

    SplashpackSceneSetup sceneSetup;
#if PSXSPLASH_FEATURE_CUTSCENE
    sceneSetup.loadedCutscenes = m_cutscenes;
    sceneSetup.loadedAnimations = m_animations;
#endif
#if PSXSPLASH_FEATURE_SKIN
    sceneSetup.loadedSkinAnimSets = m_skinAnimSets;
#endif
    m_loader.LoadSplashpack(splashpackData, sceneSetup);
    Renderer::GetInstance().Configure(sceneSetup.orderingTableSize, sceneSetup.bumpAllocatorSize);

    m_paletteCycler.clear();
    for (uint16_t i = 0; i < sceneSetup.clutCount; i++) {
        const SPLASHPACKClut& c = sceneSetup.cluts[i];
        m_paletteCycler.addClut(splashpackData, m_currentSceneSize, i, c.clutOffset, c.pad, c.clutPackingX,
                                c.clutPackingY, c.length);
    }
    Renderer::GetInstance().SetPaletteCycler(m_paletteCycler.count() ? &m_paletteCycler : nullptr);

    if (loading && loading->isActive()) loading->updateProgress(gpu, 40);

    m_luaFiles = std::move(sceneSetup.luaFiles);
    m_gameObjects = std::move(sceneSetup.objects);
    m_objectNames = std::move(sceneSetup.objectNames);

    // Spawn pools (v35+). Every copy in a pool starts despawned, whatever its
    // exported active flag says, and this runs before any script event or
    // the first frame, so nothing sees a copy that was never handed out.
    // onCreate still fires for them like for every other object (see
    // FireAllOnCreate below, which does not look at the active flag): a script
    // can set up the state of its copy once at load, and Scene.Spawn then only
    // fires onEnable.
    m_spawnPools.load(splashpackData, sceneSetup.spawnPoolTable);
    for (int p = 0; p < m_spawnPools.poolCount(); p++) {
        for (uint32_t i = 0; i < m_spawnPools.capacity(p); i++) {
            GameObject* copy = m_gameObjects[m_spawnPools.first(p) + i];
            copy->setActive(false);
            copy->setPendingEnable(false);
            copy->setPendingDisable(false);
        }
    }
    m_bvh = sceneSetup.bvh;  // Copy BVH for frustum culling
    Renderer::GetInstance().ReserveVisibleRanges(m_bvh.getLeafCount());
    m_navRegions = sceneSetup.navRegions;          // Nav region system (v7+)
    m_playerNavRegion = m_navRegions.isLoaded() ? m_navRegions.getStartRegion() : NAV_NO_REGION;

    // If nav regions are loaded, camera follows the player. Otherwise the
    // scene is in "free camera" mode where cutscenes and Lua drive the camera.
    m_cameraFollowsPlayer = m_navRegions.isLoaded();
    m_controlsEnabled[0] = true;
    m_controlsEnabled[1] = true;
    m_playerBindings.reset();
    m_cameraFollowActor = PLAYER_ACTOR_ID;

    // Scene type and render path
    m_sceneType = sceneSetup.sceneType;

    // The starting field of view, before any script or background sets its own.
    m_currentCamera.SetProjectionH(sceneStartProjectionH(m_currentCamera.GetProjectionH(), sceneSetup.projectionH,
                                                        m_sceneSetProjectionH));
    m_sceneSetProjectionH = sceneSetup.projectionH != 0;

    // Room/portal data for interior scenes (v11+)
    m_rooms = sceneSetup.rooms;
    m_roomCount = sceneSetup.roomCount;
    m_portals = sceneSetup.portals;
    m_portalCount = sceneSetup.portalCount;
    m_roomTriRefs = sceneSetup.roomTriRefs;
    m_roomTriRefCount = sceneSetup.roomTriRefCount;
    m_roomCells = sceneSetup.roomCells;
    m_roomCellCount = sceneSetup.roomCellCount;
    m_roomPortalRefs = sceneSetup.roomPortalRefs;
    m_roomPortalRefCount = sceneSetup.roomPortalRefCount;
    m_roomStates.assign(m_roomCount, roommath::ROOM_NORMAL);
    m_hiddenRoomCount = 0;
    m_forcedRoomCount = 0;
    roommath::loadRoomStates(m_rooms, roomCount(), m_roomStates.data(), m_hiddenRoomCount, m_forcedRoomCount);
    m_currentRoom = -1;

    // Configure fog and back color from splashpack data (v11+)
    {
        psxsplash::FogConfig fogCfg;
        fogCfg.enabled = sceneSetup.fogEnabled;
        fogCfg.color = { .r = sceneSetup.fogR, .g = sceneSetup.fogG, .b = sceneSetup.fogB };
        fogCfg.density = sceneSetup.fogDensity;
        fogCfg.edgeFade = sceneSetup.edgeFade;
        fogCfg.maskClut4 = sceneSetup.fogMaskClut4;
        fogCfg.maskClut8 = sceneSetup.fogMaskClut8;
        Renderer::GetInstance().SetFog(fogCfg);
    }

    // Reverb: zones from the trigger boxes that carry a preset, the scene
    // default, and how far up the clips reach (uploaded before this).
    m_reverb.reset();
    for (size_t i = 0; i < sceneSetup.triggerBoxes.size(); i++) {
        const SPLASHPACKTriggerBox* tb = sceneSetup.triggerBoxes[i];
        if (tb) m_reverb.addZone(tb->minX, tb->minY, tb->minZ, tb->maxX, tb->maxY, tb->maxZ, tb->reverbPreset,
                                 uint8_t(i < 0xFF ? i : 0xFF), tb->shape);
    }
    m_reverb.begin(sceneSetup.reverbDefault, sceneSetup.cdReverb, m_audio.getClipsEnd());
    // Copy component arrays
    m_interactables = std::move(sceneSetup.interactables);
    m_legacyInteractables = std::move(sceneSetup.legacyInteractables);

    // Audio clip names are stored in the splashpack. ADPCM data is loaded
    // separately via uploadSpuData() before InitializeScene() is called.
    m_audioClipNames = std::move(sceneSetup.audioClipNames);
    for (size_t i = 0; i < sceneSetup.audioClips.size(); i++)
        m_audio.setClipDistances(int(i), sceneSetup.audioClips[i].nearRaw, sceneSetup.audioClips[i].farRaw);

#if PSXSPLASH_FEATURE_AGENTS
    initializeAgentStates(sceneSetup);
#endif

    if (loading && loading->isActive()) loading->updateProgress(gpu, 55);

#if PSXSPLASH_FEATURE_CUTSCENE
    // The loader wrote the cutscenes and animations straight into
    // m_cutscenes and m_animations.
    m_cutsceneCount = sceneSetup.cutsceneCount;

    // Initialize cutscene player (v12+)
    m_cutscenePlayer.init(
        m_cutsceneCount > 0 ? m_cutscenes : nullptr,
        m_cutsceneCount,
        &m_currentCamera,
        &m_audio,
        uiSystem,
        this,
        &m_controls[0]
    );

    m_animationCount = sceneSetup.animationCount;

    // Initialize animation player
    m_animationPlayer.init(
        m_animationCount > 0 ? m_animations : nullptr,
        m_animationCount,
        uiSystem,
        this,
        &m_controls[0]
    );
#endif

#if PSXSPLASH_FEATURE_SKIN
    // The loader wrote the skinned mesh sets straight into m_skinAnimSets
    m_skinnedMeshCount = sceneSetup.skinnedMeshCount;
    for (int i = 0; i < m_skinnedMeshCount; i++) {
        m_skinAnimStates[i] = SkinAnimState{};
        m_skinAnimStates[i].animSet = &m_skinAnimSets[i];

        uint16_t goIdx = m_skinAnimSets[i].gameObjectIndex;
        if (goIdx < m_gameObjects.size()) {
            GameObject* go = m_gameObjects[goIdx];
            m_skinAnimSets[i].polygons = go->polygons;
            m_skinAnimSets[i].polyCount = go->polyCount;
            go->polyCount = 0;
            go->flagsAsInt |= 0x10;
        }
        else {
            m_skinAnimSets[i].polygons = nullptr;
            m_skinAnimSets[i].polyCount = 0;
        }
    }
    Renderer::GetInstance().SetSkinData(
        m_skinnedMeshCount > 0 ? m_skinAnimSets : nullptr,
        m_skinnedMeshCount > 0 ? m_skinAnimStates : nullptr,
        m_skinnedMeshCount);
#endif

    m_authoredSceneHash = sceneSetup.sceneHash;

#if PSXSPLASH_FEATURE_LIGHTS
    // Point lights (v24+). Copied out so Lua can move them; the names stay in
    // splashpack data.
    m_pointLightCount = sceneSetup.pointLightCount;
    for (int i = 0; i < m_pointLightCount; i++) {
        const SPLASHPACKPointLight& src = sceneSetup.pointLights[i];
        PointLight& l = m_pointLights[i];
        l.x = src.x;
        l.y = src.y;
        l.z = src.z;
        l.radius = src.radius;
        l.intensity = src.intensity;
        l.r = src.r;
        l.g = src.g;
        l.b = src.b;
        l.enabled = src.flags & 1;
        m_pointLightNames[i] =
            src.nameOffset ? reinterpret_cast<const char*>(splashpackData + src.nameOffset) : nullptr;
    }
    Renderer::GetInstance().SetPointLights(m_pointLightCount > 0 ? m_pointLights : nullptr,
                                           m_pointLightCount);
#endif

    m_startSounds = sceneSetup.startSoundTable;

    // Levels of detail (v38+), kept in the splashpack.
    m_lods = nullptr;
    m_lodCount = 0;
    m_lodVersions = 0;
    if (sceneSetup.lodTable) {
        __builtin_memcpy(&m_lodCount, sceneSetup.lodTable, sizeof(m_lodCount));
        if (m_lodCount > m_gameObjects.size()) m_lodCount = 0;  // a broken pack
        m_lods = reinterpret_cast<LodRecord*>(sceneSetup.lodTable + 4);
        for (int i = 0; i < m_lodCount; i++) {
            LodRecord& r = m_lods[i];
            if (!lodmath::valid(r, uint16_t(m_gameObjects.size()))) r.count = 0;
            r.current = 0;
            // The exporter leaves them out of the BVH. Rooms have them, by triangle.
            for (int v = 0; m_roomCount == 0 && v < r.count; v++) m_gameObjects[r.objects[v]]->setOwnPass();
            for (int v = 1; v < r.count; v++) {
                GameObject* other = m_gameObjects[r.objects[v]];
                other->setLodVersion();
                other->setActive(true);  // whether it is drawn is up to updateLods
                other->setOtherLod(true);
                m_lodVersions++;
            }
        }
    }

#if PSXSPLASH_FEATURE_SHADOWS
    // Shadows (v28+), copied out of splashpack data. They land on the nav
    // floor when the scene has one.
    m_shadowCount = sceneSetup.shadowTable
                        ? shadowmath::parseTable(sceneSetup.shadowTable, uint16_t(m_gameObjects.size()), m_shadows,
                                                 MAX_SCENE_SHADOWS)
                        : 0;
    int32_t sunX = 0, sunZ = 0;
    if (sceneSetup.shadowTable) shadowmath::sunSlopes(sceneSetup.shadowTable, sunX, sunZ);
    Renderer::GetInstance().SetShadows(m_shadowCount > 0 ? m_shadows : nullptr, m_shadowCount, sunX, sunZ);
    Renderer::GetInstance().SetLods(m_lods, m_lodCount);
    Renderer::GetInstance().SetShadowFloor(&m_navRegions);
#endif

#if PSXSPLASH_FEATURE_TERRAIN
    m_terrainCount = 0;
    if (sceneSetup.terrainTableOffset) {
        const char* problem = terrain::validateTable(splashpackData, sceneSetup.terrainTableOffset, m_currentSceneSize,
                                                     uint16_t(m_gameObjects.size()));
        psyqo::Kernel::assert(problem == nullptr, problem ? problem : "");
        m_terrainCount = terrain::load(splashpackData, sceneSetup.terrainTableOffset, m_terrains);
    }
    Renderer::GetInstance().SetTerrains(m_terrains, m_terrainCount);
    m_navRegions.setTerrains(m_terrains, m_terrainCount, m_gameObjects.data());
#endif

#if PSXSPLASH_FEATURE_SHINE
    // Shine (v30+): the renderer finds an object's record by its index.
    {
        int shines = 0;
        if (sceneSetup.shineTable && !m_gameObjects.empty()) {
            m_shineByObject.assign(m_gameObjects.size(), nullptr);
            shines = shinemath::parseTable(
                sceneSetup.shineTable, uint16_t(m_gameObjects.size()),
                [this](uint16_t i) { return m_gameObjects[i]->polyCount; }, m_shineByObject.data());
        }
        if (shines > 0) Renderer::GetInstance().SetShine(m_shineByObject.data(), m_gameObjects[0], uint16_t(m_gameObjects.size()));
        else Renderer::GetInstance().SetShine(nullptr, nullptr, 0);
    }
#endif

#if PSXSPLASH_FEATURE_SPRITES
    // Sprite system (v22+). The sheets' pixels ride the same VRAM atlas as UI
    // images and 3D textures, so there is nothing to upload here - only the
    // sheet/anim tables to parse.
    m_spriteSystem.init();
    if (sceneSetup.spriteSheetCount > 0 && sceneSetup.spriteTableOffset != 0) {
        m_spriteSystem.loadFromSplashpack(splashpackData, sceneSetup.spriteSheetCount,
                                          sceneSetup.spriteAnimCount,
                                          sceneSetup.spriteTableOffset);
        Renderer::GetInstance().SetSpriteSystem(&m_spriteSystem);
    } else {
        Renderer::GetInstance().SetSpriteSystem(nullptr);
    }

    // Tilemap (v23+). It draws from one of the sprite sheets loaded just above,
    // so this must come after the sprite system is populated. A scene with no
    // tilemap leaves the offset 0 and the tile system inactive.
    m_tileSystem.init();
    if (sceneSetup.tilemapTableOffset != 0) {
        m_tileSystem.loadFromSplashpack(splashpackData, sceneSetup.tilemapTableOffset,
                                        &m_spriteSystem);
        Renderer::GetInstance().SetTileSystem(&m_tileSystem);
    } else {
        Renderer::GetInstance().SetTileSystem(nullptr);
    }
#endif

#if PSXSPLASH_FEATURE_BACKGROUNDS
    m_backgrounds.init();
    m_backgrounds.load(splashpackData, sceneSetup.backgroundTableOffset, &m_gameObjects);
    Renderer::GetInstance().SetBackgroundSystem(sceneSetup.backgroundTableOffset ? &m_backgrounds : nullptr);
#endif
#if PSXSPLASH_FEATURE_PARTICLES
    // Particle emitters (v32+): their pool is allocated here, once, from the
    // pack's sizes. They draw from the sprite sheets loaded just above.
    m_particleSystem.unload();
    if (sceneSetup.particleTable != nullptr && sceneSetup.spriteSheetCount > 0) {
        m_particleSystem.load(splashpackData, sceneSetup.particleTable, &m_spriteSystem, m_gameObjects);
        Renderer::GetInstance().SetParticleSystem(&m_particleSystem);
    } else {
        Renderer::GetInstance().SetParticleSystem(nullptr);
    }
#endif

#if PSXSPLASH_FEATURE_STREAMING
    // Streamed world geometry. Before Lua runs: the initial region loads are
    // blocking CD reads, and a scene script may start CD-DA.
    m_worldStreamer.init(splashpackData, sceneSetup.streamTableOffset, m_currentSceneIndex,
                         m_gameObjects, sceneSetup.playerStartPosition.x.value,
                         sceneSetup.playerStartPosition.z.value);
#endif

#if PSXSPLASH_FEATURE_UI
    // Initialize UI system (v13+)
    // Font pixel data is uploaded separately via uploadVramData() before InitializeScene.
    if (sceneSetup.uiCanvasCount > 0 && sceneSetup.uiTableOffset != 0 && s_font != nullptr) {
        m_uiSystem.init(*s_font);
        m_uiSystem.loadFromSplashpack(splashpackData, sceneSetup.uiCanvasCount,
            sceneSetup.uiFontCount, sceneSetup.uiTableOffset);
        Renderer::GetInstance().SetUISystem(&m_uiSystem);

        if (loading && loading->isActive()) loading->updateProgress(gpu, 70);

#if PSXSPLASH_FEATURE_CUTSCENE
        // Resolve UI track handles: the splashpack loader stored raw name pointers
        // in CutsceneTrack.target for UI tracks. Now that UISystem is loaded, resolve
        // those names to canvas indices / element handles.
        for (int ci = 0; ci < m_cutsceneCount; ci++) {
            for (uint8_t ti = 0; ti < m_cutscenes[ci].trackCount; ti++) {
                auto& track = m_cutscenes[ci].tracks[ti];
                bool isUI = isUITrackType(track.trackType);
                if (!isUI || track.target == nullptr) continue;

                const char* nameStr = reinterpret_cast<const char*>(track.target);
                track.target = nullptr; // Clear the temporary name pointer

                if (track.trackType == TrackType::UICanvasVisible) {
                    // Name is just the canvas name
                    track.uiHandle = static_cast<int16_t>(m_uiSystem.findCanvas(nameStr));
                }
                else {
                    // Name is "canvasName/elementName" - find the '/' separator
                    const char* sep = nameStr;
                    while (*sep && *sep != '/') sep++;
                    if (*sep == '/') {
                        // Temporarily null-terminate the canvas portion
                        // (nameStr points into splashpack data, which is mutable)
                        char* mutableSep = const_cast<char*>(sep);
                        *mutableSep = '\0';
                        int canvasIdx = m_uiSystem.findCanvas(nameStr);
                        *mutableSep = '/'; // Restore the separator
                        if (canvasIdx >= 0) {
                            track.uiHandle = static_cast<int16_t>(
                                m_uiSystem.findElement(canvasIdx, sep + 1));
                        }
                    }
                }
            }
        }

        // Resolve UI track handles for animation tracks (same logic)
        for (int ai = 0; ai < m_animationCount; ai++) {
            for (uint8_t ti = 0; ti < m_animations[ai].trackCount; ti++) {
                auto& track = m_animations[ai].tracks[ti];
                bool isUI = isUITrackType(track.trackType);
                if (!isUI || track.target == nullptr) continue;

                const char* nameStr = reinterpret_cast<const char*>(track.target);
                track.target = nullptr;

                if (track.trackType == TrackType::UICanvasVisible) {
                    track.uiHandle = static_cast<int16_t>(m_uiSystem.findCanvas(nameStr));
                }
                else {
                    const char* sep = nameStr;
                    while (*sep && *sep != '/') sep++;
                    if (*sep == '/') {
                        char* mutableSep = const_cast<char*>(sep);
                        *mutableSep = '\0';
                        int canvasIdx = m_uiSystem.findCanvas(nameStr);
                        *mutableSep = '/';
                        if (canvasIdx >= 0) {
                            track.uiHandle = static_cast<int16_t>(
                                m_uiSystem.findElement(canvasIdx, sep + 1));
                        }
                    }
                }
            }
        }
#endif
    }
    else {
        m_uiSystem.release();
        Renderer::GetInstance().SetUISystem(nullptr);
    }
#endif

#ifdef PSXSPLASH_MEMOVERLAY
    if (s_font != nullptr) {
        m_memOverlay.init(s_font);
        Renderer::GetInstance().SetMemOverlay(&m_memOverlay);
    }
#endif

    m_playerPosition = sceneSetup.playerStartPosition;

    playerRotationX = static_cast<psyqo::Angle>(static_cast<psyqo::FixedPoint<12>>(sceneSetup.playerStartRotation.x));
    playerRotationY = static_cast<psyqo::Angle>(static_cast<psyqo::FixedPoint<12>>(sceneSetup.playerStartRotation.y));
    playerRotationZ = static_cast<psyqo::Angle>(static_cast<psyqo::FixedPoint<12>>(sceneSetup.playerStartRotation.z));

    m_playerHeight = sceneSetup.playerHeight;

    for (int i = 0; i < inputmap::MAX_PLAYERS; i++) {
        m_controls[i].setPlayer(i + 1);
        m_controls[i].setSpeeds16(sceneSetup.moveSpeed16, sceneSetup.sprintSpeed16);
        m_controls[i].setTurnSpeed(sceneSetup.turnSpeed);
        m_controls[i].setSprintMode(sceneSetup.sprintMode);
    }
    Controls::setStickThreshold(sceneSetup.stickThreshold);
    m_playerRadius = (int32_t)sceneSetup.playerRadius.value;
    if (m_playerRadius == 0) m_playerRadius = PLAYER_RADIUS;
    // Both exporters write the jump velocity per second and gravity per second^2.
    m_jumpVelocityPerSec = (int32_t)sceneSetup.jumpVelocity.value;
    m_gravityPerSec2 = (int32_t)sceneSetup.gravity.value;
    m_terminalVelocity = jumpmath::terminalVelocity(m_gravityPerSec2, m_jumpVelocityPerSec);
    jumpmath::stop(m_vertical);
    m_isGrounded = true;
    m_hasMoveYaw = false;
    m_playerWalkX = m_playerWalkY = 0;
    m_lastFrameTime = 0;
    m_dt12 = 4096;  // Default: 1.0 frame

#if PSXSPLASH_FEATURE_COLLISION
    int hitBoxCount = 0;
    for (const SPLASHPACKCollider* collider : sceneSetup.colliders) {
        if (collider && static_cast<CollisionType>(collider->collisionType) == CollisionType::None) hitBoxCount++;
    }
    m_collisionSystem.init(int(sceneSetup.colliders.size()) - hitBoxCount, int(sceneSetup.triggerBoxes.size()),
                           hitBoxCount);

    for (size_t i = 0; i < sceneSetup.colliders.size(); i++) {
        SPLASHPACKCollider* collider = sceneSetup.colliders[i];
        if (collider == nullptr) continue;

        AABB bounds;
        bounds.min.x.value = collider->minX;
        bounds.min.y.value = collider->minY;
        bounds.min.z.value = collider->minZ;
        bounds.max.x.value = collider->maxX;
        bounds.max.y.value = collider->maxY;
        bounds.max.z.value = collider->maxZ;

        CollisionType type = static_cast<CollisionType>(collider->collisionType);

        if (const GameObject* go = getGameObject(collider->gameObjectIndex)) {
            bounds.min -= go->position;
            bounds.max -= go->position;
        }

        if (type == CollisionType::None) {
            m_collisionSystem.registerHitBox(collider->gameObjectIndex, bounds, collider->shape, collider->layerMask,
                                             collider->hits);
            continue;
        }

        m_collisionSystem.registerCollider(
            collider->gameObjectIndex,
            bounds,
            type,
            collider->layerMask
        );
    }

    for (size_t i = 0; i < sceneSetup.triggerBoxes.size(); i++) {
        SPLASHPACKTriggerBox* tb = sceneSetup.triggerBoxes[i];
        if (tb == nullptr) continue;

        AABB bounds;
        bounds.min.x.value = tb->minX;
        bounds.min.y.value = tb->minY;
        bounds.min.z.value = tb->minZ;
        bounds.max.x.value = tb->maxX;
        bounds.max.y.value = tb->maxY;
        bounds.max.z.value = tb->maxZ;

        // A box on an entity keeps its offset from where the entity stands
        // now, and follows it from there (CollisionSystem::detectTriggers).
        uint16_t follow = tb->followObject;
        if (follow) {
            const GameObject* go = getGameObject(follow - 1);
            if (go) {
                bounds.min -= go->position;
                bounds.max -= go->position;
            } else {
                follow = 0;
            }
        }

        m_collisionSystem.registerTriggerBox(bounds, tb->luaFileIndex, follow, tb->shape);
    }
#endif


    for (int i = 0; i < m_luaFiles.size(); i++) {
        auto luaFile = m_luaFiles[i];
        L.LoadLuaFile(luaFile->luaCode, luaFile->length, i);
    }

    if (loading && loading->isActive()) loading->updateProgress(gpu, 85);

    // The scene's video mode, before its scripts run so that onCreate already
    // sees the screen it draws on. Loading screens are 320x240, so a scene in
    // another mode stops drawing its progress here.
    Renderer::GetInstance().SetVideoMode(sceneSetup.videoMode);
    if (sceneSetup.videoMode != VIDEO_MODE_320x240) loading = nullptr;
#if PSXSPLASH_FEATURE_BACKGROUNDS
    // Before any script event, so onCreate already sees Background.Current().
    showBackgroundIndex(m_backgrounds.startIndex());
#endif

    L.RegisterSceneScripts(sceneSetup.sceneLuaFileIndex);

    L.OnSceneCreationStart();

    for (size_t i = 0; i < m_gameObjects.size(); ++i) {
        if (m_gameObjects[i]->isLodVersion()) continue;
        L.RegisterGameObject(m_gameObjects[i], static_cast<uint16_t>(i + 1));
        if (m_gameObjects[i]->eventMask & EVENT_ON_LEAVE_WALKABLE) m_anyLeaveWalkable = true;
    }

    // Fire all onCreate events AFTER all objects are registered,
    // so Entity.Find works across all objects in onCreate handlers.
    if (!m_gameObjects.empty()) {
        L.FireAllOnCreate(
            reinterpret_cast<GameObject**>(m_gameObjects.data()),
            m_gameObjects.size());
    }

    // THE ORDER OF THESE FOUR CALLS IS THE FIX, not decoration.
    //
    // Init() hands SIO0 to psyqo's AdvancedPad (one, shared by all eight
    // players), which registers a per-frame pad poll on the kernel. That list is
    // append-only -- nothing can remove an entry -- so Init() is guarded to run
    // once per boot; without that guard every scene load permanently added more
    // blocking, bit-banged SIO0 transfers to every frame, and the console
    // eventually hung inside one of them.
    //
    // Shield{Begin,End} bracket those registrations so the SIO1 receive interrupt
    // is masked for the duration of the poll. Registration order IS execution
    // order, so Begin must precede Init() and End must follow it. Swapping
    // any of this silently disarms the shield: the callbacks still run, just not
    // around the thing they exist to protect. See Controls::ShieldPadPollBegin.
    Controls::ShieldPadPollBegin();

    Controls::forceAnalogMode();
    Controls::Init();

    Controls::ShieldPadPollEnd();

    Renderer::GetInstance().SetCamera(m_currentCamera);

    // The starting reverb, before any Lua keys a voice.
    {
        uint8_t zone = 0;
#if PSXSPLASH_FEATURE_COLLISION
        AABB box = playerBox();
        zone = m_reverb.zoneAt(box.min.x.value, box.min.y.value, box.min.z.value,
                               box.max.x.value, box.max.y.value, box.max.z.value);
#endif
        int room = startRoom();
        m_reverb.start(zone, room >= 0 ? m_rooms[room].reverbPreset : 0);
        // Room.GetCurrent() in onSceneCreationEnd; the first frame corrects it.
        m_currentRoom = room;
    }

    L.OnSceneCreationEnd();

#if PSXSPLASH_FEATURE_LIGHTS
    // Last of all, so it only takes what the scene and its scripts left.
    Renderer::GetInstance().allocateLightCache(m_gameObjects.data(), m_gameObjects.size());
#endif

    g_inspect.loads = g_inspect.loads + 1;
    g_inspect.scene = m_currentSceneIndex;
    g_inspect.table = m_gameObjects.data();
    g_inspect.nameTable = m_objectNames.data();
    g_inspect.names = m_objectNames.size();
    g_inspect.player = &m_playerPosition;
    g_inspect.camera = &m_currentCamera.GetPosition();
    g_inspect.objects = m_gameObjects.size();

    if (loading && loading->isActive()) loading->updateProgress(gpu, 95);

    // v20: No more shrinkBuffer() - VRAM/SPU data is in separate files,
    // so the splashpack buffer IS the live data. No relocation needed.

    if (loading && loading->isActive()) loading->updateProgress(gpu, 100);
}

bool psxsplash::SceneManager::playerDrivenByController() const {
    // Players 1 and 2 count while enabled, whatever they are
    // bound to; the others only when bound to the player.
    if (m_controlsEnabled[0] || m_controlsEnabled[1]) return true;
    for (int p = 2; p < inputmap::MAX_PLAYERS; p++) {
        if (m_controlBoundActor[p] == PLAYER_ACTOR_ID) return true;
    }
    return false;
}

#if PSXSPLASH_FEATURE_BACKGROUNDS
bool psxsplash::SceneManager::showBackgroundIndex(int i) {
    const bool wasShowing = m_backgrounds.current() != BACKGROUND_NONE;
    const int32_t h = m_currentCamera.GetProjectionH();
    if (!m_backgrounds.show(i, m_currentCamera)) return false;
    if (!wasShowing) {
        m_bgFollowWas = m_cameraFollowsPlayer;
        m_bgHWas = h;
    }
    m_cameraFollowsPlayer = false;
    return true;
}

bool psxsplash::SceneManager::showBackground(const char* name) {
    return showBackgroundIndex(m_backgrounds.find(name));
}

void psxsplash::SceneManager::hideBackground() {
    if (m_backgrounds.current() == BACKGROUND_NONE) return;
    m_backgrounds.hide();
    m_cameraFollowsPlayer = m_bgFollowWas;
    m_currentCamera.SetProjectionH(m_bgHWas);
}
#endif

void psxsplash::SceneManager::driveActorWithController(int controllerIndex, uint16_t actorId) {
    if (!isValidActor(actorId)) return;

    psyqo::Vec3 pos, rot;
    getActorPosition(actorId, pos);
    getActorRotation(actorId, rot);
    psyqo::Angle rx = static_cast<psyqo::Angle>(rot.x);
    psyqo::Angle ry = static_cast<psyqo::Angle>(rot.y);
    psyqo::Angle rz = static_cast<psyqo::Angle>(rot.z);

    // Reuse the player's movement handler on the bound actor's own transform.
    // A non-player actor moves freely here (gravity/nav are player-only, applied
    // later in GameTick); freecam=false keeps motion planar.
    if (controllerIndex < 0 || controllerIndex >= inputmap::MAX_PLAYERS) return;
    static const playeractions::Bindings kBuiltIn;
    m_controls[controllerIndex].HandleControls(pos, rx, ry, rz, false, m_dt12, kBuiltIn);

    setActorPosition(actorId, pos);
    psyqo::Vec3 newRot;
    newRot.x = static_cast<psyqo::FixedPoint<12>>(rx);
    newRot.y = static_cast<psyqo::FixedPoint<12>>(ry);
    newRot.z = static_cast<psyqo::FixedPoint<12>>(rz);
    setActorRotation(actorId, newRot);
}

void psxsplash::SceneManager::GameTick(psyqo::GPU& gpu) {
    LuaAPI::IncrementFrameCount();
    // Behind a movie the game still ticks, but the drive is the movie's.
    if (!movieStreaming()) m_music.tick();
#if PSXSPLASH_FEATURE_MUSIC
    SongPlayer::Get().tick();
    if (!movieStreaming()) serviceSong(gpu);
#endif

    {
        uint32_t now = gpu.now();
        if (m_lastFrameTime != 0) {
            uint32_t elapsed = now - m_lastFrameTime;

            if (elapsed > 200000) elapsed = 200000;  // cap at ~6 frames
            m_dt12 = (int32_t)((elapsed * 4096u) / 33333u);
            if (m_dt12 < 1) m_dt12 = 1;              // minimum: tiny fraction
            if (m_dt12 > 4096 * 4) m_dt12 = 4096 * 4; // cap at 4 frames
        }
        m_lastFrameTime = now;
    }

    // Palette cycling advances with the frame's time; the renderer uploads what changed.
    m_paletteCycler.tick(m_dt12);

    // Networking: pump the link and apply any remote state BEFORE this frame's
    // game logic, so scripts and movement see fresh peer state. No-op (and never
    // blocks) unless a session has been started.
#if PSXSPLASH_FEATURE_NET
    NetworkManager::Get().preTick(*this, m_dt12);
#endif

#if defined(PSXSPLASH_PROFILER)
    perfMapPin();
#endif
#ifdef PSXSPLASH_PROFILER
    uint32_t frameStart = gpu.now();
    uint32_t animationStart = frameStart;
#endif

#if PSXSPLASH_FEATURE_CUTSCENE
    m_cutscenePlayer.tick(m_dt12);
    m_animationPlayer.tick(m_dt12);
#endif
    ScreenFx::get().tick(m_dt12);

#if PSXSPLASH_FEATURE_SKIN
    // Tick skinned mesh animations
    for (int i = 0; i < m_skinnedMeshCount; i++) {
        SkinMesh_Tick(&m_skinAnimStates[i], L.getState().getState(), m_dt12);
    }
#endif

#ifdef PSXSPLASH_PROFILER
    uint32_t animationEnd = gpu.now();
    uint32_t animationTime = animationEnd - animationStart;
    psxsplash::debug::Profiler::getInstance().setSectionTime(psxsplash::debug::PROFILER_ANIMATION, animationTime);
#endif

    // Advance animations and let bound sprites follow their actors. Immediately
    // before the draw, so a sprite never renders a frame behind the actor it is
    // pinned to.
#if PSXSPLASH_FEATURE_SPRITES
    m_spriteSystem.update(m_dt12);
#if PSXSPLASH_FEATURE_UI
    m_uiSystem.updateAnims(m_dt12, m_spriteSystem);
#endif
#endif
#if PSXSPLASH_FEATURE_PARTICLES
    m_particleSystem.update(m_dt12);
#endif



    uint32_t renderingStart = gpu.now();
    updateLods();
    auto& renderer = psxsplash::Renderer::GetInstance();

    if (m_roomCount > 0 && m_rooms != nullptr) {

        const auto& camPos = m_currentCamera.GetPosition();
        const int32_t camX = camPos.x.value, camY = camPos.y.value, camZ = camPos.z.value;
        const bool cutscene = cutsceneDrivesCamera();
        // The room of the floor the player is on, or below a cutscene's camera.
        int room = -1;
        if (m_navRegions.isLoaded()) {
            const uint16_t region = cutscene ? m_navRegions.findRegion(camX, camZ) : m_playerNavRegion;
            const uint8_t ri = region == NAV_NO_REGION ? 0xFF : m_navRegions.getRoomIndex(region);
            if (ri < roomCount()) room = ri;
        }
        if (cutscene) room = roommath::cutsceneRoom(m_rooms, roomCount(), room, camX, camY, camZ);
        else if (room < 0) room = roommath::roomContaining(m_rooms, roomCount(), camX, camY, camZ);
        // With no room hidden or forced the renderer skips the room tests.
        renderer.SetRoomStates(m_roomStates.data(), m_hiddenRoomCount, m_forcedRoomCount);
        renderer.RenderWithRooms(m_gameObjects, m_rooms, m_roomCount,
            m_portals, m_portalCount, m_roomTriRefs,
            m_roomCells, m_roomPortalRefs, room, m_playerRadius);

        // Scripts are told of no room where the renderer still draws from one the
        // camera is within the player's radius of.
        if (room != m_currentRoom) {
            int oldRoom = m_currentRoom;
            m_currentRoom = room;
            L.OnRoomChange(oldRoom, room);
        }
    }
    else {
        renderer.RenderWithBVH(m_gameObjects, m_bvh);
    }
    gpu.pumpCallbacks();
    uint32_t renderingEnd = gpu.now();
    uint32_t renderingTime = renderingEnd - renderingStart;

#ifdef PSXSPLASH_PROFILER
    psxsplash::debug::Profiler::getInstance().setSectionTime(psxsplash::debug::PROFILER_RENDERING, renderingTime);
#endif

    uint32_t collisionStart = gpu.now();

#if PSXSPLASH_FEATURE_COLLISION
    AABB playerAABB = playerBox();

    psyqo::Vec3 pushBack;
    int collisionCount = m_collisionSystem.detectCollisions(playerAABB, pushBack, *this);

    {
        psyqo::FixedPoint<12> zero;
        if (pushBack.x != zero || pushBack.z != zero) {
            m_playerPosition.x = m_playerPosition.x + pushBack.x;
            m_playerPosition.z = m_playerPosition.z + pushBack.z;
        }
    }

    // Fire onCollideWithPlayer Lua events on collided objects
    const CollisionResult* results = m_collisionSystem.getResults();
    for (int i = 0; i < collisionCount; i++) {
        if (results[i].objectA != 0xFFFF) continue;
        auto* obj = getGameObject(results[i].objectB);
        if (obj) {
            L.OnCollideWithPlayer(obj);
        }
    }

    // Process trigger boxes (enter/exit)
    m_collisionSystem.detectTriggers(playerAABB, *this);
    m_collisionSystem.detectHits(playerAABB, *this);
    uint8_t reverbZone = m_reverb.zoneAt(playerAABB.min.x.value, playerAABB.min.y.value, playerAABB.min.z.value,
                                         playerAABB.max.x.value, playerAABB.max.y.value, playerAABB.max.z.value,
                                         m_collisionSystem.disabledTriggers());
#else
    uint8_t reverbZone = 0;
#endif
    if (m_anyLeaveWalkable) checkLeaveWalkable();
    {
        // Innermost reverb zone, else the room drawn from, else the scene default.
        uint8_t roomPreset = 0;
        int room = (m_roomCount > 0 && m_rooms) ? renderer.lastCameraRoom() : -1;
        if (room >= 0 && room < m_roomCount) roomPreset = m_rooms[room].reverbPreset;
        m_reverb.update(reverbZone, roomPreset);
    }

    gpu.pumpCallbacks();
    uint32_t collisionEnd = gpu.now();
    uint32_t collisionTime = collisionEnd - collisionStart;

#ifdef PSXSPLASH_PROFILER
    psxsplash::debug::Profiler::getInstance().setSectionTime(psxsplash::debug::PROFILER_COLLISION, collisionTime);
#endif

    uint32_t luaStart = gpu.now();
    // Lua update tick - call onUpdate for all registered objects with onUpdate handler
    for (auto* go : m_gameObjects) {
        if (go && go->isActive()) {
            L.OnUpdate(go, m_dt12);
        }
    }
    gpu.pumpCallbacks();
    uint32_t luaEnd = gpu.now();
    uint32_t luaTime = luaEnd - luaStart;
#ifdef PSXSPLASH_PROFILER
    psxsplash::debug::Profiler::getInstance().setSectionTime(psxsplash::debug::PROFILER_LUA, luaTime);
#endif

    // Update game systems
    processEnableDisableEvents();


    uint32_t controlsStart = gpu.now();

    // Update button state tracking first, for all eight players (a slot with
    // nothing in it reads no buttons).
    for (auto& c : m_controls) c.UpdateButtonStates();

    // Update interaction system (checks for interact button press)
    updateInteractionSystem();

    // Dispatch button events to all objects, player by player; the player
    // number (1..8) is the callbacks' third argument.
    for (int p = 0; p < inputmap::MAX_PLAYERS; p++) {
        uint32_t pressed = m_controls[p].getButtonsPressed();
        uint32_t released = m_controls[p].getButtonsReleased();
        if (!pressed && !released) continue;
        // Only iterate objects if there are button events
        for (auto* go : m_gameObjects) {
            if (!go || !go->isActive()) continue;

            if (pressed) {
                // Dispatch press events for each pressed input (16..23 are
                // the stick directions)
                for (int btn = 0; btn < playeractions::INPUT_COUNT; btn++) {
                    if (pressed & (1 << btn)) {
                        L.OnButtonPress(go, btn, p + 1);
                    }
                }
            }
            if (released) {
                // Dispatch release events for each released input
                for (int btn = 0; btn < playeractions::INPUT_COUNT; btn++) {
                    if (released & (1 << btn)) {
                        L.OnButtonRelease(go, btn, p + 1);
                    }
                }
            }
        }
    }

    // Save position BEFORE movement for collision detection
    psyqo::Vec3 oldPlayerPosition = m_playerPosition;

    m_playerWalkX = m_playerWalkY = 0;

    // Players 1 and 2 can be switched off from Lua; the multitap slots, which
    // drive nothing until bound, cannot.
    for (int p = 0; p < inputmap::MAX_PLAYERS; p++) {
        if (p < 2 && !m_controlsEnabled[p]) continue;
        uint16_t bound = m_controlBoundActor[p];
        if (bound == PLAYER_ACTOR_ID) {
            m_controls[p].HandleControls(m_playerPosition, playerRotationX, playerRotationY, playerRotationZ, freecam,
                                         m_dt12, m_playerBindings, m_hasMoveYaw ? &m_moveYaw : nullptr);
            if (m_controls[p].walkX() || m_controls[p].walkY()) {
                m_playerWalkX = m_controls[p].walkX();
                m_playerWalkY = m_controls[p].walkY();
                m_playerWalkYaw = m_hasMoveYaw ? m_moveYaw : playerRotationY;
            }

            // Jump input (Cross by default) triggers a jump when grounded
            if (m_isGrounded && m_controls[p].actionPressed(m_playerBindings, playeractions::Jump)) {
                jumpmath::launch(m_vertical, m_jumpVelocityPerSec);  // Negative = upward (PSX Y-down)
                m_isGrounded = false;
            }
        } else {
            driveActorWithController(p, bound);
        }
    }

    gpu.pumpCallbacks();
    uint32_t controlsEnd = gpu.now();
    uint32_t controlsTime = controlsEnd - controlsStart;
#ifdef PSXSPLASH_PROFILER
    psxsplash::debug::Profiler::getInstance().setSectionTime(psxsplash::debug::PROFILER_CONTROLS, controlsTime);
#endif

    uint32_t navmeshStart = gpu.now();

    if (!freecam && m_navRegions.isLoaded()) {
        const int32_t oldFeet = m_playerPosition.y.value + m_playerHeight.raw();
        // Gravity, terminal velocity and the Y move over dt12, in per-second units.
        m_playerPosition.y.value += jumpmath::step(m_vertical, m_gravityPerSec2, m_terminalVelocity, m_dt12);

        int32_t px = m_playerPosition.x.value;
        int32_t py = m_playerPosition.y.value;
        int32_t pz = m_playerPosition.z.value;

        uint16_t newNavRegion = m_navRegions.findRegionClosest(px, py, pz);
        if (m_isGrounded) {
            newNavRegion = m_navRegions.regionOnFoot(px, pz, oldFeet, m_playerNavRegion, newNavRegion, m_playerHeight.raw());
        }
        // The storey below shows past the edges of this one.
        uint16_t below = NAV_NO_REGION;
        if (m_navRegions.keepsStorey(px, pz, py + m_playerHeight.raw(), m_playerNavRegion, newNavRegion,
                                     m_playerHeight.raw())) {
            below = newNavRegion;
            newNavRegion = NAV_NO_REGION;
        }

        bool isPlatform = m_navRegions.isRegionPlatform(m_playerNavRegion);
        uint8_t walkoffMask = m_navRegions.getWalkoffEdgeMask(m_playerNavRegion);
        bool canWalkOff = isPlatform || (walkoffMask != 0);

        // Between a platform and the floor beside it (platformmath.hh).
        platformmath::Gap gap = platformmath::Gap::None;
        if (newNavRegion == NAV_NO_REGION && m_playerNavRegion != NAV_NO_REGION) {
            platformmath::Step step = {px, pz, oldPlayerPosition.x.value, oldPlayerPosition.z.value, oldFeet,
                                       py + m_playerHeight.raw(), m_playerRadius, m_playerHeight.raw(), m_dt12, m_isGrounded,
                                       m_playerNavRegion, 0};
            gap = m_navRegions.crossGap(step);
            // Off a platform, nothing of its storey beside it: down.
            if (below != NAV_NO_REGION && isPlatform &&
                (gap == platformmath::Gap::None || gap == platformmath::Gap::Fall ||
                 (gap == platformmath::Gap::Beside &&
                  m_navRegions.getFloorY(px, pz, below) - step.floorY <= m_playerHeight.raw()))) {
                gap = platformmath::Gap::None;
                newNavRegion = below;
                step.x = px;
                step.z = pz;
            }
            m_playerPosition.x.value = step.x;
            m_playerPosition.z.value = step.z;
            if (gap == platformmath::Gap::Air || gap == platformmath::Gap::Fall) {
                m_isGrounded = false;
            } else if (gap != platformmath::Gap::None) {
                m_playerNavRegion = step.region;
                m_isGrounded = gap == platformmath::Gap::Stand;
                if (step.feet >= step.floorY) {
                    m_playerPosition.y.value = step.floorY - m_playerHeight.raw();
                    jumpmath::stop(m_vertical);
                    m_isGrounded = true;
                }
            }
        }

        if (gap == platformmath::Gap::None) {
            // Not in original region
            if (m_playerNavRegion != newNavRegion) {

                // Valid Region to No Region
                if (m_playerNavRegion != NAV_NO_REGION && newNavRegion == NAV_NO_REGION) {
                    if (canWalkOff) {
                        m_isGrounded = false;
                    }
                }
                else {
                    m_playerNavRegion = newNavRegion;
                    isPlatform = m_navRegions.isRegionPlatform(m_playerNavRegion);
                    walkoffMask = m_navRegions.getWalkoffEdgeMask(m_playerNavRegion);
                    canWalkOff = isPlatform || (walkoffMask != 0);
                }
            }

            // Is there a valid region?
            if (m_playerNavRegion != NAV_NO_REGION) {
                int32_t floorY = m_navRegions.getFloorY(px, pz, m_playerNavRegion);
                int32_t cameraAtFloor = floorY - m_playerHeight.raw();

                // Lock down the Y if grounded
                if (m_isGrounded) {
                    if (m_playerPosition.y.value > cameraAtFloor) {
                        m_playerPosition.y.value = cameraAtFloor;
                        jumpmath::stop(m_vertical);
                    }
                }
                // Handles falling / jumping on to a region
                else if (m_playerPosition.y.value > cameraAtFloor) {
                    // Onto it at once: a jump from a frame below it would end there.
                    m_playerPosition.y.value = cameraAtFloor;
                    jumpmath::stop(m_vertical);
                    m_isGrounded = true;
                }

                // Let the player fall for a bit before disabling jump 
                if (m_playerPosition.y.value > floorY + m_playerHeight.raw() + m_coyoteTimeDistance)
                {
                    m_isGrounded = false;
                    m_playerNavRegion = NAV_NO_REGION;
                }
            }
            else // No Nav Region
            {
                m_isGrounded = false;
            }

            // Clamp movement to region boundaries where walls exist
            if (isPlatform) {
                // Platform regions have no boundary clamping
            }
            else if (walkoffMask != 0) {
                m_navRegions.clampToRegionSelective(m_playerPosition.x.value, m_playerPosition.z.value, m_playerNavRegion);
            }
            else {
                m_navRegions.clampToRegion(m_playerPosition.x.value, m_playerPosition.z.value, m_playerNavRegion);
            }
        }
    }



    gpu.pumpCallbacks();
    uint32_t navmeshEnd = gpu.now();
    uint32_t navmeshTime = navmeshEnd - navmeshStart;
#ifdef PSXSPLASH_PROFILER
    psxsplash::debug::Profiler::getInstance().setSectionTime(psxsplash::debug::PROFILER_NAVMESH, navmeshTime);
#endif

#if PSXSPLASH_FEATURE_AGENTS
    tickAgents();
#endif

    // Only snap camera to player when in player-follow mode and no
    // cutscene is actively controlling the camera. In free camera mode
    // (no nav regions / no PSXPlayer), the camera is driven entirely
    // by cutscenes and Lua. After a cutscene ends in free mode, the
    // camera stays at the last cutscene position.
#if defined(PSXSPLASH_PROFILER)
    // Again after controls, collision, nav and Lua had their go, so the
    // camera follows the pinned pose.
    perfMapPin();
#endif
    if (m_cameraFollowsPlayer && !cutsceneDrivesCamera()) {
        psyqo::Vec3 actorPos;
        psyqo::Vec3 actorRot;
        if (getActorPosition(m_cameraFollowActor, actorPos)) {
            m_currentCamera.SetPosition(static_cast<psyqo::FixedPoint<12>>(actorPos.x),
                                        static_cast<psyqo::FixedPoint<12>>(actorPos.y),
                                        static_cast<psyqo::FixedPoint<12>>(actorPos.z));
        }
        if (getActorRotation(m_cameraFollowActor, actorRot)) {
            m_currentCamera.SetRotation(static_cast<psyqo::Angle>(actorRot.x),
                                        static_cast<psyqo::Angle>(actorRot.y),
                                        static_cast<psyqo::Angle>(actorRot.z));
        }
    }

    // Sounds with a place in the scene, as heard from this frame's camera.
    if (m_startSounds) playStartSounds();
    m_audio.updatePlaced(m_currentCamera);

    // Streamed world regions, then gameplay CD reads (at most one started per
    // frame). After the camera has been placed for this frame: on the first
    // frame of a scene the camera has not moved to the player yet, and streaming
    // from the old position drops regions init just loaded.
#if PSXSPLASH_FEATURE_STREAMING
    {
        auto& cam = m_currentCamera.GetPosition();
        m_worldStreamer.update(cam.x.value, cam.z.value);
    }
    StreamReader::Get().update();
#endif

#if PSXSPLASH_FEATURE_NET
    // Networking: capture our owned state and send it at the net-tick cadence.
    NetworkManager::Get().postTick(*this, m_dt12);
#endif

#if PSXSPLASH_FEATURE_MOVIE
    // Last, so the next flip's chain is the frame that shows it, and the chain
    // running now is the one flip would have waited for anyway.
    if (m_movieTexture.tick(gpu)) fireMovieComplete(m_movieTexture.takeOnComplete(), "ended");
#endif

    // Process pending scene transitions (at end of frame). A movie goes first:
    // Movie.Play then Scene.Load in one frame means the movie, then the scene.
    pollHotReload();
    LuaDebugger::Get().poll();
#if PSXSPLASH_FEATURE_MOVIE
    if (!m_movie.pending())
#endif
    processPendingSceneLoad();

#ifdef PSXSPLASH_PROFILER
    uint32_t frameEnd = gpu.now();
    psxsplash::debug::Profiler::getInstance().endFrame(frameEnd - frameStart);
#if defined(PSXSPLASH_PROFILER)
    // After the frame is closed, so the walk's own output is not measured.
    perfMapFrameEnded();
#endif
#endif
}

void psxsplash::SceneManager::fireTriggerEnter(int16_t luaFileIndex, uint16_t triggerIndex) {
    if (luaFileIndex < 0) return;
    L.OnTriggerEnterScript(luaFileIndex, triggerIndex);
}

void psxsplash::SceneManager::fireTriggerExit(int16_t luaFileIndex, uint16_t triggerIndex) {
    if (luaFileIndex < 0) return;
    L.OnTriggerExitScript(luaFileIndex, triggerIndex);
}

// ============================================================================
// HIT BOX EVENTS AND THE WALKABLE AREA
// ============================================================================

void psxsplash::SceneManager::fireCollision(uint16_t self, uint16_t other, bool begins) {
    GameObject* a = getGameObject(self);
    GameObject* b = getGameObject(other);
    if (!a || !b) return;
    if (begins) {
        L.OnCollision(a, b);
    } else {
        L.OnCollisionEnd(a, b);
    }
}

void psxsplash::SceneManager::fireCollideWithPlayer(uint16_t self) {
    if (GameObject* go = getGameObject(self)) L.OnCollideWithPlayer(go);
}

// onLeaveWalkable: once, when an object that was above a walkable floor no
// longer is. How far below the floor lies does not count.
void psxsplash::SceneManager::checkLeaveWalkable() {
    if (!m_navRegions.isLoaded()) return;
    // An object stands on the floor to within a rounding, or sinks into it a bit.
    const int32_t sunk = m_playerHeight.raw() / 2;
    for (auto* go : m_gameObjects) {
        if (!go || !(go->eventMask & EVENT_ON_LEAVE_WALKABLE) || !go->isActive()) continue;
        const int32_t y = go->position.y.value;
        int32_t floorY;
        const bool over = m_navRegions.findFloorUnder(go->position.x.value, go->position.z.value, y - sunk, y,
                                                      0x40000000, floorY) != NAV_NO_REGION;
        const bool left = !over && go->isOverWalkable();
        go->setOverWalkable(over);
        if (left) L.OnLeaveWalkable(go);
    }
}

// ============================================================================
// INTERACTION SYSTEM
// ============================================================================

void psxsplash::SceneManager::updateLods() {
    const psyqo::Vec3& camera = m_currentCamera.GetPosition();
    for (int i = 0; i < m_lodCount; i++) {
        LodRecord& r = m_lods[i];
        if (r.count == 0) continue;
        GameObject* base = m_gameObjects[r.objects[0]];
        if (base->isActive()) {
            const uint32_t dx = lodmath::gap(camera.x.value, base->aabbMinX, base->aabbMaxX);
            const uint32_t dy = lodmath::gap(camera.y.value, base->aabbMinY, base->aabbMaxY);
            const uint32_t dz = lodmath::gap(camera.z.value, base->aabbMinZ, base->aabbMaxZ);
            r.current = lodmath::pick(r, dx * dx + dy * dy + dz * dz, r.current);
        }
        base->setOtherLod(r.current != 0);
        base->setLodGone(r.current >= r.count);
        for (int v = 1; v < r.count; v++) {
            GameObject* other = m_gameObjects[r.objects[v]];
            const bool drawn = v == r.current && base->isActive() && base->isVisible();
            other->setOtherLod(!drawn);
            if (!drawn) continue;
            // It is where the first version is. Turning an object or scrolling
            // its texture does not mark it as moved.
            other->rotation = base->rotation;
            other->uvOffset = base->uvOffset;
            if (!base->isDynamicMoved()) continue;
            other->position = base->position;
            other->aabbMinX = base->aabbMinX; other->aabbMinY = base->aabbMinY; other->aabbMinZ = base->aabbMinZ;
            other->aabbMaxX = base->aabbMaxX; other->aabbMaxY = base->aabbMaxY; other->aabbMaxZ = base->aabbMaxZ;
            other->setDynamicMoved(true);
        }
    }
}

void psxsplash::SceneManager::updateInteractionSystem() {
    // Tick cooldowns for all interactables
    for (auto* interactable : m_interactables) {
        if (interactable) interactable->update();
    }

    // Player position for distance checks
    psyqo::FixedPoint<12> playerX = static_cast<psyqo::FixedPoint<12>>(m_playerPosition.x);
    psyqo::FixedPoint<12> playerY = static_cast<psyqo::FixedPoint<12>>(m_playerPosition.y);
    psyqo::FixedPoint<12> playerZ = static_cast<psyqo::FixedPoint<12>>(m_playerPosition.z);

    // Player forward direction from Y rotation (for line-of-sight checks)
    psyqo::FixedPoint<12> forwardX = s_interactTrig.sin(playerRotationY);
    psyqo::FixedPoint<12> forwardZ = s_interactTrig.cos(playerRotationY);

    // First pass: find which interactable is closest and in range (for prompt display)
    Interactable* inRange = nullptr;
    uint64_t closestDistSq = ~(uint64_t)0;
    bool insideChanged = false;

    for (auto* interactable : m_interactables) {
        if (!interactable) continue;

        // Off, or on an inactive object: the player is not inside.
        auto* go = getGameObject(interactable->gameObjectIndex);
        if (interactable->isDisabled() || !go || !go->isActive()) {
            insideChanged |= interactable->setInside(false);
            continue;
        }

        // Distance check, summed exactly from the raw values: fp12 squares of
        // scene-sized distances round to zero term by term (interactmath.hh).
        psyqo::FixedPoint<12> dx = playerX - go->position.x;
        psyqo::FixedPoint<12> dy = playerY - go->position.y;
        psyqo::FixedPoint<12> dz = playerZ - go->position.z;
        const bool box = interactable->flags & Interactable::BOX_SHAPE;
        if (box) {
            // From the player to the object's bounds. Up and down it is the
            // whole body that is near them: the position is the eyes.
            const AABB body = playerBox();
            dx.value = interactmath::gapToRange(playerX.value, go->aabbMinX, go->aabbMaxX);
            dz.value = interactmath::gapToRange(playerZ.value, go->aabbMinZ, go->aabbMaxZ);
            dy.value = body.max.y.value < go->aabbMinY   ? body.max.y.value - go->aabbMinY
                       : body.min.y.value > go->aabbMaxY ? body.min.y.value - go->aabbMaxY
                                                         : 0;
        }
        uint64_t distSq = interactmath::distanceSquared(dx.value, dy.value, dz.value);

        bool inside = box ? interactmath::inBoxRange(dx.value, dy.value, dz.value, interactable->radiusSquared.value)
                          : interactmath::inRange(distSq, interactable->radiusSquared.value);
        insideChanged |= interactable->setInside(inside);
        if (!inside) continue;

        // Facing check, in the XZ plane. dx/dz point from the object to the
        // player, so the direction to the object is (-dx, -dz). The object is
        // faced when the angle between it and forward has a cosine of at least
        // facingCosine: dot >= facingCosine * |(dx, dz)|, compared squared to
        // avoid the square root. Done on the raw values in 64 bits, because
        // scene distances are small fractions of a unit and fp12 squares of
        // them round to zero.
        // A box is faced toward its closest point, and from within it always.
        if (interactable->requireLineOfSight() && !(box && dx.value == 0 && dz.value == 0)) {
            int64_t dot = -((int64_t)forwardX.value * dx.value + (int64_t)forwardZ.value * dz.value);
            int64_t lenSq = (int64_t)dx.value * dx.value + (int64_t)dz.value * dz.value;
            int64_t cosine = interactable->facingCosine;
            int64_t dotSq = dot * dot;
            int64_t limitSq = cosine * cosine * lenSq;
            if (cosine >= 0) {
                if (dot <= 0 || dotSq < limitSq) continue;
            } else {
                if (dot < 0 && dotSq > limitSq) continue;
            }
        }

        if (distSq < closestDistSq) {
            inRange = interactable;
            closestDistSq = distSq;
        }
    }

    // Nothing to use until its cooldown ends
    if (inRange && !inRange->canInteract()) inRange = nullptr;
    m_interactTarget = inRange;

    // onInteractEnter / onInteractExit, after the pass: a script may turn
    // interactables on or off.
    if (insideChanged) {
        for (auto* interactable : m_interactables) {
            if (!interactable || !interactable->takeInsideChange()) continue;
            auto* go = getGameObject(interactable->gameObjectIndex);
            if (!go) continue;
            if (!(interactable->flags & Interactable::INSIDE)) {
                L.OnInteractExit(go);
            } else if (interactable->isDisabled() || !go->isActive()) {
                // Turned off by a callback before its own enter
                interactable->flags &= ~Interactable::INSIDE;
            } else {
                L.OnInteractEnter(go);
            }
        }
        if (inRange) {
            auto* go = getGameObject(inRange->gameObjectIndex);
            if (inRange->isDisabled() || !go || !go->isActive()) m_interactTarget = inRange = nullptr;
        }
    }

#if PSXSPLASH_FEATURE_UI
    // Prompt canvas management: show only when in range AND can interact
    int newPromptCanvas = -1;
    if (inRange && inRange->showPrompt() && inRange->promptCanvasName[0] != '\0') {
        newPromptCanvas = m_uiSystem.findCanvas(inRange->promptCanvasName);
    }

    if (newPromptCanvas != s_activePromptCanvas) {
        // Hide old prompt
        if (s_activePromptCanvas >= 0) {
            m_uiSystem.setCanvasVisible(s_activePromptCanvas, false);
        }
        // Show new prompt
        if (newPromptCanvas >= 0) {
            m_uiSystem.setCanvasVisible(newPromptCanvas, true);
        }
        s_activePromptCanvas = newPromptCanvas;
    }
#endif

    if (!inRange) return;

    // Pressed this frame: one of the Interact action's inputs if a script set
    // it, else this interactable's own button.
    uint32_t inputs = playeractions::interactInputs(m_playerBindings, inRange->interactButton);
    if (!(inputs & m_controls[0].getButtonsPressed())) return;

    // Trigger the interaction
    triggerInteraction(getGameObject(inRange->gameObjectIndex));
    inRange->triggerCooldown();
}

void psxsplash::SceneManager::triggerInteraction(GameObject* interactable) {
    if (!interactable) return;
    L.OnInteract(interactable);
}

// ============================================================================
// ENABLE/DISABLE SYSTEM
// ============================================================================

void psxsplash::SceneManager::setObjectActive(GameObject* go, bool active) {
    if (!go) return;

    bool wasActive = go->isActive();
    if (wasActive == active) return;  // No change

    go->setActive(active);

    // Fire appropriate event
    if (active) {
        L.OnEnable(go);
    }
    else {
        L.OnDisable(go);
    }
}

int psxsplash::SceneManager::objectIndexOf(const GameObject* go) const {
    if (!go || m_gameObjects.empty()) return -1;
    // The objects are one contiguous run of the pack, so the index is the
    // pointer difference; the lookup then confirms it really is one of them.
    const ptrdiff_t diff = go - m_gameObjects[0];
    if (diff < 0 || size_t(diff) >= m_gameObjects.size() || m_gameObjects[size_t(diff)] != go) return -1;
    return int(diff);
}

void psxsplash::SceneManager::processEnableDisableEvents() {
    // Process any pending enable/disable flags.
    // Uses raw bit manipulation on flagsAsInt instead of the BitField
    // accessors to avoid a known issue where the BitSpan get/set
    // operations don't behave correctly on the MIPS target.
    for (auto* go : m_gameObjects) {
        if (!go) continue;

        // Bit 1 = pendingEnable
        if (go->flagsAsInt & 0x02) {
            go->flagsAsInt &= ~0x02u;  // clear pending
            if (!(go->flagsAsInt & 0x01)) {  // if not already active
                go->flagsAsInt |= 0x01;  // set active
                L.OnEnable(go);
            }
        }

        // Bit 2 = pendingDisable
        if (go->flagsAsInt & 0x04) {
            go->flagsAsInt &= ~0x04u;  // clear pending
            if (go->flagsAsInt & 0x01) {  // if currently active
                go->setActive(false);
                L.OnDisable(go);
            }
        }
    }
}

psxsplash::SceneManager::AgentRuntimeState* psxsplash::SceneManager::ensureAgent(uint16_t actorId) {
    if (actorId >= m_agentStates.size()) return nullptr;
    auto*& slot = m_agentStates[actorId];
    if (!slot) {
        slot = new AgentRuntimeState{};
        slot->moveSpeed16 = m_defaultAgentMoveSpeed16;
        slot->stopDistance = m_defaultAgentStopDistance;
        slot->targetActorId = 0xFFFF;
    }
    return slot;
}

void psxsplash::SceneManager::freeAgentStates() {
    for (auto* agent : m_agentStates) delete agent;
    eastl::vector<AgentRuntimeState*> tmp;
    tmp.swap(m_agentStates);
}

#if PSXSPLASH_FEATURE_AGENTS
void psxsplash::SceneManager::initializeAgentStates(const SplashpackSceneSetup& sceneSetup) {
    freeAgentStates();
    m_agentStates.resize(getActorCount(), nullptr);
    m_defaultAgentMoveSpeed16 = sceneSetup.moveSpeed16;
    m_defaultAgentStopDistance.value = 64;

    if (auto* playerAgent = ensureAgent(PLAYER_ACTOR_ID)) {
        playerAgent->flags = AGENT_FLAG_REGISTERED | AGENT_FLAG_ENABLED;
        playerAgent->moveSpeed16 = sceneSetup.moveSpeed16;
    }

    // Walk through agents and their trailing waypoints together
    const int32_t* waypointCursor = sceneSetup.agentWaypointData;

    for (auto* cfg : sceneSetup.agents) {
        if (!cfg) continue;
        uint16_t actorId = static_cast<uint16_t>(cfg->gameObjectIndex + 1);
        if (actorId >= m_agentStates.size()) {
            // Still advance waypoint cursor even if agent is out of range
            if (waypointCursor) waypointCursor += cfg->waypointCount * 3;
            continue;
        }

        auto& agent = *ensureAgent(actorId);
        agent.flags |= AGENT_FLAG_REGISTERED;
        if (cfg->flags & 0x01) agent.flags |= AGENT_FLAG_ENABLED;
        if (cfg->flags & 0x02) agent.flags |= AGENT_FLAG_HAS_VISION;
        if (cfg->flags & 0x04) agent.flags |= AGENT_FLAG_HAS_HEARING;
        if (cfg->flags & 0x08) agent.flags |= AGENT_FLAG_HAS_PATROL;

        agent.moveSpeed16        = movemath::speed16(cfg->moveSpeed, cfg->moveSpeed16);
        if (agent.moveSpeed16 == 0) agent.moveSpeed16 = m_defaultAgentMoveSpeed16;
        agent.stopDistance.value = cfg->stopDistance != 0 ? cfg->stopDistance : m_defaultAgentStopDistance.value;
        agent.visionRange.value  = cfg->visionRange;
        agent.visionCosAngle     = cfg->visionCosAngle;
        agent.hearingRange.value = cfg->hearingRange;
        agent.alertTimeoutFrames = cfg->alertTimeout;
        agent.visionRegionDepth  = cfg->visionRegionDepth;

        for (int s = 0; s < AGENT_STATE_COUNT; ++s)
            agent.stateAnimClip[s] = cfg->stateAnimClip[s];

        // Copy patrol waypoints from splashpack data
        agent.waypointCount = cfg->waypointCount < 8 ? cfg->waypointCount : 8;
        if (waypointCursor) {
            for (uint8_t w = 0; w < agent.waypointCount; ++w) {
                agent.waypoints[w].x.value = waypointCursor[w * 3 + 0];
                agent.waypoints[w].y.value = waypointCursor[w * 3 + 1];
                agent.waypoints[w].z.value = waypointCursor[w * 3 + 2];
            }
            waypointCursor += cfg->waypointCount * 3;
        }
    }
}

void psxsplash::SceneManager::tickAgents() {
    if (!m_navRegions.isLoaded() || m_agentStates.empty()) return;

    for (uint16_t actorId = 0; actorId < m_agentStates.size(); ++actorId) {
        auto* agentPtr = m_agentStates[actorId];
        if (!agentPtr) continue;
        auto& agent = *agentPtr;
        if ((agent.flags & (AGENT_FLAG_REGISTERED | AGENT_FLAG_ENABLED)) !=
            (AGENT_FLAG_REGISTERED | AGENT_FLAG_ENABLED)) {
            continue;
        }
        if (!isValidActor(actorId)) continue;
        // Don't run agent AI on the player while any controller drives it.
        if (actorId == PLAYER_ACTOR_ID && playerDrivenByController()) continue;

        // Tick state timer
        if (agent.stateTimer < 0xFFFF) ++agent.stateTimer;

        // Vision + hearing checks (throttled)
        tickAgentVisionHearing(actorId, agent);

        // State machine: may update movement target or flags
        tickAgentStateMachine(actorId, agent);

        // ----- Movement update (only when MOVING flag set) -----
        if ((agent.flags & AGENT_FLAG_MOVING) == 0) continue;

        if (agent.flags & AGENT_FLAG_TARGET_ACTOR) {
            if (!isValidActor(agent.targetActorId) || !getActorPosition(agent.targetActorId, agent.targetPosition)) {
                stopActor(actorId);
                continue;
            }
            if (agent.repathCounter == 0) {
                if (!rebuildAgentPath(actorId, agent)) {
                    stopActor(actorId);
                    continue;
                }
                agent.repathCounter = AGENT_REPATH_INTERVAL;
            } else {
                --agent.repathCounter;
            }
        } else if (agent.path.stepCount <= 0 && !rebuildAgentPath(actorId, agent)) {
            stopActor(actorId);
            continue;
        }

        psyqo::Vec3 actorPosition;
        psyqo::Vec3 waypoint;
        if (!getActorPosition(actorId, actorPosition) || !getAgentWaypoint(actorId, agent, waypoint)) {
            stopActor(actorId);
            continue;
        }

        int32_t dx = waypoint.x.value - actorPosition.x.value;
        int32_t dz = waypoint.z.value - actorPosition.z.value;
        int32_t adx = dx < 0 ? -dx : dx;
        int32_t adz = dz < 0 ? -dz : dz;
        int32_t distance = adx > adz ? adx : adz;
        int32_t stopDistance = agent.stopDistance.value;

        if (agent.flags & AGENT_FLAG_TARGET_ACTOR) {
            agentmath::trackSeparation(
                agent.targetArrived,
                agentmath::xzDistance(agent.targetPosition.x.value - actorPosition.x.value,
                                      agent.targetPosition.z.value - actorPosition.z.value),
                stopDistance);
        }

        if (distance <= stopDistance) {
            if (agent.currentPathIndex > 0 && agent.currentPathIndex < agent.path.stepCount - 1) {
                ++agent.currentPathIndex;
            } else if (agent.flags & AGENT_FLAG_TARGET_ACTOR) {
                // Parked at the actor it follows: it keeps following, and
                // onTargetReached fires once per arrival (agentmath.hh).
                if (agent.currentState != AGENT_STATE_FLEE && agentmath::arrive(agent.targetArrived)) {
                    GameObject* go = getActorGameObject(actorId);
                    if (go) L.OnAgentTargetReached(go);
                }
            } else {
                // Reached final position
                if (agent.currentState == AGENT_STATE_PATROL) {
                    // Advance patrol
                    uint8_t prevWp = agent.waypointIndex;
                    agent.waypointIndex = static_cast<uint8_t>((agent.waypointIndex + 1) % agent.waypointCount);
                    GameObject* go = getActorGameObject(actorId);
                    if (go) L.OnAgentPatrolPoint(go, prevWp);
                    // Start moving to next waypoint
                    if (agent.waypointCount > 0) {
                        agent.targetPosition = agent.waypoints[agent.waypointIndex];
                        agent.path.stepCount = 0;
                        agent.currentPathIndex = 0;
                        agent.repathCounter = 0;
                    }
                } else if (agent.currentState != AGENT_STATE_FLEE) {
                    // Every position goal but a patrol point (onPatrolPoint):
                    // Agent.MoveTo in any state, Seek, Wander and Investigate.
                    // Stop first so a callback that sets a new goal keeps it.
                    stopActor(actorId);
                    GameObject* go = getActorGameObject(actorId);
                    if (go) L.OnAgentTargetReached(go);
                } else {
                    stopActor(actorId);
                }
            }
            continue;
        }

        // FLEE: invert movement direction
        if (agent.currentState == AGENT_STATE_FLEE) {
            dx = -dx;
            dz = -dz;
        }

        int32_t moveX;
        int32_t moveZ;
        agentmath::step(dx, dz, agent.moveSpeed16, m_dt12, agent.carryX, agent.carryZ, moveX, moveZ);

        int32_t newX = actorPosition.x.value + moveX;
        int32_t newZ = actorPosition.z.value + moveZ;
        int32_t newY = actorPosition.y.value;

        uint16_t currentRegion = getActorNavRegion(actorId);
        uint16_t nextRegion = m_navRegions.findRegionClosest(newX, actorPosition.y.value, newZ);
        if (nextRegion == NAV_NO_REGION) {
            if (currentRegion != NAV_NO_REGION) {
                m_navRegions.clampToRegion(newX, newZ, currentRegion);
                nextRegion = currentRegion;
            }
        }

        if (nextRegion != NAV_NO_REGION) {
            int32_t floorY = m_navRegions.getFloorY(newX, newZ, nextRegion);
            newY = (actorId == PLAYER_ACTOR_ID) ? (floorY - m_playerHeight.raw()) : floorY;
        }

        psyqo::Vec3 newPosition;
        newPosition.x.value = newX;
        newPosition.y.value = newY;
        newPosition.z.value = newZ;
        setActorPosition(actorId, newPosition);

        psyqo::Vec3 newRotation;
        if (getActorRotation(actorId, newRotation)) {
            psyqo::Angle facing = s_fastAtan2(dx, dz);
            newRotation.y = static_cast<psyqo::FixedPoint<12>>(facing);
            setActorRotation(actorId, newRotation);
        }

        if (actorId == PLAYER_ACTOR_ID) {
            jumpmath::stop(m_vertical);
            m_isGrounded = true;
        }
    }
}
#endif

// ============================================================================
// PLAYER
// ============================================================================

psyqo::Vec3& psxsplash::SceneManager::getPlayerPosition() {
    return m_playerPosition;
}

void psxsplash::SceneManager::setPlayerPosition(psyqo::FixedPoint<12> x, psyqo::FixedPoint<12> y, psyqo::FixedPoint<12> z) {
    m_playerPosition.x = x;
    m_playerPosition.y = y;
    m_playerPosition.z = z;

    if (m_navRegions.isLoaded())
    {
        m_playerNavRegion = m_navRegions.findRegionClosest(x.value, y.value, z.value);
    }
}

psyqo::Vec3 psxsplash::SceneManager::getPlayerRotation() {
    psyqo::Vec3 playerRot;

    playerRot.x = (psyqo::FixedPoint<12>)playerRotationX;
    playerRot.y = (psyqo::FixedPoint<12>)playerRotationY;
    playerRot.z = (psyqo::FixedPoint<12>)playerRotationZ;

    return playerRot;
}

bool psxsplash::SceneManager::getPlayerMoveDirection(psyqo::Angle& yaw) const {
    if (!m_playerWalkX && !m_playerWalkY) return false;
    yaw = m_playerWalkYaw + psyqo::atan2(m_playerWalkX, -m_playerWalkY);
    yaw.value = ((yaw.value + 1024) & 2047) - 1024;  // -1 up to 1
    return true;
}

bool psxsplash::SceneManager::isPlayerGrounded() const {
    if (!m_navRegions.isLoaded()) return true;  // nothing falls
    if (!m_isGrounded || m_playerNavRegion == NAV_NO_REGION) return false;
    // Walking downhill leaves the feet a little above the floor.
    const int32_t floorY = m_navRegions.getFloorY(m_playerPosition.x.value, m_playerPosition.z.value, m_playerNavRegion);
    return m_playerPosition.y.value + m_playerHeight.raw() >= floorY - m_playerHeight.raw() / 4;
}

void psxsplash::SceneManager::setPlayerVerticalSpeed(int32_t upPerSec) {
    if (!m_navRegions.isLoaded()) return;
    // What a jump velocity can be: jumpmath::step is 32-bit.
    constexpr int32_t MOST = 0xffff;
    jumpmath::launch(m_vertical, upPerSec > MOST ? MOST : upPerSec < -MOST ? -MOST : upPerSec);
    if (upPerSec > 0) m_isGrounded = false;
}

void psxsplash::SceneManager::setPlayerRotation(psyqo::FixedPoint<12> x, psyqo::FixedPoint<12> y, psyqo::FixedPoint<12> z) {
    playerRotationX = (psyqo::FixedPoint<10>)x;
    playerRotationY = (psyqo::FixedPoint<10>)y;
    playerRotationZ = (psyqo::FixedPoint<10>)z;
}

// ============================================================================
// SCENE LOADING
// ============================================================================

void psxsplash::SceneManager::requestSceneLoad(int sceneIndex) {
    m_pendingSceneIndex = sceneIndex;
}

bool psxsplash::SceneManager::readHotReloadTag(uint8_t* tag, uint8_t& len) {
    // A host file beside the image; there is none unless it is read over PCdrv.
    int size = 0;
    uint8_t* data = FileLoader::Get().loadHostFile("reload.flag", size);
    if (!data) return false;
    len = size > HOT_RELOAD_TAG_MAX ? HOT_RELOAD_TAG_MAX : (size < 0 ? 0 : (uint8_t)size);
    for (int i = 0; i < len; i++) tag[i] = data[i];
    FileLoader::Get().FreeFile(data);
    return true;
}

void psxsplash::SceneManager::pollHotReload() {
    if (!m_hotReloadWatch || m_pendingSceneIndex >= 0) return;
    if (m_hotReloadCountdown > 0) {
        m_hotReloadCountdown--;
        return;
    }
    m_hotReloadCountdown = HOT_RELOAD_PERIOD;
    uint8_t tag[HOT_RELOAD_TAG_MAX];
    uint8_t len = 0;
    if (!readHotReloadTag(tag, len)) return;
    bool same = len == m_hotReloadTagLen;
    for (int i = 0; same && i < len; i++) same = tag[i] == m_hotReloadTag[i];
    if (same) return;
    m_hotReloadTagLen = len;
    for (int i = 0; i < len; i++) m_hotReloadTag[i] = tag[i];
    m_hotReloadKeepPose = true;
    m_hotReloadIndex = true;
    m_pendingSceneIndex = m_currentSceneIndex;
}

void psxsplash::SceneManager::processPendingSceneLoad() {
    if (m_pendingSceneIndex < 0) return;

    int targetIndex = m_pendingSceneIndex;
    m_pendingSceneIndex = -1;

    auto& gpu = Renderer::GetInstance().getGPU();
    loadScene(gpu, targetIndex, /*isFirstScene=*/false);
}

// CD-DA music keeps a CDRomDevice action active for the entire track (the
// drive reports position and the end-of-track IRQ through it).  While that
// action is pending, any blocking data read aborts with "readSectorsBlocking
// called with pending action".  So the drive must be brought to idle before
// loading any scene files or starting a movie - for a scene load this must
// happen before the loading-screen read.
//
// Getting there safely is fiddly.  The device exposes only isIdle()
// (state == 0), and psyqo's stopCDDA() accepts ONLY the steady PLAYING
// state (100): calling it during CD-DA's startup handshake, or while a
// pause/stop the scene's own Lua already issued is still draining, aborts
// with "stopCDDA called while not playing".  And MusicManager::isPlayingCDDA()
// can't be trusted alone: it's set from a deferred callback, so it lags the
// hardware.  So do it in two phases:
//   1. Pump until the drive settles into a definite state - either idle
//      (a startup that failed, or an in-flight pause/stop that finished) or
//      steady playback.  isPlayingCDDA() flips true from the callback that
//      fires exactly when the PLAYING state is entered, so it is a reliable
//      "safe to stop now" signal; combined with !isIdle() it means state==100.
//   2. If it settled on playing, stop it and drain back to idle.
void psxsplash::SceneManager::settleDrive(psyqo::GPU& gpu) {
    // A looping track (or a play queued behind one) must not start again from
    // MusicManager::tick() once the drive is handed over.
    m_music.cancelLoop();
    // The drive CD-DA plays on, null when there is none (see getCDDADevice).
    psyqo::CDRomDevice* cdrom = FileLoaderArchive::Get().getCDDADevice();
    if (!cdrom) return;
    while (!cdrom->isIdle() && !m_music.isPlayingCDDA()) {
        gpu.pumpCallbacks();
    }
    if (!cdrom->isIdle()) {
        m_music.stopCDDA();
        while (!cdrom->isIdle()) {
            gpu.pumpCallbacks();
        }
    }
}

#if PSXSPLASH_FEATURE_MUSIC
void psxsplash::SceneManager::serviceSong(psyqo::GPU& gpu) {
    SongPlayer& player = SongPlayer::Get();
    const SongPlayer::Request request = player.pending();
    if (request == SongPlayer::Request::None) return;
    player.clearRequest();
    if (request == SongPlayer::Request::Stop) {
        player.stop(m_audio);
        return;
    }
    // Gameplay reads finish first, and a CD track gives the drive up: a song replaces it.
#if PSXSPLASH_FEATURE_STREAMING
    while (StreamReader::Get().busy()) {
        StreamReader::Get().update();
        gpu.pumpCallbacks();
    }
#endif
    CDRomHelper::WakeDrive();
    settleDrive(gpu);
    player.start(player.requested(), m_audio);
    CDRomHelper::SilenceDrive();
}
#endif

#if PSXSPLASH_FEATURE_MOVIE
void psxsplash::SceneManager::startMovie(psyqo::GPU& gpu) {
    const MoviePlayer::Request& request = m_movie.takeRequest();
    // Movies stream off the drive. Over PCdrv with no movie disc in it there is
    // none, and they fail there before anything of the scene is touched.
    if (!FileLoaderArchive::Get().getMovieDevice()) {
        finishMovie(gpu, MoviePlayer::Result::FAILED);
        return;
    }
    // Gameplay reads and CD music have to let go of the drive first. A scene that
    // stays keeps what it queued: its streamer is waiting on those reads.
#if PSXSPLASH_FEATURE_STREAMING
    if (request.thenScene >= 0) {
        StreamReader::Get().drain();
    } else {
        while (StreamReader::Get().busy()) {
            StreamReader::Get().update();
            gpu.pumpCallbacks();
        }
    }
#endif
    CDRomHelper::WakeDrive();
    settleDrive(gpu);
    m_audio.stopAll();

    // Then-a-scene: the scene goes now, so the movie fits with one of any size.
    // Its replacement loads as a first scene would, with nothing left to clear.
    if (request.thenScene >= 0) {
        clearScene();
        if (m_currentSceneData) {
            FileLoader::Get().FreeFile(m_currentSceneData);
            m_currentSceneData = nullptr;
        }
    }

    // StrPlayer shows 320x240 from the two buffers at y 0 and 256. A 640x480
    // scene's one buffer covers both, so its movies play at 320x240 (an overlay
    // on black, as the scene's picture does not fit) and finishMovie puts the
    // scene's mode back. A movie behind the scene goes to a UI image, not the
    // screen, so the scene keeps its mode.
    if (currentScreen().interlaced && !request.behind()) {
        if (request.thenScene < 0) m_movieSceneVideoMode = VIDEO_MODE_640x480I;
        Renderer::GetInstance().SetVideoMode(VIDEO_MODE_320x240);
    }

    if (m_movie.start(gpu, m_controls[0])) return;
    finishMovie(gpu, MoviePlayer::Result::FAILED);
}

bool psxsplash::SceneManager::playMovieOn(const char* name, const GameObject* target,
                                          const MovieTexture::Options& options) {
    // Movies are a disc's (see startMovie).
    if (!FileLoaderArchive::Get().getMovieDevice()) return false;
    // Lua runs with the drive's interrupts off (SilenceDrive), and the read needs them.
    CDRomHelper::WakeDrive();
    const bool playing = m_movieTexture.play(name, target, options);
    CDRomHelper::SilenceDrive();
    return playing;
}

bool psxsplash::SceneManager::playMovieOnImage(const char* name, int element, const MovieTexture::Options& options) {
#if PSXSPLASH_FEATURE_UI
    if (!FileLoaderArchive::Get().getMovieDevice()) return false;
    const UIImageData* image = m_uiSystem.getImageData(element);
    if (!image || image->bitDepth != 2) {
        printf("Movie %s: the target needs a 16-bit image\n", name);
        return false;
    }
    CDRomHelper::WakeDrive();
    const bool playing =
        m_movieTexture.play(name, int16_t(image->texpageX * 64 + image->u0), int16_t(image->texpageY * 256 + image->v0),
                            (image->u1 - image->u0 + 8u) & ~15u, (image->v1 - image->v0 + 8u) & ~15u, options);
    CDRomHelper::SilenceDrive();
    return playing;
#else
    return false;
#endif
}

bool psxsplash::SceneManager::setMovieBehind(int element, MoviePlayer::Request& request) {
#if PSXSPLASH_FEATURE_UI
    const UIImageData* image = m_uiSystem.getImageData(element);
    if (!image || image->bitDepth != 2) {
        printf("Movie %s: behind needs a 16-bit image\n", request.name);
        return false;
    }
    request.vramX = int16_t(image->texpageX * 64 + image->u0);
    request.vramY = int16_t(image->texpageY * 256 + image->v0);
    request.vramWidth = uint16_t((image->u1 - image->u0 + 8u) & ~15u);
    request.vramHeight = uint16_t((image->v1 - image->v0 + 8u) & ~15u);
    m_uiSystem.setBehindScene(element, true);
    return true;
#else
    return false;
#endif
}

void psxsplash::SceneManager::stopMovieOn() {
    m_movieTexture.stop();
    const int ref = m_movieTexture.takeOnComplete();
    if (ref != MovieTexture::c_noRef) luaL_unref(L.getState().getState(), LUA_REGISTRYINDEX, ref);
}

bool psxsplash::SceneManager::tickMovie(psyqo::GPU& gpu) {
    if (m_movie.pending()) {
        // A frame after the one that asked, with its chain out: the player's first
        // upload must not meet that chain, nor a 24-bit display show its picture.
        gpu.waitChainIdle();
        startMovie(gpu);
        return true;
    }
    if (!m_movie.playing()) return false;
    MoviePlayer::Result result;
    bool ended = m_movie.frame(m_controls[0], result);
    // A Movie.Stop in its onUpdate ends it on the picture the script saw.
    if (!ended && updateMovie()) ended = m_movie.frame(m_controls[0], result);
    if (ended) finishMovie(gpu, result);
    // Behind the scene the game goes on, a frame of it for each of the movie's.
    return !m_movie.request().behind();
}

// The movie's onUpdate, with the pad's states brought up to date for it: the
// scene's own tick does that behind the scene, and nothing does in front of it.
bool psxsplash::SceneManager::updateMovie() {
    const int ref = m_movie.request().onUpdate;
    if (ref == MoviePlayer::c_noRef) return false;
    if (!m_movie.request().behind()) {
        for (auto& c : m_controls) c.UpdateButtonStates();
    }
    psyqo::Lua lua(L.getState().getState());
    lua.rawGetI(LUA_REGISTRYINDEX, ref);
    if (lua.isFunction(-1)) {
        lua.pushNumber(static_cast<lua_Number>(m_movie.framesShown()));
        if (lua.pcall(1, 0) != LUA_OK) {
            printf("Lua error: %s\n", lua.toString(-1));
            lua.pop();
        }
    } else {
        lua.pop();
    }
    return m_movie.stopAsked();
}

void psxsplash::SceneManager::finishMovie(psyqo::GPU& gpu, MoviePlayer::Result result) {
    const MoviePlayer::Request& request = m_movie.request();
    // Before onComplete, which may queue the next movie in its place.
    if (request.onUpdate != MoviePlayer::c_noRef) luaL_unref(L.getState().getState(), LUA_REGISTRYINDEX, request.onUpdate);
    m_movie.releaseSubtitles();
    // The game's tick did not run while a movie in front of it played: the button that skipped it is
    // no press now. Behind the scene the game ran and read its own presses.
    // Each pad is set before it settles, in case the movie ends before the first game tick.
    if (!request.behind()) {
        for (int i = 0; i < inputmap::MAX_PLAYERS; i++) {
            m_controls[i].setPlayer(i + 1);
            m_controls[i].SettleButtons();
        }
    }
    // Without a drive startMovie left the scene alone, and it stays.
    psyqo::CDRomDevice* cdrom = FileLoaderArchive::Get().getMovieDevice();
    if (cdrom && request.thenScene >= 0) {
        m_movie.restoreDisplay();
        m_movieSceneVideoMode = VIDEO_MODE_320x240;
        loadScene(gpu, request.thenScene, /*isFirstScene=*/true);
        return;
    }
    CDRomHelper::SilenceDrive();
    m_lastFrameTime = 0;  // the movie's length is not a frame's

    fireMovieComplete(request.onComplete, result == MoviePlayer::Result::ENDED     ? "ended"
                                          : result == MoviePlayer::Result::SKIPPED ? "skipped"
                                          : result == MoviePlayer::Result::STOPPED ? "stopped"
                                                                                   : "failed",
                      int(m_movie.lastShown()), int(m_movie.lastDropped()));
    // Its last picture stays up for a movie onComplete queued; otherwise the game's display comes back.
    if (!m_movie.pending()) {
        m_movie.restoreDisplay();
        if (m_movieSceneVideoMode != VIDEO_MODE_320x240) {
            Renderer::GetInstance().SetVideoMode(m_movieSceneVideoMode);
            m_movieSceneVideoMode = VIDEO_MODE_320x240;
        }
    }
}

int psxsplash::SceneManager::readSpeed() {
    // 0 when there is no drive to play movies from.
    psyqo::CDRomDevice* cdrom = FileLoaderArchive::Get().getMovieDevice();
    return cdrom ? (cdrom->isDoubleSpeed() ? 2 : 1) : 0;
}

void psxsplash::SceneManager::fireMovieComplete(int ref, const char* result, int shown, int dropped) {
    if (ref == MoviePlayer::c_noRef) return;
    lua_State* state = L.getState().getState();
    psyqo::Lua lua(state);
    lua.rawGetI(LUA_REGISTRYINDEX, ref);
    if (lua.isFunction(-1)) {
        lua.push(result);
        int args = 1;
        if (shown >= 0) {
            lua.pushNumber(static_cast<lua_Number>(shown));
            lua.pushNumber(static_cast<lua_Number>(dropped));
            args = 3;
        }
        if (lua.pcall(args, 0) != LUA_OK) {
            printf("Lua error: %s\n", lua.toString(-1));
            lua.pop();
        }
    } else {
        lua.pop();
    }
    luaL_unref(state, LUA_REGISTRYINDEX, ref);
}
#endif

void psxsplash::SceneManager::loadScene(psyqo::GPU& gpu, int sceneIndex, bool isFirstScene) {
#if PSXSPLASH_FEATURE_MOVIE
    // A movie behind the scene goes with it, before the drive is settled. Its image and its
    // onComplete are the scene's, and onComplete does not run while the scene is torn down.
    if (m_movie.playing() && m_movie.request().behind()) {
        for (const int ref : {m_movie.request().onComplete, m_movie.request().onUpdate}) {
            if (ref != MoviePlayer::c_noRef) luaL_unref(L.getState().getState(), LUA_REGISTRYINDEX, ref);
        }
        m_movie.abandon();
    }
#endif
    // Finish or drop gameplay stream reads while the scene that owns their
    // buffers is still alive; the blocking loads below need an idle drive.
#if PSXSPLASH_FEATURE_STREAMING
    StreamReader::Get().drain();
#endif

    // Restore CD-ROM controller and CPU IRQ state for file loading.
    CDRomHelper::WakeDrive();

    // The per-scene Lua VM (which owns music state) is torn down in clearScene()
    // and the next scene restarts its own track, so a full stop is correct.
    settleDrive(gpu);

    // A hot reload: the host rewrote the image, so every entry may have moved.
    if (m_hotReloadIndex) {
        m_hotReloadIndex = false;
        FileLoaderArchive::Get().reloadIndex();
    }

    // Loading runs at 320x240: the loading screen draws into the two 320x240
    // buffers, and a 320x240 scene's textures are uploaded where a 640x480
    // buffer would be shown. InitializeScene switches to the scene's own mode.
    if (!isFirstScene) Renderer::GetInstance().SetVideoMode(VIDEO_MODE_320x240);
    Renderer::ClearFramebuffers(gpu);

    LoadingScreen loading;
    if (s_font) {
        // The editor's strings library keeps the language there, from 1. Before it
        // ran, and that is before the first scene, there is none.
        if (loading.load(gpu, *s_font, sceneIndex, LuaAPI::PersistNumber("__strings_lang", 1))) {
            loading.renderInitialAndFree(gpu);
        }
    }

    if (!isFirstScene) {
        // Tear down EVERYTHING in the current scene first -
        // Lua VM, vector backing storage, audio.  This returns as much
        // heap memory as possible before any new allocation.
        clearScene();

        // Free old splashpack data BEFORE loading the new one.
        // This avoids having both scene buffers in the heap simultaneously.
        // The cycler reads its base words out of that buffer.
        m_paletteCycler.clear();
        Renderer::GetInstance().SetPaletteCycler(nullptr);
        if (m_currentSceneData) {
            FileLoader::Get().FreeFile(m_currentSceneData);
            m_currentSceneData = nullptr;
            m_currentSceneSize = 0;
        }
    }
#if PSXSPLASH_FEATURE_MUSIC
    SongPlayer::Get().compact();
#endif

    if (loading.isActive()) loading.updateProgress(gpu, 10);


    {
        char vramFilename[32];
        FileLoader::BuildVramFilename(sceneIndex, vramFilename, sizeof(vramFilename));
        int vramSize = 0;
        uint8_t* vramData = FileLoader::Get().LoadFileSync(vramFilename, vramSize);
        if (vramData) {
            uploadVramData(vramData, vramSize);
            FileLoader::Get().FreeFile(vramData);
        }
    }

    if (loading.isActive()) loading.updateProgress(gpu, 20);

    // -- Step 2: Load SPU data, upload to SPU RAM, free buffer --
    //
    // The position of this block is load-bearing in BOTH directions, and moving
    // it either way produces a bug that looks nothing like a misplaced upload.
    //
    // It must come AFTER m_audio.init(), which does two unrelated jobs - it
    // programs the SPU, and it empties the clip table:
    //
    //     m_nextAddr = SPU_RAM_START;
    //     for (i) m_clips[i].loaded = false;
    //
    // An init() after the upload marks every clip UNLOADED one call after it was
    // loaded, and the failure is near-undiagnosable: clip NAMES and clip SAMPLES
    // live in two independent tables, so m_audioClipNames stays intact, every
    // Audio.Find resolves and every "is that clip on the disc" check passes,
    // while Audio.Play hits !m_clips[i].loaded and returns -1 in silence.
    //
    // It must also come BEFORE CDRomHelper::SilenceDrive() below, because this
    // is a CD-ROM READ. SilenceDrive sets CDRom::CauseMask = 0, so the drive
    // controller stops asserting its IRQ line entirely; psyqo's BlockingAction
    // destructor then spins on `while (device->m_state != 0)` waiting for a
    // completion IRQ that can no longer arrive, and the console hangs on a black
    // screen with nothing in the log. Worse, by then the title screen's
    // onSceneCreationEnd has already started CD-DA, so the read can instead trip
    // "readSectorsBlocking called with pending action".
    //
    // In short: after m_audio.init(), before SilenceDrive(), before Lua runs.
    m_audio.init();
    {
        char spuFilename[32];
        FileLoader::BuildSpuFilename(sceneIndex, spuFilename, sizeof(spuFilename));
        int spuSize = 0;
        uint8_t* spuData = FileLoader::Get().LoadFileSync(spuFilename, spuSize);
        if (spuData) {
            uploadSpuData(spuData, spuSize);
            FileLoader::Get().FreeFile(spuData);
        }
    }

    if (loading.isActive()) loading.updateProgress(gpu, 25);

    // -- Step 3: Load splashpack (live data only, stays resident) --
    char filename[32];
    FileLoader::BuildSceneFilename(sceneIndex, filename, sizeof(filename));

    int fileSize = 0;
    uint8_t* newData = nullptr;

    if (loading.isActive()) {
        struct Ctx { LoadingScreen* ls; psyqo::GPU* gpu; };
        Ctx ctx{ &loading, &gpu };
        FileLoader::LoadProgressInfo progress{
            [](uint8_t pct, void* ud) {
                auto* c = static_cast<Ctx*>(ud);
                c->ls->updateProgress(*c->gpu, pct);
            },
            &ctx, 25, 35
        };
        newData = FileLoader::Get().LoadFileSyncWithProgress(
            filename, fileSize, &progress);
    }
    else {
        newData = FileLoader::Get().LoadFileSync(filename, fileSize);
    }

    if (!newData) {
        return;
    }

    if (loading.isActive()) loading.updateProgress(gpu, 35);

#ifdef PSXSPLASH_STREAM_SELFTEST
    // Before SilenceDrive (the lookup is a blocking read) and before parsing.
    StreamSelfTest::Start(filename, newData, fileSize);
#endif

    // Stop the CD-ROM motor and mask all interrupts for gameplay.
    CDRomHelper::SilenceDrive();

    // A hot reload keeps the player where they stand; anything else starts
    // the scene from its spawn point.
    const bool keepPose = m_hotReloadKeepPose && sceneIndex == m_currentSceneIndex;
    m_hotReloadKeepPose = false;
    psyqo::Vec3 keptPosition = m_playerPosition;
    psyqo::Angle keptRotX = playerRotationX, keptRotY = playerRotationY, keptRotZ = playerRotationZ;

    m_currentSceneData = newData;
    m_currentSceneSize = uint32_t(fileSize);
    m_currentSceneIndex = sceneIndex;

    // Initialize with new data (creates fresh Lua VM inside).
    // Audio is already uploaded by this point - see Step 2 above.
    InitializeScene(newData, loading.isActive() ? &loading : nullptr);

    if (keepPose) {
        m_playerPosition = keptPosition;
        playerRotationX = keptRotX;
        playerRotationY = keptRotY;
        playerRotationZ = keptRotZ;
    }
    if (isFirstScene) m_hotReloadWatch = readHotReloadTag(m_hotReloadTag, m_hotReloadTagLen);
#if defined(PSXSPLASH_PROFILER)
    perfMapSceneStart(isFirstScene);
#endif
}

// ============================================================================
// VRAM DATA UPLOAD (v20+ separate .vram file)
// ============================================================================
// Format: 'V' 'R' atlasCount(u16) clutCount(u16) fontCount(u8) pad(u8)
//         Per-atlas: vramX(u16) vramY(u16) width(u16) height(u16) + pixel data + align4
//         Per-CLUT: clutPackingX(u16) clutPackingY(u16) length(u16) pad(u16) + data + align4
//         Per-font: glyphW(u8) glyphH(u8) vramX(u16) vramY(u16) textureH(u16)
//                   dataSize(u32) + pixel data [+ 16-entry palette] + align4

void psxsplash::SceneManager::uploadVramData(uint8_t* vramData, int vramSize) {
    if (!vramData || vramSize < 8) return;

    uint8_t* ptr = vramData;

    // Header
    // Skip magic 'V','R'
    ptr += 2;
    uint16_t atlasCount = *reinterpret_cast<uint16_t*>(ptr); ptr += 2;
    uint16_t clutCount = *reinterpret_cast<uint16_t*>(ptr); ptr += 2;
    uint8_t  fontCount = *ptr++;
    ptr++; // pad

    auto& renderer = Renderer::GetInstance();

    //printf("atlastCount: %d \n", atlasCount);

    // Upload texture atlases
    for (uint16_t i = 0; i < atlasCount; i++) {
        uint16_t vramX = *reinterpret_cast<uint16_t*>(ptr); ptr += 2;
        uint16_t vramY = *reinterpret_cast<uint16_t*>(ptr); ptr += 2;
        uint16_t width = *reinterpret_cast<uint16_t*>(ptr); ptr += 2;
        uint16_t height = *reinterpret_cast<uint16_t*>(ptr); ptr += 2;

        //printf("atlas index: %d, x: %d, y: %d, w: %d, h: %d \n", i, vramX, vramY, width, height);

        uint32_t pixelBytes = (uint32_t)width * height * 2;
        renderer.VramUpload(reinterpret_cast<uint16_t*>(ptr), vramX, vramY, width, height);
        ptr += pixelBytes;

        // Align to 4 bytes
        uintptr_t addr = reinterpret_cast<uintptr_t>(ptr);
        ptr = reinterpret_cast<uint8_t*>((addr + 3) & ~3);
    }

    // Upload CLUTs
    for (uint16_t i = 0; i < clutCount; i++) {
        uint16_t clutPackingX = *reinterpret_cast<uint16_t*>(ptr); ptr += 2;
        uint16_t clutPackingY = *reinterpret_cast<uint16_t*>(ptr); ptr += 2;
        uint16_t length = *reinterpret_cast<uint16_t*>(ptr); ptr += 2;
        ptr += 2; // pad

        renderer.VramUpload(reinterpret_cast<uint16_t*>(ptr),
            clutPackingX * 16, clutPackingY, length, 1);
        ptr += (uint32_t)length * 2;

        // Align to 4 bytes
        uintptr_t addr = reinterpret_cast<uintptr_t>(ptr);
        ptr = reinterpret_cast<uint8_t*>((addr + 3) & ~3);
    }

    // Upload font pixel data
    for (uint8_t i = 0; i < fontCount; i++) {
        // uint8_t glyphW = ptr[0]; // not needed for upload
        // uint8_t glyphH = ptr[1]; // not needed for upload
        ptr += 2; // skip glyphW, glyphH
        uint16_t fontVramX = *reinterpret_cast<uint16_t*>(ptr); ptr += 2;
        uint16_t fontVramY = *reinterpret_cast<uint16_t*>(ptr); ptr += 2;
        uint16_t textureH = *reinterpret_cast<uint16_t*>(ptr); ptr += 2;
        uint32_t dataSize = *reinterpret_cast<uint32_t*>(ptr); ptr += 4;

        if (dataSize > 0) {
            // 4bpp 256px wide = 64 VRAM hwords wide
            renderer.VramUpload(reinterpret_cast<const uint16_t*>(ptr),
                (int16_t)fontVramX, (int16_t)fontVramY,
                64, (int16_t)textureH);

            if (dataSize >= 128u * textureH + 32) {
                // Font's own 16-entry palette follows the sheet: row below it
                renderer.VramUpload(reinterpret_cast<const uint16_t*>(ptr + 128u * textureH),
                    (int16_t)fontVramX, (int16_t)(fontVramY + textureH),
                    16, 1);
            } else {
                // Upload white CLUT (entry 0=transparent, entry 1=white). White
                // carries STP so a blended Text element blends; an opaque one
                // ignores the bit.
                static const uint16_t whiteCLUT[2] = { 0x0000, uiblend::withStp(0x7FFF) };
                renderer.VramUpload(whiteCLUT,
                    (int16_t)fontVramX, (int16_t)fontVramY,
                    2, 1);
            }
            ptr += dataSize;
        }

        // Align to 4 bytes
        uintptr_t addr = reinterpret_cast<uintptr_t>(ptr);
        ptr = reinterpret_cast<uint8_t*>((addr + 3) & ~3);
    }
}

// ============================================================================
// SPU DATA UPLOAD (v20+ separate .spu file)
// ============================================================================
// Format: 'S' 'A' clipCount(u16)
//         Per-clip: sizeBytes(u32) sampleRate(u16) loop(u8) pad(u8) + ADPCM data + align4
// pad bit 0: the clip's voices feed the reverb; bits 4-7: the largest reverb
// preset the scene uses, whose work area is kept free at the top of sound RAM
// (reverb.hh). Older packs wrote 0: no reverb, no reservation.

psxsplash::AABB psxsplash::SceneManager::playerBox() const {
    AABB box;
    psyqo::FixedPoint<12> r;
    r.value = m_playerRadius;
    psyqo::FixedPoint<12> px = static_cast<psyqo::FixedPoint<12>>(m_playerPosition.x);
    psyqo::FixedPoint<12> py = static_cast<psyqo::FixedPoint<12>>(m_playerPosition.y);
    psyqo::FixedPoint<12> pz = static_cast<psyqo::FixedPoint<12>>(m_playerPosition.z);
    psyqo::FixedPoint<12> h = static_cast<psyqo::FixedPoint<12>>(m_playerHeight);
    // Y is inverted on PS1: negative = up, positive = down.
    // m_playerPosition.y is the camera (head), feet are at py + h.
    // Leave a small gap at the bottom so the floor geometry doesn't
    // trigger constant collisions (floor contact is handled by nav).
    psyqo::FixedPoint<12> bodyBottom;
    bodyBottom.value = h.value * 3 / 4;  // 75% of height below camera
    box.min = psyqo::Vec3{ px - r, py, pz - r };
    box.max = psyqo::Vec3{ px + r, py + bodyBottom, pz + r };
    return box;
}

int psxsplash::SceneManager::startRoom() const {
    if (m_roomCount == 0 || m_rooms == nullptr) return -1;
    int catchAll = m_roomCount - 1;
    if (m_navRegions.isLoaded() && m_playerNavRegion != NAV_NO_REGION) {
        uint8_t ri = m_navRegions.getRoomIndex(m_playerNavRegion);
        if (ri != 0xFF && ri < catchAll) return ri;
    }
    return roommath::roomContaining(m_rooms, catchAll, m_playerPosition.x.raw(), m_playerPosition.y.raw(), m_playerPosition.z.raw());
}

void psxsplash::SceneManager::uploadSpuData(uint8_t* spuData, int spuSize) {
    if (!spuData || spuSize < 4) return;

    uint8_t* ptr = spuData;

    // Header
    // Skip magic 'S','A'
    ptr += 2;
    uint16_t clipCount = *reinterpret_cast<uint16_t*>(ptr); ptr += 2;

    // The banks the scene starts with (soundbank.hh, preload list), after the clips.
    const uint32_t end = soundbank::sceneClipsEnd(spuData, uint32_t(spuSize));
    soundbank::Preloads preloads;
    if (!end || !preloads.parse(spuData, uint32_t(spuSize), end)) {
        printf("psxsplash: the scene's bank list is damaged, no banks preloaded\n");
    }

    // The reservation has to be in place before the first clip is placed.
    {
        uint8_t reserve = preloads.reserve;
        const uint8_t* p = ptr;
        for (uint16_t i = 0; i < clipCount; i++) {
            uint32_t sizeBytes = *reinterpret_cast<const uint32_t*>(p);
            uint8_t r = reverb::clipReserve(p[7]);
            if (reverb::workAreaBytes(r) > reverb::workAreaBytes(reserve)) reserve = r;
            p += 8 + sizeBytes;
            p = reinterpret_cast<const uint8_t*>((reinterpret_cast<uintptr_t>(p) + 3) & ~uintptr_t(3));
        }
        m_audio.reserveTop(reverb::workAreaBytes(reserve));
    }

    for (uint16_t i = 0; i < clipCount; i++) {
        uint32_t sizeBytes = *reinterpret_cast<uint32_t*>(ptr); ptr += 4;
        uint16_t sampleRate = *reinterpret_cast<uint16_t*>(ptr); ptr += 2;
        uint8_t  loop = *ptr++;
        uint8_t  pad = *ptr++;

        if (sizeBytes > 0) {
            if (!m_audio.loadClip((int)i, ptr, sizeBytes, sampleRate, loop != 0, reverb::clipSend(pad)))
                printf("Audio: clip %d (%u bytes) does not fit in sound RAM\n", (int)i, (unsigned)sizeBytes);
            ptr += sizeBytes;
        }

        // Align to 4 bytes
        uintptr_t addr = reinterpret_cast<uintptr_t>(ptr);
        ptr = reinterpret_cast<uint8_t*>((addr + 3) & ~3);
    }

    // The drive is awake: this runs inside the scene load, before SilenceDrive.
    uint32_t at = preloads.at;
    for (uint8_t i = 0; i < preloads.count; i++) {
        char name[soundbank::kNameMax + 1];
        preloads.next(at, name);
        readSoundBank(name);
    }
}

// The banks' file: BANKS/<name>.SPB, beside the scenes.
bool psxsplash::SceneManager::readSoundBank(const char* name) {
    if (m_audio.isBankLoaded(name)) return true;
    char key[soundbank::kNameMax + 1];
    if (!soundbank::bankName(name, key)) {
        printf("Audio bank %s: a name is 1-15 letters, digits, '_' or '-'\n", name ? name : "(nil)");
        return false;
    }
    char path[32];
    snprintf(path, sizeof path, "BANKS/%s.SPB", key);
    int size = 0;
    uint8_t* file = FileLoader::Get().LoadFileSyncIfThere(path, size);
    if (!file) {
        printf("Audio bank %s: %s is not on the disc, or does not fit in the heap\n", name, path);
        return false;
    }
    // Under the scene's reservation (AudioManager) and the reverb's work area
    // while one is playing.
    uint32_t ceiling = reverb::kSpuRamEnd - reverb::workAreaBytes(m_reverb.active());
    AudioManager::BankResult result = m_audio.loadBank(name, file, uint32_t(size), ceiling);
    FileLoader::Get().FreeFile(file);
    switch (result) {
        case AudioManager::BankResult::Loaded:
            m_reverb.setClipsEnd(m_audio.getClipsEnd());
            printf("Audio bank %s: loaded, %u bytes of sound RAM in use\n", name, unsigned(m_audio.getUsedSPURam()));
            return true;
        case AudioManager::BankResult::AlreadyLoaded:
            return true;
        case AudioManager::BankResult::BadFile:
            printf("Audio bank %s: %s is not a bank file this engine reads\n", name, path);
            break;
        case AudioManager::BankResult::NoSlot:
            printf("Audio bank %s: %d banks are loaded already, unload one\n", name, soundbank::kMaxBanks);
            break;
        case AudioManager::BankResult::NoClipSlots:
            printf("Audio bank %s: more clips than the %d slots left\n", name, MAX_AUDIO_CLIPS - m_audio.getLoadedClipCount());
            break;
        case AudioManager::BankResult::NoRoom:
            printf("Audio bank %s: no room in sound RAM, unload a bank first\n", name);
            break;
        case AudioManager::BankResult::NoMemory:
            printf("Audio bank %s: no heap left for its clip names\n", name);
            break;
    }
    return false;
}

bool psxsplash::SceneManager::loadSoundBank(const char* name) {
    if (m_audio.isBankLoaded(name)) return true;
    // A disc read: not while CD music or a stream has the drive (MovieTexture::play).
    if (psyqo::CDRomDevice* cdrom = FileLoaderArchive::Get().getCDDADevice()) {
        if (!cdrom->isIdle()) {
            printf("Audio bank %s: the drive is playing CD music; load banks before it, or preload them\n", name);
            return false;
        }
    }
#if PSXSPLASH_FEATURE_STREAMING
    if (StreamReader::Get().busy()) {
        printf("Audio bank %s: the drive is busy streaming\n", name);
        return false;
    }
#endif
    // Lua runs with the drive's interrupts off (SilenceDrive), and the read needs them.
    CDRomHelper::WakeDrive();
    const bool loaded = readSoundBank(name);
    CDRomHelper::SilenceDrive();
    return loaded;
}

bool psxsplash::SceneManager::unloadSoundBank(const char* name) {
    if (!m_audio.unloadBank(name)) return false;
    m_reverb.setClipsEnd(m_audio.getClipsEnd());
    return true;
}

void psxsplash::SceneManager::clearScene() {
    g_inspect.objects = 0;
    g_inspect.names = 0;

#if PSXSPLASH_FEATURE_MOVIE
    // Its target and its script go with the scene.
    m_movieTexture.stop();
    m_movieTexture.takeOnComplete();
#endif

    // 0. Drop network replication state: actorIds refer to different objects in
    //    a new scene, so any mapping/registry must not carry over.
    //
    //    The SESSION is a separate question. By default it goes too, and a scene
    //    that wants networking re-establishes it on creation. But a game that
    //    called Net.SetPersistent(true) is mid-handover - lobby scene to game
    //    scene, holding a slot on a server - and tearing the session down there
    //    would drop it from its own room, which may then be full of the very
    //    players it was about to join. Such a scene keeps its slot and re-Hellos
    //    with c_flagRebind once the new scene is up.
#if PSXSPLASH_FEATURE_NET
    if (NetworkManager::Get().isPersistent()) {
        NetworkManager::Get().resetSceneBindings();
    } else {
        NetworkManager::Get().reset();
    }
#endif

    // 1. Shut down the Lua VM first - frees ALL Lua-allocated memory
    //    (bytecode, strings, tables, registry) in one shot via lua_close.
    L.Shutdown();
#if PSXSPLASH_FEATURE_MEMCARD
    // The save buffer, if a script used the card this scene.
    MemoryCardManager::Get().releaseBuffer();
#endif

    // Streamed geometry pool (StreamReader was drained before we got here).
#if PSXSPLASH_FEATURE_STREAMING
    m_worldStreamer.shutdown();
#endif

    // 2. Clear all vectors to free their heap storage (game objects, Lua files, names, etc)
    m_spawnPools.unload();
    { eastl::vector<GameObject*>    tmp; tmp.swap(m_gameObjects); }
    { eastl::vector<LuaFile*>       tmp; tmp.swap(m_luaFiles); }
    { eastl::vector<const char*>    tmp; tmp.swap(m_objectNames); }
    { eastl::vector<const char*>    tmp; tmp.swap(m_audioClipNames); }
    { eastl::vector<Interactable*>  tmp; tmp.swap(m_interactables); }
    m_interactTarget = nullptr;
    m_anyLeaveWalkable = false;
    { eastl::vector<Interactable>   tmp; tmp.swap(m_legacyInteractables); }
    freeAgentStates();

    // 3. Reset hardware / subsystems
    m_audio.reset();           // Free SPU RAM and stop all voices
    m_reverb.reset();          // Reverb off, its zones dropped
#if PSXSPLASH_FEATURE_COLLISION
    m_collisionSystem.release();  // Its storage goes back to the heap with the scene
#endif
#if PSXSPLASH_FEATURE_UI
    // The pools go back to the heap with the scene; their names point into the
    // splashpack, which is freed right after this.
    m_uiSystem.release();
    Renderer::GetInstance().SetUISystem(nullptr);
#endif
    s_activePromptCanvas = -1; // Reset prompt tracking
#if PSXSPLASH_FEATURE_CUTSCENE
    m_cutsceneCount = 0;
    m_cutscenePlayer.init(nullptr, 0, nullptr, nullptr);  // Reset cutscene player
    m_animationCount = 0;
    m_animationPlayer.init(nullptr, 0);  // Reset animation player
#endif
#if PSXSPLASH_FEATURE_SKIN
    m_skinnedMeshCount = 0;
    Renderer::GetInstance().SetSkinData(nullptr, nullptr, 0);
#endif
#if PSXSPLASH_FEATURE_LIGHTS
    m_pointLightCount = 0;
    Renderer::GetInstance().SetPointLights(nullptr, 0);
    Renderer::GetInstance().freeLightCache();
#endif
    m_startSounds = nullptr;
    m_lods = nullptr;
    m_lodCount = 0;
#if PSXSPLASH_FEATURE_SHADOWS
    m_shadowCount = 0;
    Renderer::GetInstance().SetShadows(nullptr, 0);
    Renderer::GetInstance().SetLods(nullptr, 0);
#endif
#if PSXSPLASH_FEATURE_TERRAIN
    Renderer::GetInstance().SetTerrains(nullptr, 0);
    m_terrainCount = 0;
#endif
#if PSXSPLASH_FEATURE_SHINE
    Renderer::GetInstance().SetShine(nullptr, nullptr, 0);
    { eastl::vector<const ShineRecord*> tmp; tmp.swap(m_shineByObject); }
#endif
    // BVH and NavRegions will be overwritten by next load

#if PSXSPLASH_FEATURE_UI
    // Reset UI system (disconnect from renderer before splashpack data disappears)
    Renderer::GetInstance().SetUISystem(nullptr);
#endif

#if PSXSPLASH_FEATURE_SPRITES
    // Same for sprites: the sheet/anim names point into splashpack data, and the
    // instances point at GameObjects that are about to go away.
    Renderer::GetInstance().SetSpriteSystem(nullptr);
    m_spriteSystem.init();

    // Same for the tilemap: its cells and objects point straight into splashpack
    // data, which is about to be freed and reloaded.
    Renderer::GetInstance().SetTileSystem(nullptr);
    m_tileSystem.init();
#endif
#if PSXSPLASH_FEATURE_BACKGROUNDS
    // The records and the object list are about to go away.
    Renderer::GetInstance().SetBackgroundSystem(nullptr);
    m_backgrounds.init();
#endif

#if PSXSPLASH_FEATURE_PARTICLES
    // The emitters point into splashpack data and at the GameObjects: free
    // the pool with them.
    Renderer::GetInstance().SetParticleSystem(nullptr);
    m_particleSystem.unload();
#endif

    // Reset room/portal pointers (they point into splashpack data which is being freed)
    m_rooms = nullptr;
    m_roomCount = 0;
    m_portals = nullptr;
    m_portalCount = 0;
    m_roomTriRefs = nullptr;
    m_roomTriRefCount = 0;
    m_roomCells = nullptr;
    m_roomCellCount = 0;
    m_roomPortalRefs = nullptr;
    m_roomPortalRefCount = 0;
    Renderer::GetInstance().SetRoomStates(nullptr, 0, 0);
    { eastl::vector<uint8_t> tmp; tmp.swap(m_roomStates); }
    m_hiddenRoomCount = 0;
    m_forcedRoomCount = 0;
    m_currentRoom = -1;
    m_sceneType = 0;
    m_defaultAgentMoveSpeed16 = 0;
    m_defaultAgentStopDistance.value = 0;
}

// ============================================================================
// OBJECT NAME LOOKUP
// ============================================================================


#if PSXSPLASH_FEATURE_LIGHTS
int psxsplash::SceneManager::findPointLight(const char* name) const {
    if (!name) return -1;
    for (int i = 0; i < m_pointLightCount; i++) {
        if (m_pointLightNames[i] && streq(m_pointLightNames[i], name)) return i;
    }
    return -1;
}
#endif

psxsplash::GameObject* psxsplash::SceneManager::findObjectByName(const char* name) const {
    if (!name || m_objectNames.empty()) return nullptr;
    for (size_t i = 0; i < m_objectNames.size() && i < m_gameObjects.size(); i++) {
        if (m_objectNames[i] && streq(m_objectNames[i], name)) {
            return m_gameObjects[i];
        }
    }
    return nullptr;
}

// On a scene's first frame, with the camera in place: a clip that does not loop
// is only played when it is heard from there.
void psxsplash::SceneManager::playStartSounds() {
    uint16_t count;
    __builtin_memcpy(&count, m_startSounds, sizeof(count));
    const StartSound* sounds = reinterpret_cast<const StartSound*>(m_startSounds + 4);
    m_startSounds = nullptr;
    for (unsigned i = 0; i < count; i++) {
        const StartSound& s = sounds[i];
        AudioManager::PlaceParams params = {.nearRaw = 0, .farRaw = 0, .volume = s.volume, .squared = false, .pan = true};
        if (!m_audio.getClipDistances(s.clip, params.nearRaw, params.farRaw)) continue;  // did not fit in sound RAM
        GameObject* object = s.object < m_gameObjects.size() ? m_gameObjects[s.object] : nullptr;
        psyqo::Vec3 at;
        at.x.value = s.x;
        at.y.value = s.y;
        at.z.value = s.z;
        m_audio.playAt(s.clip, object ? object->position : at, object && object->isActive(), params,
                       m_currentCamera);
    }
}

int psxsplash::SceneManager::findAudioClipByName(const char* name) const {
    if (!name) return -1;
    // "bank/clip": that bank's clip only.
    for (int i = 0; name[i]; i++) {
        if (name[i] != '/') continue;
        if (i > soundbank::kNameMax) return -1;
        char bank[soundbank::kNameMax + 1];
        for (int k = 0; k < i; k++) bank[k] = name[k];
        bank[i] = 0;
        return m_audio.findBankClip(bank, name + i + 1);
    }
    // A name alone: the scene's clips, then the loaded banks'.
    for (size_t i = 0; i < m_audioClipNames.size(); i++) {
        if (m_audioClipNames[i] && streq(m_audioClipNames[i], name)) return static_cast<int>(i);
    }
    return m_audio.findBankClip(nullptr, name);
}


#if PSXSPLASH_FEATURE_SKIN
int psxsplash::SceneManager::findSkinAnimByObjectName(const char* name) const {
    if (!name || m_objectNames.empty()) return -1;
    for (size_t i = 0; i < m_objectNames.size() && i < m_gameObjects.size(); i++) {
        if (m_objectNames[i] && streq(m_objectNames[i], name)) {
            return skinAnimOfObject(static_cast<uint16_t>(i));
        }
    }
    return -1;
}

int psxsplash::SceneManager::skinAnimOfObject(uint16_t objectIndex) const {
    for (int si = 0; si < m_skinnedMeshCount; si++) {
        if (m_skinAnimSets[si].gameObjectIndex == objectIndex) return si;
    }
    return -1;
}
#endif

// ============================================================================
// AGENT STATE MACHINE
// ============================================================================

#if PSXSPLASH_FEATURE_AGENTS
#if PSXSPLASH_FEATURE_SKIN
static int findSkinAnimByObjectIndex(const psxsplash::SkinAnimSet* sets, int count, uint16_t goIndex) {
    for (int i = 0; i < count; i++) {
        if (sets[i].gameObjectIndex == goIndex) return i;
    }
    return -1;
}
#endif

void psxsplash::SceneManager::walkToLastKnown(AgentRuntimeState& agent) {
    if (!agent.lastKnownValid) return;
    agent.targetPosition = agent.lastKnownPos;
    agent.flags &= ~AGENT_FLAG_TARGET_ACTOR;
    agent.flags |= AGENT_FLAG_MOVING;
    agent.path.stepCount = 0;
    agent.repathCounter  = 0;
}

void psxsplash::SceneManager::setActorAgentState(uint16_t actorId, AgentState newState) {
    auto* agentPtr = ensureAgent(actorId);
    if (!agentPtr) return;
    auto& agent = *agentPtr;
    AgentState oldState = agent.currentState;
    if (oldState == newState) return;

    GameObject* go = getActorGameObject(actorId);

    // Fire exit on old state
    if (go) L.OnAgentStateExit(go, static_cast<int>(oldState));

    agent.previousState = oldState;
    agent.currentState  = newState;
    agent.stateTimer    = 0;
    if (newState == AGENT_STATE_INVESTIGATE) walkToLastKnown(agent);

    // Apply animation for new state
    applyAgentStateAnimation(actorId, agent, newState);

    // Fire enter on new state
    if (go) L.OnAgentStateEnter(go, static_cast<int>(newState), static_cast<int>(oldState));
}

void psxsplash::SceneManager::applyAgentStateAnimation(uint16_t actorId, AgentRuntimeState& agent, AgentState newState) {
#if !PSXSPLASH_FEATURE_SKIN
    (void)actorId; (void)agent; (void)newState;
#else
    if (actorId == PLAYER_ACTOR_ID || actorId == 0xFFFF) return;
    uint8_t clipIndex = agent.stateAnimClip[static_cast<int>(newState)];
    if (clipIndex == 0xFF) return;
    uint16_t goIndex = static_cast<uint16_t>(actorId - 1);
    int si = findSkinAnimByObjectIndex(m_skinAnimSets, m_skinnedMeshCount, goIndex);
    if (si < 0) return;
    auto& state = m_skinAnimStates[si];
    auto& set   = m_skinAnimSets[si];
    if (clipIndex >= set.clipCount) return;
    state.currentClip   = clipIndex;
    state.currentFrame  = 0;
    state.subFrame      = 0;
    state.playing       = true;
    state.paused        = false;
    state.loop          = (set.clips[clipIndex].flags & 0x01) != 0;
#endif
}

bool psxsplash::SceneManager::canActorSeeActor(uint16_t observerActorId, uint16_t targetActorId) const {
    const auto* agPtr = findAgent(observerActorId);
    if (!agPtr) return false;
    const auto& ag = *agPtr;
    if ((ag.flags & AGENT_FLAG_HAS_VISION) == 0 || ag.visionRange.value == 0) return false;
    if (!isValidActor(targetActorId)) return false;

    psyqo::Vec3 observerPos, targetPos;
    if (!getActorPosition(observerActorId, observerPos)) return false;
    if (!getActorPosition(targetActorId, targetPos)) return false;

    int32_t dx = targetPos.x.value - observerPos.x.value;
    int32_t dz = targetPos.z.value - observerPos.z.value;
    int32_t adx = dx < 0 ? -dx : dx;
    int32_t adz = dz < 0 ? -dz : dz;
    int32_t dist = adx > adz ? adx : adz;  // Chebyshev

    if (dist > ag.visionRange.value) return false;

    // FOV check. visionCosAngle is the fp12 cosine of the half-FOV, as the
    // splashpack stores it; -4096 (180 degrees) sees all around. The target is in
    // view when cos(angle to target) >= visionCosAngle, i.e. when
    // dot(forward, d) >= visionCosAngle * |d|. Forward is (sin(yaw), cos(yaw)),
    // the same convention the agent's own facing is written with.
    if (ag.visionCosAngle > -4096) {
        psyqo::Vec3 rotation;
        if (!getActorRotation(observerActorId, rotation)) return false;

        psyqo::Angle facing = static_cast<psyqo::Angle>(rotation.y);
        int32_t fx = s_interactTrig.sin(facing).raw();
        int32_t fz = s_interactTrig.cos(facing).raw();
        // dist <= visionRange (uint16), so dx and dz fit in 17 bits and neither
        // product below can overflow.
        int32_t dot = fx * dx + fz * dz;
        psyqo::FixedPoint<12> fdx, fdz;
        fdx.value = dx;
        fdz.value = dz;
        int32_t len = psyqo::SoftMath::squareRoot(fdx * fdx + fdz * fdz).raw();
        if (dot < ag.visionCosAngle * len) return false;
    }

    // Optional: nav region BFS depth check (0 = same/adjacent region only)
    if (ag.visionRegionDepth > 0 && m_navRegions.isLoaded()) {
        NavPath checkPath;
        if (findActorPathToPosition(observerActorId, targetPos, checkPath)) {
            // stepCount == 1 means same region, 2 means one hop, etc.
            if (checkPath.stepCount > static_cast<int>(ag.visionRegionDepth) + 1) return false;
        }
    }

    return true;
}

bool psxsplash::SceneManager::canActorHearActor(uint16_t observerActorId, uint16_t targetActorId) const {
    const auto* agPtr = findAgent(observerActorId);
    if (!agPtr) return false;
    const auto& ag = *agPtr;
    if ((ag.flags & AGENT_FLAG_HAS_HEARING) == 0 || ag.hearingRange.value == 0) return false;
    if (!isValidActor(targetActorId)) return false;

    psyqo::Vec3 observerPos, targetPos;
    if (!getActorPosition(observerActorId, observerPos)) return false;
    if (!getActorPosition(targetActorId, targetPos)) return false;

    int32_t dx = targetPos.x.value - observerPos.x.value;
    int32_t dz = targetPos.z.value - observerPos.z.value;
    int32_t adx = dx < 0 ? -dx : dx;
    int32_t adz = dz < 0 ? -dz : dz;
    int32_t dist = adx > adz ? adx : adz;

    return dist <= ag.hearingRange.value;
}

void psxsplash::SceneManager::tickAgentVisionHearing(uint16_t actorId, AgentRuntimeState& agent) {
    if ((agent.flags & (AGENT_FLAG_HAS_VISION | AGENT_FLAG_HAS_HEARING)) == 0) return;

    // Throttle: check every 4th frame
    if (agent.visionCheckCounter > 0) {
        --agent.visionCheckCounter;
        return;
    }
    constexpr int kFramesPerCheck = 4;
    agent.visionCheckCounter = kFramesPerCheck - 1;

    // Determine which actor to sense (designated target, or player as default)
    uint16_t senseTarget = (agent.targetActorId != 0xFFFF && isValidActor(agent.targetActorId))
                           ? agent.targetActorId
                           : PLAYER_ACTOR_ID;

    // What it knew was about the target before.
    if (agent.sensedActorId != senseTarget) {
        agent.sensedActorId = senseTarget;
        agent.flags &= ~AGENT_FLAG_TARGET_SEEN;
        agent.alertCountdown = 0;
        agent.seenFired = false;
        agent.lastKnownValid = false;
    }

    bool canSee  = (agent.flags & AGENT_FLAG_HAS_VISION)  ? canActorSeeActor(actorId, senseTarget)  : false;
    bool canHear = (agent.flags & AGENT_FLAG_HAS_HEARING) ? canActorHearActor(actorId, senseTarget) : false;
    bool sensed  = canSee || canHear;

    bool wasSeen = (agent.flags & AGENT_FLAG_TARGET_SEEN) != 0;

    if (sensed) {
        // Record last known position
        psyqo::Vec3 targetPos;
        if (getActorPosition(senseTarget, targetPos)) {
            agent.lastKnownPos = targetPos;
            agent.lastKnownValid = true;
        }

        // Reset alert countdown
        agent.alertCountdown = agent.alertTimeoutFrames;

        agent.flags |= AGENT_FLAG_TARGET_SEEN;
        // Also when it was heard first and comes into sight later.
        if (canSee && !agent.seenFired) {
            agent.seenFired = true;
            GameObject* go = getActorGameObject(actorId);
            if (go) {
                GameObject* targetGo = (senseTarget == PLAYER_ACTOR_ID) ? nullptr : getActorGameObject(senseTarget);
                L.OnAgentTargetSeen(go, targetGo);
            }
        }
    } else {
        // The countdown runs from the check that sensed it last.
        agent.alertCountdown = agent.alertCountdown > kFramesPerCheck ? agent.alertCountdown - kFramesPerCheck : 0;
        if (agent.alertCountdown == 0 && wasSeen) {
            agent.flags &= ~AGENT_FLAG_TARGET_SEEN;
            agent.seenFired = false;
            GameObject* go = getActorGameObject(actorId);
            if (go) {
                GameObject* targetGo = (senseTarget == PLAYER_ACTOR_ID) ? nullptr : getActorGameObject(senseTarget);
                L.OnAgentTargetLost(go, targetGo);
            }
        }
    }
}

void psxsplash::SceneManager::tickAgentStateMachine(uint16_t actorId, AgentRuntimeState& agent) {
    switch (agent.currentState) {
        case AGENT_STATE_IDLE:
            // If patrol is enabled and waypoints are available, transition to patrol
            if ((agent.flags & AGENT_FLAG_HAS_PATROL) && agent.waypointCount > 0) {
                setActorAgentState(actorId, AGENT_STATE_PATROL);
            }
            break;

        case AGENT_STATE_PATROL:
            // Ensure movement is active toward current waypoint
            if ((agent.flags & AGENT_FLAG_MOVING) == 0 && agent.waypointCount > 0) {
                agent.targetPosition = agent.waypoints[agent.waypointIndex];
                agent.flags &= ~AGENT_FLAG_TARGET_ACTOR;
                agent.flags |= AGENT_FLAG_MOVING;
                agent.path.stepCount = 0;
                agent.repathCounter  = 0;
            }
            break;

        case AGENT_STATE_SEEK:
            // Ensure we track targetActorId if set
            if (agent.targetActorId != 0xFFFF && (agent.flags & AGENT_FLAG_MOVING) == 0) {
                agent.flags |= AGENT_FLAG_MOVING | AGENT_FLAG_TARGET_ACTOR;
                agent.repathCounter = 0;
            }
            break;

        case AGENT_STATE_FLEE:
            // Flee: move away from target - set target to opposite direction every N frames
            if (agent.targetActorId != 0xFFFF) {
                agent.flags |= AGENT_FLAG_MOVING | AGENT_FLAG_TARGET_ACTOR;
                agent.repathCounter = 0;
            }
            break;

        case AGENT_STATE_INVESTIGATE:
            // It set off when it entered the state. Again only when it saw or
            // heard its target somewhere else since.
            if ((agent.flags & AGENT_FLAG_MOVING) == 0 &&
                (agent.targetPosition.x != agent.lastKnownPos.x || agent.targetPosition.z != agent.lastKnownPos.z)) {
                walkToLastKnown(agent);
            }
            break;

        case AGENT_STATE_WANDER: {
            // Pick a random reachable region center every ~60 frames if not moving
            if (agent.stateTimer % 60 == 0 || (agent.flags & AGENT_FLAG_MOVING) == 0) {
                uint16_t agentRegion = getActorNavRegion(actorId);
                if (agentRegion != NAV_NO_REGION) {
                    // Wander to a random portal neighbor
                    psyqo::Vec3 wanderTarget;
                    if (getNavRegionCenter(agentRegion, wanderTarget)) {
                        // Offset by random small distance
                        wanderTarget.x.value += static_cast<int32_t>(m_random.rand() % 4096) - 2048;
                        wanderTarget.z.value += static_cast<int32_t>(m_random.rand() % 4096) - 2048;
                        agent.targetPosition = wanderTarget;
                        agent.flags &= ~AGENT_FLAG_TARGET_ACTOR;
                        agent.flags |= AGENT_FLAG_MOVING;
                        agent.path.stepCount = 0;
                        agent.repathCounter  = 0;
                    }
                }
            }
            break;
        }

        case AGENT_STATE_ATTACK:
        case AGENT_STATE_CUSTOM:
        default:
            // All Lua-driven; C++ does nothing automatic.
            break;
    }
}
#endif

// ============================================================================
// PERFORMANCE MAP WALK (profiler dev builds, src/perfmap.hh)
// ============================================================================

#if defined(PSXSPLASH_PROFILER)
void psxsplash::SceneManager::perfMapSceneStart(bool isFirstScene) {
    auto& profiler = debug::Profiler::getInstance();
    if (m_perfMapWalk.walking()) {
        // A script changed scene mid-walk: the remaining points belong to the old one.
        ramsyscall_printf("psxsplash: perf abort %d\n", (int)m_perfMapWalk.point());
        m_perfMapWalk.stop();
        profiler.setHidden(false);
        Renderer::GetInstance().setReportsHeld(false);
    }
    if (m_perfMapData) {
        FileLoader::Get().FreeFile(m_perfMapData);
        m_perfMapData = nullptr;
    }
    if (!isFirstScene) return;

    int size = 0;
    uint8_t* data = FileLoader::Get().loadHostFile("perfmap.pos", size);
    if (!data) return;
    perfmap::Header h;
    if (!perfmap::parse(data, size, h)) {
        ramsyscall_printf("psxsplash: perf badfile %d\n", size);
        FileLoader::Get().FreeFile(data);
        return;
    }
    // No nav regions means no PSXPlayer: the camera is the scene's own.
    if (!m_navRegions.isLoaded()) {
        ramsyscall_printf("psxsplash: perf noplayer\n");
        FileLoader::Get().FreeFile(data);
        return;
    }
    m_perfMapData = data;
    m_perfMapSavedFollows = m_cameraFollowsPlayer;
    m_perfMapSavedFollowActor = m_cameraFollowActor;
    m_perfMapWalk.begin(h);
    ramsyscall_printf("psxsplash: perf begin %d %d\n", (int)h.count, (int)h.yawCount);
    profiler.setHidden(true);
    Renderer::GetInstance().setReportsHeld(true);
    perfMapPoseChanged();
}

void psxsplash::SceneManager::perfMapPoseChanged() {
    perfmap::Point p = perfmap::pointAt(m_perfMapData, m_perfMapWalk.point());
    m_perfMapRegion = m_navRegions.findRegionClosest(p.x, p.y, p.z);
}

// Every frame, so gravity, collision push-back, nav clamping, pad input and
// Lua cannot move the player or turn the follow camera off the pose. The
// camera is forced to follow the player: the map is about the player's view,
// even in a scene whose script turns follow off or follows another actor, or
// whose cutscene drives the camera.
void psxsplash::SceneManager::perfMapPin() {
    if (!m_perfMapWalk.walking()) return;
    perfmap::Point p = perfmap::pointAt(m_perfMapData, m_perfMapWalk.point());
    m_playerPosition.x.value = p.x;
    m_playerPosition.y.value = p.y;
    m_playerPosition.z.value = p.z;
    m_playerNavRegion = m_perfMapRegion;  // picks the room the renderer starts from
    jumpmath::stop(m_vertical);
    m_isGrounded = true;
    playerRotationX.value = 0;
    playerRotationY.value = perfmap::yawRaw(m_perfMapWalk.yaw(), m_perfMapWalk.header().yawCount);
    playerRotationZ.value = 0;
    m_cameraFollowsPlayer = true;
    m_cameraFollowActor = PLAYER_ACTOR_ID;
#if PSXSPLASH_FEATURE_CUTSCENE
    // A cutscene with camera tracks (an intro, one a trigger starts) would
    // put its own camera in the readings; end it as if it had finished.
    if (cutsceneDrivesCamera()) m_cutscenePlayer.stop();
#endif
}

static_assert(psxsplash::perfmap::SECTIONS == psxsplash::debug::PROFILER_SECTION_COUNT, "perfmap section count");

void psxsplash::SceneManager::perfMapFrameEnded() {
    if (!m_perfMapWalk.walking()) return;
    auto& profiler = debug::Profiler::getInstance();
    uint32_t sections[perfmap::SECTIONS];
    for (int i = 0; i < perfmap::SECTIONS; i++) sections[i] = profiler.sectionTime((debug::ProfilerSection)i);
    perfmap::Result r;
    uint16_t point = m_perfMapWalk.point();
    bool streaming = false;
#if PSXSPLASH_FEATURE_STREAMING
    streaming = StreamReader::Get().busy();
#endif
    if (!m_perfMapWalk.frameEnded(sections, profiler.totalFrameTime(), profiler.otherTime(), streaming, r)) return;
    ramsyscall_printf("psxsplash: perf point %d yaw %d total %u max %u render %u anim %u coll %u lua %u ctrl %u nav %u other %u stream %d\n",
                      (int)r.point, (int)r.yaw, r.total, r.maxTotal, r.section[debug::PROFILER_RENDERING],
                      r.section[debug::PROFILER_ANIMATION], r.section[debug::PROFILER_COLLISION],
                      r.section[debug::PROFILER_LUA], r.section[debug::PROFILER_CONTROLS],
                      r.section[debug::PROFILER_NAVMESH], r.other, (int)r.streamFrames);
    if (!m_perfMapWalk.walking()) {
        ramsyscall_printf("psxsplash: perf done %d\n", (int)m_perfMapWalk.header().count);
        FileLoader::Get().FreeFile(m_perfMapData);
        m_perfMapData = nullptr;
        profiler.setHidden(false);
        Renderer::GetInstance().setReportsHeld(false);
        m_cameraFollowsPlayer = m_perfMapSavedFollows;
        m_cameraFollowActor = m_perfMapSavedFollowActor;
    } else if (m_perfMapWalk.point() != point) {
        perfMapPoseChanged();
    }
}
#endif
