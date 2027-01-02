#include "scenemanager.hh"

#include <utility>

#include "../core/usedfeatures.hh"
#include "../world/collision.hh"
#include "../debug/profiler.hh"
#include "../render/renderer.hh"
#include "../effects/screenfx.hh"
#include "splashpack.hh"
#include "../audio/songplayer.hh"
#include "../audio/startsound.hh"
#include "../core/streq.hh"
#include "../luaapi/luaapi.hh"
#include "../debug/luadebug.hh"
#include "../ui/loadingscreen.hh"
#include "../math/gtemath.hh"
#include "internal.hh"
#include "interactmath.hh"
#include "../net/networkmanager.hh"
#include "../storage/memorycardmanager.hh"
#if defined(PSXSPLASH_PROFILER)
#include "common/syscalls/syscalls.h"
#endif

#include <psyqo/atan2.hh>
#include <psyqo/primitives/misc.hh>
#include <psyqo/soft-math.hh>
#include <psyqo/trigonometry.hh>

#include "../storage/cdromhelper.hh"
#include "../storage/fileloader_archive.hh"

#if PSXSPLASH_FEATURE_STREAMING
#include "../storage/streamreader.hh"
#include "../storage/streamselftest.hh"
#include "../storage/worldstreamer.hh"
#endif

#include "../lua/lua.h"

using namespace psyqo::trig_literals;

using namespace psyqo::fixed_point_literals;

using namespace psxsplash;

// Static member definition
psyqo::Font<>* psxsplash::SceneManager::s_font = nullptr;

Random psxsplash::SceneManager::m_random;
Random psxsplash::SceneManager::m_randomGenerator;

// Interaction system state
psyqo::Trig<> s_interactTrig;
int s_activePromptCanvas = -1;  // Currently shown prompt canvas index (-1 = none)

// Found by the editor scanning RAM for its magic; layout in inspectblock.hh.
__attribute__((used, aligned(4))) volatile psxsplash::InspectBlock g_inspect = {
    {'P', 'S', 'X', 'S', 'P', 'I', 'N', 'S'}, 1, 0, 0, 0, nullptr, 0, nullptr, nullptr, nullptr,
    sizeof(psxsplash::GameObject)};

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
    if (features::used(Feature::Music)) {
        SongPlayer::Get().tick();
        if (!movieStreaming()) serviceSong(gpu);
    }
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
    if (features::used(Feature::Net)) NetworkManager::Get().preTick(*this, m_dt12);
#endif

#if defined(PSXSPLASH_PROFILER)
    perfMapPin();
#endif
#ifdef PSXSPLASH_PROFILER
    uint32_t frameStart = gpu.now();
    uint32_t animationStart = frameStart;
#endif

#if PSXSPLASH_FEATURE_CUTSCENE
    if (features::used(Feature::Cutscene)) {
        m_cutscenePlayer.tick(m_dt12);
        m_animationPlayer.tick(m_dt12);
    }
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
    if (features::used(Feature::Sprites)) m_spriteSystem.update(m_dt12);
#if PSXSPLASH_FEATURE_UI
    m_uiSystem.updateAnims(m_dt12, m_spriteSystem);
#endif
#endif
#if PSXSPLASH_FEATURE_PARTICLES
    if (features::used(Feature::Particles)) m_particleSystem.update(m_dt12);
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

    // After everything that moves an object, and before the player's own steps.
    if (m_movingPlatformCount) moveMovingPlatforms();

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
    if (features::used(Feature::Agents)) tickAgents();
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
    if (features::used(Feature::Net)) NetworkManager::Get().postTick(*this, m_dt12);
#endif

#if PSXSPLASH_FEATURE_MOVIE
    // Last, so the next flip's chain is the frame that shows it, and the chain
    // running now is the one flip would have waited for anyway.
    if (features::used(Feature::Movie) && m_movieTexture.tick(gpu)) fireMovieComplete(m_movieTexture.takeOnComplete(), "ended");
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
void psxsplash::SceneManager::initMovingPlatforms(const uint8_t* table) {
    m_movingPlatformCount = 0;
    m_movingPlatformsAway = 0;
    if (!table || !m_navRegions.isLoaded()) return;
    uint16_t count;
    __builtin_memcpy(&count, table, sizeof(count));
    const MovingPlatform* platforms = reinterpret_cast<const MovingPlatform*>(table + 4);
    for (int i = 0; i < count && m_movingPlatformCount < MAX_MOVING_PLATFORMS; i++) {
        const MovingPlatform& p = platforms[i];
        if (p.object >= m_gameObjects.size() || !m_gameObjects[p.object]) continue;
        if (p.firstRegion + p.regionCount > m_navRegions.getRegionCount()) continue;
        m_movingPlatforms[m_movingPlatformCount] = p;
        // The regions are baked where the object starts.
        m_movingPlatformAt[m_movingPlatformCount++] = m_gameObjects[p.object]->position;
    }
}

// The regions follow their objects, and the player stays where it is on the one
// it stands on. In the air too as long as it is over it, so that a jump on a moving
// platform ends on it.
void psxsplash::SceneManager::moveMovingPlatforms() {
    for (int i = 0; i < m_movingPlatformCount; i++) {
        const MovingPlatform& p = m_movingPlatforms[i];
        const GameObject* go = m_gameObjects[p.object];
        psyqo::Vec3& at = m_movingPlatformAt[i];
        const bool away = !go->isActive(), wasAway = m_movingPlatformsAway & (1 << i);
        if (away != wasAway) m_movingPlatformsAway ^= 1 << i;
        const int32_t dx = go->position.x.value - at.x.value, dy = go->position.y.value - at.y.value,
                      dz = go->position.z.value - at.z.value;
        if (!(dx | dy | dz) && away == wasAway) continue;
        const bool rides = !away && !wasAway && uint16_t(m_playerNavRegion - p.firstRegion) < p.regionCount &&
                           (m_isGrounded || m_navRegions.nearRegions(p.firstRegion, p.regionCount, m_playerPosition.x.value,
                                                                     m_playerPosition.z.value, m_playerRadius));
        const int32_t fromX = at.x.value + (wasAway ? platformmath::kAway : 0);
        m_navRegions.shiftRegions(p.firstRegion, p.regionCount, fromX, at.z.value,
                                  go->position.x.value + (away ? platformmath::kAway : 0) - fromX, dy, dz);
        at = go->position;
        if (!rides) continue;
        m_playerPosition.x.value += dx;
        m_playerPosition.z.value += dz;
        if (m_isGrounded) m_playerPosition.y.value += dy;
    }
}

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

