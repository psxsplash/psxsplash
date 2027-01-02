#include <utility>

#include "../core/usedfeatures.hh"
#include "../storage/cdromhelper.hh"
#include "../storage/fileloader_archive.hh"
#include "../ui/loadingscreen.hh"
#include "../luaapi/luaapi.hh"
#include "../storage/memorycardmanager.hh"
#include "../net/networkmanager.hh"
#include "../debug/profiler.hh"
#include "../render/renderer.hh"
#include "../audio/songplayer.hh"
#include "internal.hh"

#if PSXSPLASH_FEATURE_STREAMING
#include "../storage/streamreader.hh"
#include "../storage/streamselftest.hh"
#include "../storage/worldstreamer.hh"
#endif

using namespace psyqo::trig_literals;
using namespace psyqo::fixed_point_literals;
using namespace psxsplash;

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
    if (features::used(Feature::Music)) SongPlayer::Get().compact();
#endif

    if (loading.isActive()) loading.updateProgress(gpu, 10);

    // Reads a file of the scene, and the loading screen's images move meanwhile.
    // `from` and `to`: where the loading bar is before and after it, if the file moves the bar.
    struct Ctx { LoadingScreen* ls; psyqo::GPU* gpu; bool bar; };
    const auto read = [&](const char* name, int& size, uint8_t from = 0, uint8_t to = 0) {
        loading.makeRoom(FileLoaderArchive::Get().loadSize(name));
        LoadingScreen::Moving moving(loading, gpu);
        Ctx ctx{&loading, &gpu, to != 0 && loading.isActive()};
        const FileLoader::LoadProgressInfo progress{
            [](uint8_t pct, void* ud) {
                auto* c = static_cast<Ctx*>(ud);
                if (c->bar) c->ls->updateProgress(*c->gpu, pct);
#if PSXSPLASH_FEATURE_NET
                if (features::used(Feature::Net)) NetworkManager::Get().whileLoading();
#endif
            },
            &ctx, from, to
        };
        return FileLoader::Get().LoadFileSyncWithProgress(name, size, &progress);
    };

    {
        char vramFilename[32];
        FileLoader::BuildVramFilename(sceneIndex, vramFilename, sizeof(vramFilename));
        int vramSize = 0;
        uint8_t* vramData = read(vramFilename, vramSize);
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
        uint8_t* spuData = read(spuFilename, spuSize);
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
    uint8_t* newData = read(filename, fileSize, 25, 35);

    loading.stopMoving();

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
    if (features::used(Feature::Movie)) {
        m_movieTexture.stop();
        m_movieTexture.takeOnComplete();
    }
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
    if (!features::used(Feature::Net)) {
        // Not even its memory is there.
    } else if (NetworkManager::Get().isPersistent()) {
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
    if (features::used(Feature::MemCard)) MemoryCardManager::Get().releaseBuffer();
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
    if (features::used(Feature::Cutscene)) m_cutscenePlayer.init(nullptr, 0, nullptr, nullptr);  // Reset cutscene player
    m_animationCount = 0;
    if (features::used(Feature::Cutscene)) m_animationPlayer.init(nullptr, 0);  // Reset animation player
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
    m_movingPlatformCount = 0;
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
    if (features::used(Feature::Sprites)) m_spriteSystem.init();

    // Same for the tilemap: its cells and objects point straight into splashpack
    // data, which is about to be freed and reloaded.
    Renderer::GetInstance().SetTileSystem(nullptr);
    if (features::used(Feature::Sprites)) m_tileSystem.init();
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
    if (features::used(Feature::Particles)) m_particleSystem.unload();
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
