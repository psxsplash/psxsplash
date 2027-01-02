#pragma once

#include <EASTL/vector.h>

#include <psyqo/trigonometry.hh>
#include <psyqo/vector.hh>
#include <psyqo/gpu.hh>
#include <psyqo/soft-math.hh>

#include "../mesh/lodmath.hh"
#include "../features.hh"
#include "../math/random.hh"
#include "../math/gtemath.hh"
#include "../world/agentmath.hh"
#include "../world/jumpmath.hh"
#include "../world/bvh.hh"
#include "camera.hh"
#include "../world/collision.hh"
#include "../input/controls.hh"
#include "../core/gameobject.hh"
#include "../render/shinemath.hh"
#include "../lua/lua.h"
#include "splashpack.hh"
#include "../world/navregion.hh"
#include "../audio/audiomanager.hh"
#include "../audio/reverb.hh"
#include "../audio/musicmanager.hh"
#include "../storage/worldstreamer.hh"
#include "interactable.hh"
#include "../luaapi/luaapi.hh"
#include "../storage/fileloader.hh"
#include "../cutscene/cutscene.hh"
#include "../cutscene/animation.hh"
#include "../mesh/skinmesh.hh"
#include "../sprites/spritesystem.hh"
#if defined(PSXSPLASH_PROFILER)
#include "../debug/perfmap.hh"
#endif
#include "../sprites/tilesystem.hh"
#include "../sprites/backgroundsystem.hh"
#include "../effects/particlesystem.hh"
#include "spawnpool.hh"
#include "../mesh/terrain.hh"
#include "../ui/uisystem.hh"
#include "../movie/movieplayer.hh"
#include "../movie/movietexture.hh"
#include "../effects/palettecycler.hh"
#ifdef PSXSPLASH_MEMOVERLAY
#include "../debug/memoverlay.hh"
#endif

namespace psxsplash {

    // Forward-declare; full definition in loadingscreen.hh
    class LoadingScreen;

    // A speed or a range as an agent keeps it, unsigned 4.12 in 16 bits: from
    // 16 up it stays at the largest, where a cast would wrap 16.0 to 0.
    constexpr uint16_t toUFixed16(psyqo::FixedPoint<12> v) {
        return v.value < 0 ? 0 : v.value > 0xFFFF ? 0xFFFF : static_cast<uint16_t>(v.value);
    }

    class SceneManager {
    public:
        static constexpr uint16_t PLAYER_ACTOR_ID = 0;

        /// Agent state machine states.  Matches the Lua integer constants exposed
        /// via Agent.GetState / Agent.SetState.
        enum AgentState : uint8_t {
            AGENT_STATE_IDLE        = 0,
            AGENT_STATE_PATROL      = 1,
            AGENT_STATE_SEEK        = 2,
            AGENT_STATE_FLEE        = 3,
            AGENT_STATE_ATTACK      = 4,
            AGENT_STATE_WANDER      = 5,
            AGENT_STATE_INVESTIGATE = 6,
            AGENT_STATE_CUSTOM      = 7,
            AGENT_STATE_COUNT       = 8,
        };

        void InitializeScene(uint8_t* splashpackData, LoadingScreen* loading = nullptr);
        void GameTick(psyqo::GPU& gpu);

        // Font access (set from main.cpp after uploadSystemFont)
        static void SetFont(psyqo::Font<>* font) { s_font = font; }
        static psyqo::Font<>* GetFont() { return s_font; }

        // Trigger event callbacks (called by CollisionSystem for trigger boxes)
        void fireTriggerEnter(int16_t luaFileIndex, uint16_t triggerIndex);
        void fireTriggerExit(int16_t luaFileIndex, uint16_t triggerIndex);

        // Hit box events (called by CollisionSystem): onCollision when the two
        // start to touch, onCollisionEnd when they stop, onCollideWithPlayer.
        void fireCollision(uint16_t self, uint16_t other, bool begins);
        void fireCollideWithPlayer(uint16_t self);

        // Get game object by index (for collision callbacks)
        GameObject* getGameObject(uint16_t index) {
            if (index < m_gameObjects.size()) return m_gameObjects[index];
            return nullptr;
        }

        // Get total object count
        size_t getGameObjectCount() const { return m_gameObjects.size(); }
        // The ones a script sees: without the farther versions of others.
        size_t getScriptObjectCount() const { return m_gameObjects.size() - m_lodVersions; }

