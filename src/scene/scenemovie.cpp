#include "../storage/cdromhelper.hh"
#include "../storage/fileloader_archive.hh"
#include "../render/renderer.hh"
#include "scenemanager.hh"
#include "../audio/songplayer.hh"

#if PSXSPLASH_FEATURE_STREAMING
#include "../storage/streamreader.hh"
#endif

using namespace psyqo::trig_literals;
using namespace psyqo::fixed_point_literals;
using namespace psxsplash;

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
