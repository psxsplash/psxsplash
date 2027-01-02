#include <utility>

#include "../core/usedfeatures.hh"
#include "../world/collision.hh"
#include "../storage/fileloader_archive.hh"
#include "../math/gtemath.hh"
#include "../ui/loadingscreen.hh"
#include "../luaapi/luaapi.hh"
#include "../debug/luadebug.hh"
#include "../net/networkmanager.hh"
#include "../debug/profiler.hh"
#include "../render/renderer.hh"
#include "../effects/screenfx.hh"
#include "splashpack.hh"
#include "internal.hh"

#if PSXSPLASH_FEATURE_STREAMING
#include "../storage/streamreader.hh"
#include "../storage/worldstreamer.hh"
#endif

using namespace psyqo::trig_literals;
using namespace psyqo::fixed_point_literals;
using namespace psxsplash;

// Default player collision radius: ~0.5 world units at GTE 100 -> 20 in 20.12
static constexpr int32_t PLAYER_RADIUS = 20;

void psxsplash::SceneManager::InitializeScene(uint8_t* splashpackData, LoadingScreen* loading) {
    auto& gpu = Renderer::GetInstance().getGPU();

    // Before anything of a feature is set up.
    features::setUnused(SplashPackLoader::unusedFeatures(splashpackData));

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
    if (features::used(Feature::Cutscene)) {
        cutscenePlayer = &m_cutscenePlayer;
        animationPlayer = &m_animationPlayer;
    }
#endif
#if PSXSPLASH_FEATURE_UI
    uiSystem = &m_uiSystem;
#endif
#if PSXSPLASH_FEATURE_SPRITES
    if (features::used(Feature::Sprites)) {
        spriteSystem = &m_spriteSystem;
        tileSystem = &m_tileSystem;
    }
#endif
#if PSXSPLASH_FEATURE_PARTICLES
    if (features::used(Feature::Particles)) particleSystem = &m_particleSystem;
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
    if (features::used(Feature::Agents)) initializeAgentStates(sceneSetup);
#endif

    if (loading && loading->isActive()) loading->updateProgress(gpu, 55);

#if PSXSPLASH_FEATURE_CUTSCENE
    // The loader wrote the cutscenes and animations straight into
    // m_cutscenes and m_animations.
    m_cutsceneCount = sceneSetup.cutsceneCount;

    // Initialize cutscene player (v12+)
    if (cutscenePlayer) cutscenePlayer->init(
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
    if (animationPlayer) animationPlayer->init(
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
    initMovingPlatforms(sceneSetup.movingPlatformTable);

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
    if (spriteSystem) spriteSystem->init();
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
    if (tileSystem) tileSystem->init();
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
    if (particleSystem) particleSystem->unload();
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