        // Actor access (player + object-backed actors).
        // Actor id space: 0 = player (PLAYER_ACTOR_ID); objectIndex + 1 = object-backed actors.
        size_t getActorCount() const { return m_gameObjects.size() + 1; }
        bool isPlayerActor(uint16_t actorId) const { return actorId == PLAYER_ACTOR_ID; }
        bool isValidActor(uint16_t actorId) const {
            if (actorId == PLAYER_ACTOR_ID) return true;
            uint16_t objectIndex = actorId - 1;
            return objectIndex < m_gameObjects.size() && m_gameObjects[objectIndex] != nullptr;
        }
        GameObject* getActorGameObject(uint16_t actorId) const {
            if (actorId == PLAYER_ACTOR_ID || actorId == 0xFFFF) return nullptr;
            uint16_t objectIndex = actorId - 1;
            if (objectIndex < m_gameObjects.size()) return m_gameObjects[objectIndex];
            return nullptr;
        }
        uint16_t findActorByName(const char* name) const {
            auto namesEqual = [](const char* a, const char* b) {
                if (a == b) return true;
                if (!a || !b) return false;
                while (*a && *b) {
                    if (*a != *b) return false;
                    ++a;
                    ++b;
                }
                return *a == *b;
            };

            if (!name) return 0xFFFF;
            if (namesEqual(name, "player")) return PLAYER_ACTOR_ID;

            GameObject* go = findObjectByName(name);
            if (!go) return 0xFFFF;

            for (uint16_t i = 0; i < m_gameObjects.size(); ++i) {
                if (m_gameObjects[i] == go) return static_cast<uint16_t>(i + 1);
            }
            return 0xFFFF;
        }
        const char* getActorName(uint16_t actorId) const {
            if (actorId == PLAYER_ACTOR_ID) return "player";
            uint16_t objectIndex = actorId - 1;
            if (objectIndex < m_objectNames.size()) return m_objectNames[objectIndex];
            return nullptr;
        }
        bool getActorPosition(uint16_t actorId, psyqo::Vec3& outPosition) const {
            if (actorId == PLAYER_ACTOR_ID) {
                outPosition = m_playerPosition;
                return true;
            }

            GameObject* go = getActorGameObject(actorId);
            if (!go) return false;
            outPosition = go->position;
            return true;
        }
        const psyqo::Vec3& getPlayerActorPosition() const { return m_playerPosition; }
        bool setActorPosition(uint16_t actorId, const psyqo::Vec3& position) {
            if (actorId == PLAYER_ACTOR_ID) {
                setPlayerPosition(position.x, position.y, position.z);
                return true;
            }

            GameObject* go = getActorGameObject(actorId);
            if (!go) return false;

            int32_t dx = position.x.value - go->position.x.value;
            int32_t dy = position.y.value - go->position.y.value;
            int32_t dz = position.z.value - go->position.z.value;

            go->position = position;
            go->aabbMinX += dx; go->aabbMaxX += dx;
            go->aabbMinY += dy; go->aabbMaxY += dy;
            go->aabbMinZ += dz; go->aabbMaxZ += dz;
            go->setDynamicMoved(true);
            return true;
        }
        bool getActorRotation(uint16_t actorId, psyqo::Vec3& outRotation) const {
            if (actorId == PLAYER_ACTOR_ID) {
                outRotation.x = static_cast<psyqo::FixedPoint<12>>(playerRotationX);
                outRotation.y = static_cast<psyqo::FixedPoint<12>>(playerRotationY);
                outRotation.z = static_cast<psyqo::FixedPoint<12>>(playerRotationZ);
                return true;
            }

            GameObject* go = getActorGameObject(actorId);
            if (!go) return false;

            auto fastAtan2 = [](int32_t sinVal, int32_t cosVal) {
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
            };

            outRotation.x.value = 0;
            outRotation.z.value = 0;
            psyqo::Angle angleY = fastAtan2(go->rotation.vs[0].z.raw(), go->rotation.vs[0].x.raw());
            outRotation.y = static_cast<psyqo::FixedPoint<12>>(angleY);
            return true;
        }
        bool setActorRotation(uint16_t actorId, const psyqo::Vec3& rotation) {
            if (actorId == PLAYER_ACTOR_ID) {
                setPlayerRotation(rotation.x, rotation.y, rotation.z);
                return true;
            }

            GameObject* go = getActorGameObject(actorId);
            if (!go) return false;

            psyqo::Angle rx = static_cast<psyqo::Angle>(rotation.x);
            psyqo::Angle ry = static_cast<psyqo::Angle>(rotation.y);
            psyqo::Angle rz = static_cast<psyqo::Angle>(rotation.z);
            static psyqo::Trig<> trig;
            auto matY = psyqo::SoftMath::generateRotationMatrix33(ry, psyqo::SoftMath::Axis::Y, trig);
            auto matX = psyqo::SoftMath::generateRotationMatrix33(rx, psyqo::SoftMath::Axis::X, trig);
            auto matZ = psyqo::SoftMath::generateRotationMatrix33(rz, psyqo::SoftMath::Axis::Z, trig);
            auto temp = psyqo::SoftMath::multiplyMatrix33(matY, matX);
            go->rotation = psxsplash::transposeMatrix33(psyqo::SoftMath::multiplyMatrix33(temp, matZ));
            return true;
        }
        bool isNavLoaded() const { return m_navRegions.isLoaded(); }
        uint16_t getActorNavRegion(uint16_t actorId) const {
            if (!m_navRegions.isLoaded()) return NAV_NO_REGION;
            if (actorId == PLAYER_ACTOR_ID) return m_playerNavRegion;

            psyqo::Vec3 actorPosition;
            if (!getActorPosition(actorId, actorPosition)) return NAV_NO_REGION;
            return m_navRegions.findRegionNearest(actorPosition.x.value, actorPosition.y.value, actorPosition.z.value);
        }
        bool getNavRegionCenter(uint16_t regionIndex, psyqo::Vec3& outPosition) const {
            int32_t x = 0;
            int32_t y = 0;
            int32_t z = 0;
            if (!m_navRegions.getRegionCenter(regionIndex, x, y, z)) return false;

            outPosition.x.value = x;
            outPosition.y.value = y;
            outPosition.z.value = z;
            return true;
        }
        bool findActorPath(uint16_t actorId, uint16_t targetActorId, NavPath& outPath) const {
            psyqo::Vec3 targetPosition;
            if (!getActorPosition(targetActorId, targetPosition)) {
                outPath.stepCount = 0;
                return false;
            }
            return findActorPathToPosition(actorId, targetPosition, outPath);
        }
        bool findActorPathToPosition(uint16_t actorId, const psyqo::Vec3& targetPosition, NavPath& outPath) const {
            outPath.stepCount = 0;
            if (!m_navRegions.isLoaded()) return false;

            uint16_t startRegion = getActorNavRegion(actorId);
            uint16_t endRegion = m_navRegions.findRegionNearest(targetPosition.x.value, targetPosition.y.value, targetPosition.z.value);
            if (startRegion == NAV_NO_REGION || endRegion == NAV_NO_REGION) return false;

            return m_navRegions.findPath(startRegion, endRegion, outPath);
        }

