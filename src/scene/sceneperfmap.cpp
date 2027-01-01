#include "../debug/perfmap.hh"
#include "../debug/profiler.hh"
#include "../render/renderer.hh"
#include "scenemanager.hh"

#if defined(PSXSPLASH_PROFILER)
#include "common/syscalls/syscalls.h"
#endif

#if PSXSPLASH_FEATURE_STREAMING
#include "../storage/worldstreamer.hh"
#endif

using namespace psyqo::trig_literals;
using namespace psyqo::fixed_point_literals;
using namespace psxsplash;

// ============================================================================
// PERFORMANCE MAP WALK (profiler dev builds, src/debug/perfmap.hh)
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