        bool isActorAgent(uint16_t actorId) const {
            auto* agent = findAgent(actorId);
            return agent && (agent->flags & AGENT_FLAG_REGISTERED) != 0;
        }
        bool isActorAgentEnabled(uint16_t actorId) const {
            auto* agent = findAgent(actorId);
            return agent && (agent->flags & AGENT_FLAG_ENABLED) != 0;
        }
        bool isActorMoving(uint16_t actorId) const {
            auto* agent = findAgent(actorId);
            return agent && (agent->flags & AGENT_FLAG_MOVING) != 0;
        }
        bool setActorAgentEnabled(uint16_t actorId, bool enabled) {
            if (!isValidActor(actorId)) return false;
            auto* agentPtr = ensureAgent(actorId);
            if (!agentPtr) return false;

            auto& agent = *agentPtr;
            agent.flags |= AGENT_FLAG_REGISTERED;
            if (enabled) agent.flags |= AGENT_FLAG_ENABLED;
            else {
                agent.flags &= ~(AGENT_FLAG_ENABLED | AGENT_FLAG_MOVING | AGENT_FLAG_TARGET_ACTOR);
                agent.path.stepCount = 0;
                agent.currentPathIndex = 0;
                agent.targetActorId = 0xFFFF;
                agent.targetArrived = false;
            }

            if (agent.moveSpeed16 == 0) agent.moveSpeed16 = m_defaultAgentMoveSpeed16;
            if (agent.stopDistance.value == 0) agent.stopDistance = m_defaultAgentStopDistance;
            return true;
        }
        bool moveActorToPosition(uint16_t actorId, const psyqo::Vec3& targetPosition) {
            if (!setActorAgentEnabled(actorId, true)) return false;

            auto& agent = *findAgent(actorId);
            agent.flags &= ~AGENT_FLAG_TARGET_ACTOR;
            agent.flags |= AGENT_FLAG_MOVING;
            agent.targetActorId = 0xFFFF;
            agent.targetArrived = false;
            agent.targetPosition = targetPosition;
            agent.repathCounter = 0;
            return rebuildAgentPath(actorId, agent);
        }
        bool moveActorToActor(uint16_t actorId, uint16_t targetActorId) {
            if (!isValidActor(targetActorId)) return false;
            if (!setActorAgentEnabled(actorId, true)) return false;

            auto& agent = *findAgent(actorId);
            // Setting the target it already follows again (a script calling
            // SetTarget every frame) keeps the arrival, so it fires only once.
            if ((agent.flags & AGENT_FLAG_TARGET_ACTOR) == 0 || agent.targetActorId != targetActorId) {
                agent.targetArrived = false;
            }
            agent.flags |= AGENT_FLAG_MOVING | AGENT_FLAG_TARGET_ACTOR;
            agent.targetActorId = targetActorId;
            agent.repathCounter = 0;
            return rebuildAgentPath(actorId, agent);
        }
        void stopActor(uint16_t actorId) {
            auto* agentPtr = findAgent(actorId);
            if (!agentPtr) return;

            auto& agent = *agentPtr;
            agent.flags &= ~(AGENT_FLAG_MOVING | AGENT_FLAG_TARGET_ACTOR);
            agent.currentPathIndex = 0;
            agent.repathCounter = 0;
            agent.targetActorId = 0xFFFF;
            agent.targetArrived = false;
            agent.path.stepCount = 0;
        }
        bool setActorMoveSpeed(uint16_t actorId, psyqo::FixedPoint<12> speed) {
            if (!isValidActor(actorId)) return false;
            auto* agent = ensureAgent(actorId);
            if (!agent) return false;
            agent->flags |= AGENT_FLAG_REGISTERED;
            agent->moveSpeed16 = toUFixed16(speed) << movemath::SPEED_SHIFT;
            return true;
        }
        psyqo::FixedPoint<12> getActorMoveSpeed(uint16_t actorId) const {
            psyqo::FixedPoint<12> speed;
            if (actorId >= m_agentStates.size()) return speed;
            auto* agent = findAgent(actorId);
            speed.value = movemath::wholeSpeed(agent ? agent->moveSpeed16 : m_defaultAgentMoveSpeed16);
            return speed;
        }
        bool getActorTarget(uint16_t actorId, uint16_t& outTargetActor) const {
            outTargetActor = 0xFFFF;
            auto* agent = findAgent(actorId);
            if (!agent) return false;
            if ((agent->flags & AGENT_FLAG_TARGET_ACTOR) == 0 || !isValidActor(agent->targetActorId)) return false;
            outTargetActor = agent->targetActorId;
            return true;
        }

        // ---- State machine API ----
        AgentState getActorAgentState(uint16_t actorId) const {
            auto* agent = findAgent(actorId);
            return agent ? agent->currentState : AGENT_STATE_IDLE;
        }
        void setActorAgentState(uint16_t actorId, AgentState newState);

        // ---- Vision / hearing config API ----
        void setActorVisionRange(uint16_t actorId, psyqo::FixedPoint<12> range) {
            auto* ag = ensureAgent(actorId);
            if (!ag) return;
            ag->visionRange.value = toUFixed16(range);
            if (ag->visionRange.value > 0) ag->flags |= AGENT_FLAG_HAS_VISION;
            else ag->flags &= ~AGENT_FLAG_HAS_VISION;
        }
        psyqo::FixedPoint<12> getActorVisionRange(uint16_t actorId) const {
            psyqo::FixedPoint<12> r; r.value = 0;
            if (auto* ag = findAgent(actorId)) r.value = ag->visionRange.value;
            return r;
        }
        void setActorVisionAngleCos(uint16_t actorId, int16_t cosAngleFP12) {
            if (auto* ag = ensureAgent(actorId)) ag->visionCosAngle = cosAngleFP12;
        }
        void setActorHearingRange(uint16_t actorId, psyqo::FixedPoint<12> range) {
            auto* ag = ensureAgent(actorId);
            if (!ag) return;
            ag->hearingRange.value = toUFixed16(range);
            if (ag->hearingRange.value > 0) ag->flags |= AGENT_FLAG_HAS_HEARING;
            else ag->flags &= ~AGENT_FLAG_HAS_HEARING;
        }
        psyqo::FixedPoint<12> getActorHearingRange(uint16_t actorId) const {
            psyqo::FixedPoint<12> r; r.value = 0;
            if (auto* ag = findAgent(actorId)) r.value = ag->hearingRange.value;
            return r;
        }
        void setActorAlertTimeout(uint16_t actorId, uint16_t frames) {
            if (auto* ag = ensureAgent(actorId)) ag->alertTimeoutFrames = frames;
        }

        // ---- Vision check (public for Lua CanSee) ----
        bool canActorSeeActor(uint16_t observerActorId, uint16_t targetActorId) const;
        bool canActorHearActor(uint16_t observerActorId, uint16_t targetActorId) const;

        // ---- Last known position ----
        bool getActorLastKnownPos(uint16_t actorId, psyqo::Vec3& outPos) const {
            auto* ag = findAgent(actorId);
            if (!ag) return false;
            if (!ag->lastKnownValid) return false;
            outPos = ag->lastKnownPos;
            return true;
        }

        // ---- Patrol waypoints ----
        void addActorWaypoint(uint16_t actorId, const psyqo::Vec3& wp) {
            auto* ag = ensureAgent(actorId);
            if (!ag) return;
            if (ag->waypointCount >= 8) return;
            ag->waypoints[ag->waypointCount++] = wp;
            if (ag->waypointCount > 0) ag->flags |= AGENT_FLAG_HAS_PATROL;
        }
        void clearActorWaypoints(uint16_t actorId) {
            auto* ag = findAgent(actorId);
            if (!ag) return;
            ag->waypointCount = 0;
            ag->waypointIndex = 0;
            ag->flags &= ~AGENT_FLAG_HAS_PATROL;
        }
        void setActorPatrolEnabled(uint16_t actorId, bool enabled) {
            if (enabled) {
                if (auto* ag = ensureAgent(actorId)) ag->flags |= AGENT_FLAG_HAS_PATROL;
            } else if (auto* ag = findAgent(actorId)) {
                ag->flags &= ~AGENT_FLAG_HAS_PATROL;
            }
        }

        // Get object name by index (returns nullptr if no name table or out of range)
        const char* getObjectName(uint16_t index) const {
            if (index < m_objectNames.size()) return m_objectNames[index];
            return nullptr;
        }

        // Find first object with matching name (linear scan, case-sensitive)
        GameObject* findObjectByName(const char* name) const;

        // Clip handle by name (-1 if none): "clip" looks in the scene's clips and
        // then the loaded banks', "bank/clip" in that bank only.
        int findAudioClipByName(const char* name) const;

        // Named sample banks (soundbank.hh). loadSoundBank reads BANKS/<name>.SPB
        // off the disc now, from Lua; false, with the reason printed, when it
        // cannot. Loaded banks go with the scene.
        bool loadSoundBank(const char* name);
        bool unloadSoundBank(const char* name);
        bool soundBankLoaded(const char* name) const { return m_audio.isBankLoaded(name); }

        // Get audio clip name by index (returns nullptr if out of range)
        const char* getAudioClipName(int index) const {
            if (index >= 0 && index < (int)m_audioClipNames.size()) return m_audioClipNames[index];
            return nullptr;
        }

#if PSXSPLASH_FEATURE_SKIN
        // Skinned mesh accessors (for Lua API and renderer)
        int findSkinAnimByObjectName(const char* name) const;
        int skinAnimOfObject(uint16_t objectIndex) const;  // -1 when it is not skinned
        SkinAnimSet& getSkinAnimSet(int index) { return m_skinAnimSets[index]; }
        SkinAnimState& getSkinAnimState(int index) { return m_skinAnimStates[index]; }
        int getSkinnedMeshCount() const { return m_skinnedMeshCount; }
#endif

        // Point lights (for the Lua API). The renderer reads the same array.
        // Without the lights feature there are none, and anything that looks
        // one up (Light.*, light tracks) gets nullptr and skips it.
#if PSXSPLASH_FEATURE_LIGHTS
        int findPointLight(const char* name) const;
#endif
#if PSXSPLASH_FEATURE_PARTICLES
        ParticleSystem* getParticleSystem() { return &m_particleSystem; }
#endif
        PointLight* getPointLight(int index) {
#if PSXSPLASH_FEATURE_LIGHTS
            return (index >= 0 && index < m_pointLightCount) ? &m_pointLights[index] : nullptr;
#else
            (void)index;
            return nullptr;
#endif
        }

        // Public API for game systems
        // Interaction system - call from Lua or native code
        void triggerInteraction(GameObject* interactable);

        // GameObject state control with events
        void setObjectActive(GameObject* go, bool active);

        // Spawn pools (v35+). Always built: the table is a few bytes and the
        // Lua functions answer nil / false / 0, 0 when a scene has none.
        const SpawnPools& spawnPools() const { return m_spawnPools; }
        // Index of `go` in the object table, or -1 for a pointer that is not one of its objects.
        int objectIndexOf(const GameObject* go) const;

        // Public accessors for Lua API
#if PSXSPLASH_FEATURE_MOVIE
        // Movie.Play: queues the movie for the end of this frame.
        bool requestMovie(const MoviePlayer::Request& request) { return m_movie.request(request); }
        bool isMovieBusy() const { return m_movie.busy(); }
        uint32_t movieFramesShown() const { return m_movie.framesShown(); }
        // Movie.Stop: false when no movie plays.
        bool stopMovie() { return m_movie.askStop(); }
        // What the drive reads at now: 1 or 2, or 0 on a build that has no drive.
        int readSpeed();
        // Points a request at a 16-bit UI image and draws that image behind the scene.
        bool setMovieBehind(int element, MoviePlayer::Request& request);
        // One frame of the movie playing, if there is one; false when there is none.
        bool tickMovie(psyqo::GPU& gpu);
        // Movie.PlayOn: a small movie on a mesh, the game carrying on.
        bool playMovieOn(const char* name, const GameObject* target, const MovieTexture::Options& options);
        bool playMovieOnImage(const char* name, int element, const MovieTexture::Options& options);
        void stopMovieOn();
#endif
        // A movie is streaming off the drive: nothing else may send it a command.
#if PSXSPLASH_FEATURE_MOVIE
        bool movieStreaming() const { return m_movie.playing(); }
#else
        bool movieStreaming() const { return false; }
#endif
        Controls& getControlsPlayer1() { return m_controls[0]; }
        Controls& getControlsPlayer2() { return m_controls[1]; }
        // Player 1..8 (inputmap::slotForPlayer), nullptr for anything else.
        Controls* getControls(int player) {
            return (player >= 1 && player <= inputmap::MAX_PLAYERS) ? &m_controls[player - 1] : nullptr;
        }
        Camera& getCamera() { return m_currentCamera; }
        Lua& getLua() { return L; }
        AudioManager& getAudio() { return m_audio; }
        MusicManager& getMusic() { return m_music; }

        // The Player's action table (Player.SetAction). Controllers driving
        // another actor keep the built-in bindings.
        playeractions::Bindings& playerBindings() { return m_playerBindings; }

        // Jump launch speed (units per second) and gravity (units per second^2),
        // as the scene loaded them or Player.SetProperty set them.
        int32_t getPlayerJumpVelocity() const { return m_jumpVelocityPerSec; }
        int32_t getPlayerGravity() const { return m_gravityPerSec2; }
        void setPlayerJump(int32_t velocityPerSec, int32_t gravityPerSec2) {
            m_jumpVelocityPerSec = velocityPerSec;
            m_gravityPerSec2 = gravityPerSec2;
            m_terminalVelocity = jumpmath::terminalVelocity(m_gravityPerSec2, m_jumpVelocityPerSec);
        }

        // Player.SetMoveYaw: the way Forward walks, instead of the way the player
        // faces, until cleared or the next scene.
        void setPlayerMoveYaw(psyqo::Angle yaw) {
            m_moveYaw = yaw;
            m_hasMoveYaw = true;
        }
        void clearPlayerMoveYaw() { m_hasMoveYaw = false; }

        // The way the player walked in the last frame. False when standing.
        bool getPlayerMoveDirection(psyqo::Angle& yaw) const;

        // m_isGrounded is what a jump needs, and stays true for a moment past a
        // ledge. This is false there.
        bool isPlayerGrounded() const;
        // Units (raw 20.12) per second, up positive. 0 on the ground.
        int32_t getPlayerVerticalSpeed() const { return isPlayerGrounded() ? 0 : -m_vertical.velocity; }
        void setPlayerVerticalSpeed(int32_t upPerSec);

        // Controls enable/disable (Lua-driven)
        void setControlsEnabledPlayer1(bool enabled) { m_controlsEnabled[0] = enabled; }
        bool isControlsEnabledPlayer1() const { return m_controlsEnabled[0]; }

        void setControlsEnabledPlayer2(bool enabled) { m_controlsEnabled[1] = enabled; }
        bool isControlsEnabledPlayer2() const { return m_controlsEnabled[1]; }

        // Actor-parented input: bind a controller (player 0..7) to any actor.
        // Players 0 and 1 default to the player actor, so binding to
        // PLAYER_ACTOR_ID reproduces the classic behaviour (full locomotion:
        // gravity/jump/nav). Binding to another actor drives that actor's
        // transform directly. Players 2..7 (multitap slots) drive nothing until
        // bound (0xFFFF, no actor).
        void setControlBoundActor(int player, uint16_t actorId) {
            if (player >= 0 && player < inputmap::MAX_PLAYERS) m_controlBoundActor[player] = actorId;
        }
        uint16_t getControlBoundActor(int player) const {
            return (player >= 0 && player < inputmap::MAX_PLAYERS) ? m_controlBoundActor[player] : PLAYER_ACTOR_ID;
        }

        // enable/disable (Lua-driven)
        void setCameraFollowPlayer(bool enabled) { m_cameraFollowsPlayer = enabled; }
        void setCameraFollowActor(uint16_t actorId) {
            if (isValidActor(actorId)) {
                m_cameraFollowActor = actorId;
                m_cameraFollowsPlayer = true;
            }
        }
        uint16_t getCameraFollowActor() const { return m_cameraFollowActor; }

#if PSXSPLASH_FEATURE_BACKGROUNDS
        // Baked backgrounds (Background.* in Lua). Showing one puts the camera
        // at its pose and stops the camera following; hiding it restores the
        // follow and H as they were before the first Show.
        bool showBackground(const char* name);
        void hideBackground();
        const char* currentBackground() const { return m_backgrounds.name(m_backgrounds.current()); }
#endif

        // Interactable access (for Lua API)
        Interactable* getInteractable(uint16_t index) {
            if (index < m_interactables.size()) return m_interactables[index];
            return nullptr;
        }

        // The interactable a press of the interact button uses now, or nullptr.
        Interactable* getInteractTarget() const { return m_interactTarget; }

#if PSXSPLASH_FEATURE_COLLISION
        CollisionSystem& collisionSystem() { return m_collisionSystem; }
#endif

        // Player
        psyqo::Vec3& getPlayerPosition();
        void setPlayerPosition(psyqo::FixedPoint<12> x, psyqo::FixedPoint<12> y, psyqo::FixedPoint<12> z);
        psyqo::Vec3 getPlayerRotation();
        void setPlayerRotation(psyqo::FixedPoint<12> x, psyqo::FixedPoint<12> y, psyqo::FixedPoint<12> z);

        // Rooms (Room.* in Lua), numbered from 0. The exporter's catch-all room,
        // the last one in the pack, is not one of them.
        int roomCount() const { return m_roomCount > 1 ? m_roomCount - 1 : 0; }
        void setRoomVisible(int room, bool visible, bool force = false) {
            roommath::setRoomState(m_roomStates.data(), m_hiddenRoomCount, m_forcedRoomCount,
                                   room, roommath::roomStateFor(visible, force));
        }
        bool isRoomVisible(int room) const { return m_roomStates[room] != roommath::ROOM_HIDDEN; }
        // The room the camera is in, -1 when it is in none.
        int currentRoom() const { return m_currentRoom; }

        // Scene loading (for multi-scene support)
        void requestSceneLoad(int sceneIndex);
        int getCurrentSceneIndex() const { return m_currentSceneIndex; }

        /// Authored network scene id from the splashpack (v22+), or 0 when the
        /// pack predates it / the exporter left it unset. 0 means the caller
        /// should fall back to the derived hash.
        uint32_t getAuthoredSceneHash() const { return m_authoredSceneHash; }

        // Most recent gpu.now() timestamp (a free-running hardware timer sample).
        // Differs across independently-booted consoles, so it seeds the network
        // host-election tiebreak.
        uint32_t getFrameTimestamp() const { return m_lastFrameTime; }

        /// Load a scene by index.  This is the ONE canonical load path used by
        /// both the initial boot (main.cpp) and runtime scene transitions.
        /// Blanks the screen, shows a loading screen, tears down the old scene,
        /// loads the new splashpack, and initialises.
        /// @param gpu          GPU reference.
        /// @param sceneIndex    Scene to load.
        /// @param isFirstScene  True when called from boot (skips clearScene / free).
        void loadScene(psyqo::GPU& gpu, int sceneIndex, bool isFirstScene = false);

        // Check and process pending scene load (called from GameTick)
        void processPendingSceneLoad();
#if PSXSPLASH_FEATURE_MOVIE
        void startMovie(psyqo::GPU& gpu);
        void finishMovie(psyqo::GPU& gpu, MoviePlayer::Result result);
        void fireMovieComplete(int ref, const char* result, int shown = -1, int dropped = -1);
        bool updateMovie();
        MoviePlayer m_movie;
        MovieTexture m_movieTexture;
        // The scene's video mode while a movie plays in its place at 320x240.
        uint8_t m_movieSceneVideoMode = VIDEO_MODE_320x240;
#endif
#if PSXSPLASH_FEATURE_MUSIC
        // Does what Music.Play or Music.Stop asked for since the last frame.
        void serviceSong(psyqo::GPU& gpu);
#endif
        void settleDrive(psyqo::GPU& gpu);

        // Hot reload for an editor that runs the game over PCdrv: when the
        // archive is read over PCdrv and "reload.flag" exists beside the image
        // at boot, its contents are re-read every few frames, and a change
        // reads the image's index again (the editor rewrote the image) and
        // reloads the current scene, keeping the player where they stand.
        // Absent at boot, nothing is ever polled.
        void pollHotReload();

#if defined(PSXSPLASH_PROFILER)
        // Performance map walk (src/debug/perfmap.hh): with "perfmap.pos" beside the
        // image on the PCdrv host at the first scene, pins the player to each point and yaw in turn and prints
        // the profiler's readings per pose.
        void perfMapSceneStart(bool isFirstScene);
        void perfMapPin();
        void perfMapFrameEnded();
        void perfMapPoseChanged();
        uint8_t* m_perfMapData = nullptr;
        perfmap::Walk m_perfMapWalk;
        uint16_t m_perfMapRegion = NAV_NO_REGION;
        // The scene's camera follow state at the start of the walk, which
        // forces it to the player; put back after "perf done".
        bool m_perfMapSavedFollows = true;
        uint16_t m_perfMapSavedFollowActor = PLAYER_ACTOR_ID;
#endif

        static Random m_random;
        static Random m_randomGenerator;

    private:
        psxsplash::Lua L;
        psxsplash::SplashPackLoader m_loader;
#if PSXSPLASH_FEATURE_COLLISION
        CollisionSystem m_collisionSystem;
#endif
        BVHManager m_bvh;  // Spatial acceleration for frustum culling
        NavRegionSystem m_navRegions;      // Convex region navigation (v7+)
        uint16_t m_playerNavRegion = NAV_NO_REGION; // Current nav region for player

        // Scene type and render path: 0=exterior (BVH), 1=interior (room/portal)
        uint16_t m_sceneType = 0;

        // Room/portal data (v11+ interior scenes). Pointers into splashpack data.
        const RoomData* m_rooms = nullptr;
        uint16_t m_roomCount = 0;
        const PortalData* m_portals = nullptr;
        uint16_t m_portalCount = 0;
        const TriangleRef* m_roomTriRefs = nullptr;
        uint16_t m_roomTriRefCount = 0;
        const RoomCell* m_roomCells = nullptr;
        uint16_t m_roomCellCount = 0;
        const RoomPortalRef* m_roomPortalRefs = nullptr;
        uint16_t m_roomPortalRefCount = 0;
        eastl::vector<uint8_t> m_roomStates;   // per room, a roommath::RoomState (Room.SetVisible)
        int m_hiddenRoomCount = 0;             // ROOM_HIDDEN entries in m_roomStates
        int m_forcedRoomCount = 0;             // ROOM_FORCED entries in m_roomStates
        int m_currentRoom = -1;                // as currentRoom(); onRoomChange fires when it moves

        eastl::vector<LuaFile*> m_luaFiles;
        eastl::vector<GameObject*> m_gameObjects;

        // Object name table (v9+): parallel to m_gameObjects, points into splashpack data
        eastl::vector<const char*> m_objectNames;

        // Audio clip name table (v10+): parallel to audio clips, points into splashpack data
        eastl::vector<const char*> m_audioClipNames;

        // Component arrays
        eastl::vector<Interactable*> m_interactables;
        Interactable* m_interactTarget = nullptr;
        bool m_anyLeaveWalkable = false;  // some object's script has onLeaveWalkable
        eastl::vector<Interactable> m_legacyInteractables;  // pre-v27 packs only

        // Audio system
        AudioManager m_audio;
        ReverbSystem m_reverb;
        // The room the player starts in, as GameTick would pick it on the first
        // frame (nav region's room, else the smallest room around the player).
        int startRoom() const;
        // The player's body box: what collisions, triggers and reverb zones test.
        AABB playerBox() const;
        MusicManager m_music;
#if PSXSPLASH_FEATURE_STREAMING
        WorldStreamer m_worldStreamer;
#endif

#if PSXSPLASH_FEATURE_CUTSCENE
        // Cutscene playback
        Cutscene m_cutscenes[MAX_CUTSCENES];
        int m_cutsceneCount = 0;
        CutscenePlayer m_cutscenePlayer;

        Animation m_animations[MAX_ANIMATIONS];
        int m_animationCount = 0;
        AnimationPlayer m_animationPlayer;
#endif

#if PSXSPLASH_FEATURE_SKIN
        SkinAnimSet  m_skinAnimSets[MAX_SKINNED_MESHES];
        SkinAnimState m_skinAnimStates[MAX_SKINNED_MESHES];
        int m_skinnedMeshCount = 0;
#endif

#if PSXSPLASH_FEATURE_UI
        UISystem m_uiSystem;
#endif
#if PSXSPLASH_FEATURE_SPRITES
        SpriteSystem m_spriteSystem;
        TileSystem m_tileSystem;
#endif
#if PSXSPLASH_FEATURE_BACKGROUNDS
        BackgroundSystem m_backgrounds;
        bool m_bgFollowWas = false;
        int32_t m_bgHWas = 0;
        bool showBackgroundIndex(int i);
#endif
#if PSXSPLASH_FEATURE_PARTICLES
        ParticleSystem m_particleSystem;
#endif
        SpawnPools m_spawnPools;
#if PSXSPLASH_FEATURE_TERRAIN
        // Heightmap terrains, pointing into the splashpack.
        Terrain m_terrains[MAX_SCENE_TERRAINS];
        int m_terrainCount = 0;
#endif
        uint32_t m_authoredSceneHash = 0;

#if PSXSPLASH_FEATURE_LIGHTS
        PointLight m_pointLights[MAX_SCENE_LIGHTS];
        const char* m_pointLightNames[MAX_SCENE_LIGHTS];
        int m_pointLightCount = 0;
#endif
        const uint8_t* m_startSounds = nullptr;  // startsound.hh, in the splashpack, until they play
        void playStartSounds();
        // Platforms that move (v40+, movingplatform.hh), copied out of the splashpack.
        MovingPlatform m_movingPlatforms[MAX_MOVING_PLATFORMS];
        psyqo::Vec3 m_movingPlatformAt[MAX_MOVING_PLATFORMS];  // the object where its regions are now
        uint16_t m_movingPlatformsAway = 0;  // bit i: platform i's object is off and its regions are out of reach
        int m_movingPlatformCount = 0;
        void initMovingPlatforms(const uint8_t* table);
        void moveMovingPlatforms();
        LodRecord* m_lods = nullptr;  // in the splashpack
        uint16_t m_lodCount = 0;
        uint16_t m_lodVersions = 0;  // game objects that are versions of others
#if PSXSPLASH_FEATURE_SHADOWS
        ShadowRecord m_shadows[MAX_SCENE_SHADOWS];
        int m_shadowCount = 0;
#endif
#if PSXSPLASH_FEATURE_SHINE
        // Shine record of each object by object index, nullptr for the dull
        // ones; the records live in splashpack data.
        eastl::vector<const ShineRecord*> m_shineByObject;
#endif
#ifdef PSXSPLASH_MEMOVERLAY
        MemOverlay m_memOverlay;
#endif

        psxsplash::Controls m_controls[inputmap::MAX_PLAYERS];  // m_controls[i] reads player i + 1

        psxsplash::Camera m_currentCamera;
        // The loaded scene's header set the camera's projection H, so it ends
        // with the scene (screenmode.hh sceneStartProjectionH).
        bool m_sceneSetProjectionH = false;

        psyqo::Vec3 m_playerPosition;
        psyqo::Angle playerRotationX, playerRotationY, playerRotationZ;

        psyqo::FixedPoint<12, uint16_t> m_playerHeight;

        int32_t m_playerRadius;
        // Splashpack units: velocities per second, gravity per second^2 (see jumpmath.hh).
        jumpmath::VerticalMotion m_vertical;
        psyqo::Angle m_moveYaw;
        bool m_hasMoveYaw = false;
        int32_t m_playerWalkX = 0, m_playerWalkY = 0;  // Controls::walkX, walkY of the last frame
        psyqo::Angle m_playerWalkYaw;                  // and the yaw they went by
        int32_t m_gravityPerSec2;
        int32_t m_jumpVelocityPerSec;
        int32_t m_terminalVelocity;
        bool m_isGrounded;

        // Frame timing
        uint32_t m_lastFrameTime;         // gpu.now() timestamp of previous frame
        int32_t m_dt12;                   // Frame delta in 4.12 fixed-point (4096 = one 30fps frame)

        bool freecam = false;
        bool m_controlsEnabled[2] = { true, true };    // Lua can disable all player input
        playeractions::Bindings m_playerBindings;      // reset on scene load
        // actor each controller drives
        uint16_t m_controlBoundActor[inputmap::MAX_PLAYERS] = {
            PLAYER_ACTOR_ID, PLAYER_ACTOR_ID, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF};
        // Whether any enabled controller drives the player actor.
        bool playerDrivenByController() const;
        bool m_cameraFollowsPlayer = true; // False when scene has no nav regions (freecam/cutscene mode)
        uint16_t m_cameraFollowActor = PLAYER_ACTOR_ID; // Which actor the camera follows (default: player)

        // Static font pointer (set from main.cpp)
        static psyqo::Font<>* s_font;

        // Scene transition state
        int m_currentSceneIndex = 0;
        int m_pendingSceneIndex = -1;        // -1 = no pending load
        static constexpr int HOT_RELOAD_TAG_MAX = 16;
        static constexpr uint8_t HOT_RELOAD_PERIOD = 15;  // frames between polls
        bool m_hotReloadWatch = false;
        bool m_hotReloadKeepPose = false;
        bool m_hotReloadIndex = false;  // the next load reads the archive index first
        uint8_t m_hotReloadCountdown = 0;
        uint8_t m_hotReloadTagLen = 0;
        uint8_t m_hotReloadTag[HOT_RELOAD_TAG_MAX];
        // Reads reload.flag into `tag`; false when it does not exist.
        bool readHotReloadTag(uint8_t* tag, uint8_t& len);
        uint8_t* m_currentSceneData = nullptr; // Owned pointer to loaded splashpack data
        uint32_t m_currentSceneSize = 0;        // Its size in bytes, for bounds checks
        PaletteCycler m_paletteCycler;

        // ---- Agent runtime (native AI: pathing, perception, state machine) ----
        static constexpr uint8_t AGENT_FLAG_REGISTERED    = 0x01;
        static constexpr uint8_t AGENT_FLAG_ENABLED       = 0x02;
        static constexpr uint8_t AGENT_FLAG_MOVING        = 0x04;
        static constexpr uint8_t AGENT_FLAG_TARGET_ACTOR  = 0x08;
        static constexpr uint8_t AGENT_FLAG_HAS_VISION    = 0x10;
        static constexpr uint8_t AGENT_FLAG_HAS_HEARING   = 0x20;
        static constexpr uint8_t AGENT_FLAG_HAS_PATROL    = 0x40;
        static constexpr uint8_t AGENT_FLAG_TARGET_SEEN   = 0x80;
        static constexpr uint8_t AGENT_REPATH_INTERVAL    = 10;

        struct AgentRuntimeState {
            // ---- Movement core ----
            uint8_t  flags            = 0;
            uint8_t  currentPathIndex = 0;
            uint8_t  repathCounter    = 0;
            // ---- State machine ----
            AgentState currentState   = AGENT_STATE_IDLE;
            AgentState previousState  = AGENT_STATE_IDLE;
            // ---- Patrol ----
            uint8_t  waypointIndex    = 0;
            uint8_t  waypointCount    = 0;
            // ---- Vision throttle ----
            uint8_t  visionCheckCounter = 0;
            // ---- IDs ----
            uint16_t targetActorId    = 0xFFFF;
            uint16_t sensedActorId    = 0xFFFF;  // whom the alert state below is about
            // ---- Timers ----
            uint16_t stateTimer       = 0;   // frames in current state
            uint16_t alertCountdown   = 0;   // frames until onTargetLost fires
            // ---- Movement tuning ----
            int32_t  moveSpeed16      = 0;   // sixteenths of a raw unit per frame
            psyqo::FixedPoint<12, uint16_t> stopDistance = 0;
            uint16_t carryX = 0;  // what agentmath::step has left below one unit
            uint16_t carryZ = 0;
            // ---- Vision/hearing config ----
            psyqo::FixedPoint<12, uint16_t> visionRange  = 0;  // 0 = disabled
            int16_t  visionCosAngle   = 0;   // fp12 dot threshold (4096=0 deg, 0=90 deg, -4096=180 deg)
            psyqo::FixedPoint<12, uint16_t> hearingRange = 0;  // 0 = disabled
            uint16_t alertTimeoutFrames = 90;  // the editor's default, for an agent made by a script
            uint8_t  visionRegionDepth = 0;  // max nav region BFS hops for LOS
            bool     targetArrived    = false;  // onTargetReached fired for the followed actor (agentmath)
            bool     seenFired        = false;  // onTargetSeen fired since the target was last lost
            bool     lastKnownValid   = false;  // lastKnownPos was set
            // ---- Per-state animation clips ----
            uint8_t  stateAnimClip[AGENT_STATE_COUNT] = {};  // 0xFF = none
            // ---- Positions ----
            psyqo::Vec3 targetPosition  = {};
            psyqo::Vec3 lastKnownPos    = {};
            // ---- Pathfinding ----
            NavPath  path               = {};
            // ---- Patrol waypoints (up to 8) ----
            psyqo::Vec3 waypoints[8]    = {};
        };

        bool cutsceneDrivesCamera() const {
#if PSXSPLASH_FEATURE_CUTSCENE
            return m_cutscenePlayer.isPlaying() && m_cutscenePlayer.hasCameraTracks();
#else
            return false;
#endif
        }

        // System update methods (called from GameTick)
        void updateInteractionSystem();
        // Picks the version of each object with levels of detail for this frame.
        void updateLods();
        void processEnableDisableEvents();
        void checkLeaveWalkable();
        // Drive a non-player actor's transform from a controller (actor-parented input).
        void driveActorWithController(int controllerIndex, uint16_t actorId);
        void initializeAgentStates(const SplashpackSceneSetup& sceneSetup);
        void tickAgents();
        void tickAgentStateMachine(uint16_t actorId, AgentRuntimeState& agent);
        void tickAgentVisionHearing(uint16_t actorId, AgentRuntimeState& agent);
        // Sets the agent going to its last known position, if it has one.
        static void walkToLastKnown(AgentRuntimeState& agent);
        void fireAgentEvent(uint16_t actorId, const char* eventName);
        void fireAgentEventWithArg(uint16_t actorId, const char* eventName, uint16_t argActorId);
        void fireAgentEventWithIndex(uint16_t actorId, const char* eventName, int argInt);
        void applyAgentStateAnimation(uint16_t actorId, AgentRuntimeState& agent, AgentState newState);
        bool rebuildAgentPath(uint16_t actorId, AgentRuntimeState& agent) {
            agent.path.stepCount = 0;
            agent.currentPathIndex = 0;

            if (!m_navRegions.isLoaded()) return false;

            if (agent.flags & AGENT_FLAG_TARGET_ACTOR) {
                if (!getActorPosition(agent.targetActorId, agent.targetPosition)) return false;
            }

            if (!findActorPathToPosition(actorId, agent.targetPosition, agent.path)) return false;
            agent.currentPathIndex = (agent.path.stepCount > 1) ? 1 : 0;
            return true;
        }
      public:
        // The next point of the shortest way along `path` from `from` to `target`, which is the last one and
        // returns true (NavRegionSystem::nextCorner).
        bool nextPathPoint(const NavPath& path, int& index, psyqo::Vec3 from, const psyqo::Vec3& target,
                           psyqo::Vec3& out) const {
            out = target;
            if (m_navRegions.nextCorner(path, index, from.x.value, from.z.value, out.x.value, out.z.value)) return true;
            const uint16_t region = m_navRegions.findRegionClosest(out.x.value, from.y.value, out.z.value);
            out.y = from.y;
            if (region != NAV_NO_REGION) out.y.value = m_navRegions.getFloorY(out.x.value, out.z.value, region);
            return false;
        }

      private:
        // Where the agent at `position` walks to next, in X and Z: a corner on its way, or the target when the
        // way there is straight. False without a path.
        bool getAgentWaypoint(AgentRuntimeState& agent, uint16_t region, const psyqo::Vec3& position,
                              psyqo::Vec3& outWaypoint, bool& outLast) const {
            if ((agent.flags & AGENT_FLAG_MOVING) == 0 || agent.path.stepCount <= 0) return false;
            int index = agent.currentPathIndex;
            for (int i = agent.path.stepCount - 1; i >= index; i--)
                if (agent.path.regions[i] == region) index = i + 1;
            outWaypoint = agent.targetPosition;
            outLast = m_navRegions.nextCorner(agent.path, index, position.x.value, position.z.value,
                                              outWaypoint.x.value, outWaypoint.z.value);
            agent.currentPathIndex = index;
            return true;
        }
        void clearScene();  // Deallocate current scene objects

        const uint16_t m_coyoteTimeDistance = 24; // How far you can fall and still jump

        // VRAM/SPU upload from separate data files (v20+)
        void uploadVramData(uint8_t* vramData, int vramSize);
        void uploadSpuData(uint8_t* spuData, int spuSize);
        // The bank read itself, with the drive already awake.
        bool readSoundBank(const char* name);

        // Agent runtime state, indexed by actorId. The index is sized at scene
        // load; a state is only allocated for actors that are agents (the player,
        // splashpack agents, and any actor a script first configures as one), so
        // a scene full of props pays one pointer per object. States never move
        // once allocated, so references stay valid across Lua callbacks.
        eastl::vector<AgentRuntimeState*> m_agentStates;
        AgentRuntimeState* findAgent(uint16_t actorId) {
            return actorId < m_agentStates.size() ? m_agentStates[actorId] : nullptr;
        }
        const AgentRuntimeState* findAgent(uint16_t actorId) const {
            return actorId < m_agentStates.size() ? m_agentStates[actorId] : nullptr;
        }
        AgentRuntimeState* ensureAgent(uint16_t actorId);
        void freeAgentStates();
        int32_t m_defaultAgentMoveSpeed16 = 0;
        psyqo::FixedPoint<12, uint16_t> m_defaultAgentStopDistance = 0;
    };
}  // namespace psxsplash
