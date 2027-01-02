#include "renderer.hh"
#include "facing.hh"
#include "../core/usedfeatures.hh"

#if PSXSPLASH_FEATURE_PARTICLES
#include "../effects/particlesystem.hh"
#endif

#include "../effects/fade.hh"
#include "../storage/fileloader.hh"
#include "otdepth.hh"
#include "roommath.hh"
#include "../effects/palettecycler.hh"

#include <EASTL/array.h>
#include <EASTL/vector.h>

#include <psyqo/alloc.h>
#include <psyqo/fixed-point.hh>
#include <psyqo/gte-kernels.hh>
#include <psyqo/gte-registers.hh>
#include <psyqo/hardware/gpu.hh>
#include <psyqo/kernel.hh>
#include <psyqo/matrix.hh>
#include <psyqo/primitives/common.hh>
#include <psyqo/primitives/control.hh>
#include <psyqo/primitives/triangles.hh>
#include <psyqo/gte-math.hh>
#include <psyqo/soft-math.hh>
#include <psyqo/trigonometry.hh>
#include <psyqo/vector.hh>
#include <psyqo/xprintf.h>

#include "common/hardware/pcsxhw.h"
#include "common/syscalls/syscalls.h"

#include "../math/gtemath.hh"
#if PSXSPLASH_FEATURE_LIGHTS
#include "lightgte.hh"
#endif
#include "../effects/screenfx.hh"
#include "../mesh/skinmesh.hh"
#include "../sprites/spritesystem.hh"
#include "../sprites/tilesystem.hh"
#if PSXSPLASH_FEATURE_BACKGROUNDS
#include "../sprites/backgroundsystem.hh"
#endif
#include "../ui/uisystem.hh"
#ifdef PSXSPLASH_MEMOVERLAY
#include "../debug/memoverlay.hh"
#endif
#ifdef PSXSPLASH_PROFILER
#include "../debug/profiler.hh"
#endif
#include "internal.hh"

// psxsplash_callOnStack(fn, arg, top): fn(arg) with the stack below top. The
// frame keeps the 16 bytes under the saved sp/ra free, as o32 lets the callee
// store its arguments there.
__asm__(R"(
    .section .text.psxsplash_callOnStack, "ax", @progbits
    .global psxsplash_callOnStack
    .type psxsplash_callOnStack, @function
    .set push
    .set noreorder
psxsplash_callOnStack:
    addiu $a2, $a2, -24
    sw    $sp, 16($a2)
    sw    $ra, 20($a2)
    move  $sp, $a2
    jalr  $a0
    move  $a0, $a1
    lw    $ra, 20($sp)
    lw    $sp, 16($sp)
    jr    $ra
    nop
    .set pop
    .size psxsplash_callOnStack, . - psxsplash_callOnStack
)");

psxsplash::Renderer* psxsplash::Renderer::instance = nullptr;

// Found by a debugger scanning RAM for its magic; layout in capturetag.hh.
// Used so that it stays in the image even if nothing read it.
__attribute__((used, aligned(4))) volatile psxsplash::CaptureTagControl psxsplash::g_captureTag = {
    {'P', 'S', 'X', 'S', 'P', 'T', 'A', 'G'}, 1, 0, 0, 0};

void psxsplash::Renderer::beginCaptureTags() {
    m_tagOn = g_captureTag.enabled != 0;
    m_tagCount = m_tagSkipped = 0;
}

void psxsplash::Renderer::endCaptureTags() {
    if (!m_tagOn) return;
    g_captureTag.tagged = m_tagCount;
    g_captureTag.skipped = m_tagSkipped;
}

// Last inserts into the far bucket, so the CLUT uploads precede every primitive
// of the frame. GP0(E6h) applies to CPU-to-VRAM transfers too: with the trail's
// forced mask bit still set from the last frame, every uploaded CLUT entry
// would get bit 15 (black would stop being transparent). So the uploads run
// with the mask from the source, and the trail's setting is put back after them.
void psxsplash::Renderer::emitPaletteUploads(OT& ot, Balloc& balloc) {
    if (!m_paletteCycler) return;
    const int32_t farBucket = int32_t(m_otSize) - 1;
    if (ScreenFx::get().maskForced()) {
        auto& set = balloc.allocateFragment<psyqo::Prim::MaskControl>();
        set.primitive = psyqo::Prim::MaskControl(psyqo::Prim::MaskControl::ForceSet);
        ot.insert(set, farBucket);
    }
    m_paletteCycler->emit(ot, balloc, farBucket);
    auto& plain = balloc.allocateFragment<psyqo::Prim::MaskControl>();
    plain.primitive = psyqo::Prim::MaskControl(psyqo::Prim::MaskControl::FromSource);
    ot.insert(plain, farBucket);
}

// The tag words go right after the fragment, in the same DMA packet: frag was
// the last fragment allocated, so the next bump allocation is contiguous with
// it, and its header's word count grows by 2. Tagging stops for a primitive
// whenever less than a quarter of the bump allocator would be left: the
// frame's remaining primitives keep at least that (twice the reserve under
// which splitTriangle refuses), and the frame never asserts or overruns for a
// tag. Such primitives are drawn untagged and counted in g_captureTag.skipped.
void psxsplash::Renderer::appendCaptureTag(psyqo::Fragments::ChainEntry& frag, unsigned fragBytes, const Tri& tri,
                                           int32_t zIndex, unsigned kind, Balloc& balloc) {
    if (balloc.remaining() < sizeof(CaptureTagWords) + (m_bumpSize >> 2)) {
        m_tagSkipped++;
        return;
    }
    auto& tag = balloc.allocate<CaptureTagWords>();
    if (reinterpret_cast<uint8_t*>(&tag) != reinterpret_cast<uint8_t*>(&frag) + fragBytes) {
        // Not contiguous (cannot happen with the emitters below): leave the
        // primitive untagged; the 8 bytes stay unused.
        m_tagSkipped++;
        return;
    }
    // The pieces of a split triangle are copies, outside the object's list:
    // they carry the triangle they were split from.
    const Tri* t = &tri;
    uint32_t index = (t >= m_tagPolys && t < m_tagPolys + m_tagPolyCount) ? (uint32_t)(t - m_tagPolys) : m_tagRoot;
    // The slot the insert used: it clamps z to the table.
    int32_t slot = zIndex < 0 ? 0 : zIndex >= (int32_t)m_otSize ? (int32_t)m_otSize - 1 : zIndex;
    tag.w[0] = captureTagWord1(kind, m_tagObj, index);
    tag.w[1] = captureTagWord2(m_tagObj, (uint32_t)slot);
#ifdef PS1_PC_PORT
    frag.size += 2;
#else
    frag.head += 2u << 24;
#endif
    m_tagCount++;
}

void psxsplash::Renderer::Init(psyqo::GPU& gpuInstance) {
    psyqo::Kernel::assert(instance == nullptr,
                          "A second initialization of Renderer was tried");
    clear<Register::TRX, Safe>();
    clear<Register::TRY, Safe>();
    clear<Register::TRZ, Safe>();
    const ScreenMode& screen = currentScreen();
    write<Register::OFX, Safe>(uint32_t(screen.width / 2) << 16);
    write<Register::OFY, Safe>(uint32_t(screen.height / 2) << 16);
    write<Register::H, Safe>(scaledProjectionH(kReferenceScreenLines / 2, screen));
    if (!instance) { instance = new Renderer(gpuInstance); }
}

psyqo::GPU::Configuration psxsplash::Renderer::GpuConfig(uint8_t videoMode) {
    const ScreenMode mode = screenModeFor(videoMode);
    psyqo::GPU::Configuration config;
    config.set(mode.interlaced ? psyqo::GPU::Resolution::W640 : psyqo::GPU::Resolution::W320)
        .set(psyqo::GPU::VideoMode::AUTO)
        .set(psyqo::GPU::ColorMode::C15BITS)
        .set(mode.interlaced ? psyqo::GPU::Interlace::INTERLACED : psyqo::GPU::Interlace::PROGRESSIVE);
    return config;
}

void psxsplash::Renderer::ClearFramebuffers(psyqo::GPU& gpu) {
    const ScreenMode& screen = currentScreen();
    psyqo::Prim::FastFill ff(psyqo::Color{.r = 0, .g = 0, .b = 0});
    ff.rect = psyqo::Rect{0, 0, screen.width, screen.height};
    gpu.sendPrimitive(ff);
    if (!screen.interlaced) {
        ff.rect = psyqo::Rect{0, 256, screen.width, screen.height};
        gpu.sendPrimitive(ff);
    }
    gpu.pumpCallbacks();
}

void psxsplash::Renderer::SetVideoMode(uint8_t videoMode) {
    const ScreenMode mode = screenModeFor(videoMode);
    const ScreenMode& cur = currentScreen();
    if (mode.width == cur.width && mode.height == cur.height && mode.interlaced == cur.interlaced) return;
    // GP1(00h) inside reinitialize resets the GPU: nothing may be in flight.
    m_gpu.waitChainIdle();
    // Show from y 0 before the mode changes. reinitialize sets the new mode
    // (GP1(08h)) before it moves the display start, and PCSX-Redux sizes the
    // display from the start the mode finds: 480 lines from y 256 wrap past
    // VRAM, and it keeps a 32-line display from then on. The screen is about
    // to be cleared anyway.
    psyqo::Hardware::GPU::Ctrl = 0x05000000;
    m_gpu.reinitialize(GpuConfig(videoMode));  // turns the display on again
    setCurrentScreen(mode);
    m_gpu.enableScissor();
    write<Register::OFX, Safe>(uint32_t(mode.width / 2) << 16);
    write<Register::OFY, Safe>(uint32_t(mode.height / 2) << 16);
    // Fades, bars and shake cover the new screen; 640x480 has one buffer, so no trail.
    ScreenFx::get().setScreen(mode.width, mode.height, !mode.interlaced);
    if (m_currentCamera) setProjectionH(screenProjH());
    ClearFramebuffers(m_gpu);
    // This frame's chain is already queued for the next flip, drawn and
    // cleared for the old mode. Send an empty frame instead.
    const uint8_t parity = m_gpu.getParity();
    if (m_ots[parity]) m_ots[parity]->clear();
    frameClear(m_clear[parity].primitive);
}

void psxsplash::Renderer::frameClear(psyqo::Prim::FastFill& ff) {
    if (currentScreen().interlaced)
        m_gpu.getClear(ff, m_clearcolor);
    else
        m_gpu.getNextClear(ff, m_clearcolor);
}

int32_t psxsplash::Renderer::screenProjH() const {
    return scaledProjectionH(m_currentCamera->GetProjectionH(), currentScreen());
}

void psxsplash::Renderer::Configure(uint32_t otSize, uint32_t bumpSize) {
    if (otSize == 0) otSize = DEFAULT_ORDERING_TABLE_SIZE;
    if (bumpSize == 0) bumpSize = DEFAULT_BUMP_ALLOCATOR_SIZE;
    if (m_otSize != 0) {
        psyqo::Kernel::assert(otSize <= m_otSize && bumpSize <= m_bumpSize,
                              "Scene needs larger render buffers than the first one: re-export the whole project");
        return;
    }
    m_otSize = otSize;
    m_bumpSize = (bumpSize + 3) & ~3u;
    for (int i = 0; i < 2; i++) {
        m_ots[i] = new OT(new psyqo::Fragments::ChainEntry[m_otSize + 1], m_otSize);
        m_ballocs[i] = new Balloc(new uint32_t[m_bumpSize / 4], m_bumpSize);
    }
    write<Register::ZSF3, Safe>(m_otSize / 3);
    write<Register::ZSF4, Safe>(m_otSize / 4);
}

void psxsplash::Renderer::ReserveVisibleRanges(uint32_t count) {
    if (count <= m_visibleCapacity) return;
    delete[] m_visibleRanges;
    m_visibleRanges = new RefRange[count];
    m_visibleCapacity = count;
}

// A line through the kernel's putchar can take longer than a frame, about 7000
// cycles a character in OpenBIOS. PCSX-Redux has a port for characters.
static void report(const char* format, ...) {
    char line[256];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    if (pcsx_present()) {
        for (const char* c = line; *c; c++) pcsx_putc(*c);
    } else {
        ramsyscall_printf("%s", line);
    }
}

void psxsplash::Renderer::reportPeaks() {
    // Run over PCdrv, the engine tells the editor what a scene really used, at
    // most once a second and only when a peak grew. A disc prints nothing.
    if (m_frameCount % 60 != 0 || reportsHeld() || !FileLoader::Get().overPCdrv()) return;
    // And how many triangles it lost or bent over that second, when any.
    // The clip, split, threshold, refused and full fields go last, so parsers of the fields before them keep working.
    if (m_lost.ot || m_lost.skinNear || m_lost.leaf || m_lost.clamp || m_lost.clip || m_lost.split || m_lost.refused ||
        m_lost.full)
        report(
            "psxsplash: render lost ot %u skinnear %u leaf %u clamp %u of %u tris clip %u split %u eq %u %u refused %u full %u\n",
            m_lost.ot, m_lost.skinNear, m_lost.leaf, m_lost.clamp, m_lost.tris, m_lost.clip, m_lost.split, m_lost.eqLo,
            m_lost.eqHi, m_lost.refused, m_lost.full);
    m_lost = LostCounts();
    if (m_peakZ == m_reportedZ && m_peakBump == m_reportedBump) return;
    m_reportedZ = m_peakZ;
    m_reportedBump = m_peakBump;
    report("psxsplash: render peak depth %d of %u, bump %u of %u\n", (int)m_peakZ, m_otSize, m_peakBump, m_bumpSize);
}

void psxsplash::Renderer::SetCamera(psxsplash::Camera& camera) {
    m_currentCamera = &camera;
    // Update GTE H register to match camera's projection distance
    setProjectionH(scaledProjectionH(camera.GetProjectionH(), currentScreen()));
}

void psxsplash::Renderer::setProjectionH(int32_t h) {
    write<Register::H, Unsafe>(h);
    m_projH = h;
    m_splitZ = (h >> 1) * SPLIT_NEAR;
    m_nearSZ = (h >> 1) + 1;
}

void psxsplash::Renderer::SetFog(const FogConfig& fog) {
    m_fog = fog;
    // Always use fog color as the GPU clear/back color
    m_clearcolor = fog.color;
    if (fog.enabled) {
        m_fog.fogFarSZ = 20000 / fog.density;
    } else {
        m_fog.fogFarSZ = 0;
    }
}

psyqo::Vec3 psxsplash::Renderer::computeCameraViewPos() {
    ::clear<Register::TRX, Safe>();
    ::clear<Register::TRY, Safe>();
    ::clear<Register::TRZ, Safe>();
    writeSafe<PseudoRegister::Rotation>(m_currentCamera->GetRotation());
    writeSafe<PseudoRegister::V0>(-m_currentCamera->GetPosition());
    Kernels::mvmva<Kernels::MX::RT, Kernels::MV::V0, Kernels::TV::TR>();
    const psyqo::Vec3 position = readSafe<PseudoRegister::SV>();
    prepareFacing();
    return position;
}

// Once a frame: the turn and the view matrix of each facing mode.
void psxsplash::Renderer::prepareFacing() {
    static_assert(sizeof(psyqo::Matrix33) == 9 * sizeof(int32_t));
    const psyqo::Matrix33& view = m_currentCamera->GetRotation();
    psyqo::Matrix33 heading;
    m_currentCamera->GetHeading(&heading);
    // The heading matrix is world to view: its last row is where the camera looks.
    facing::uprightTurn(heading.vs[2].x.raw(), heading.vs[2].z.raw(), &m_facingTurn[0].vs[0].x.value);
    facing::fullTurn(&view.vs[0].x.value, &m_facingTurn[1].vs[0].x.value);
    for (int i = 0; i < 2; i++) psyqo::GteMath::multiplyMatrix33(m_facingTurn[i], view, &m_facingView[i]);
}

// turn * the object's rotation without its heading. RT, V0, IR and MAC are clobbered.
__attribute__((noinline)) void psxsplash::Renderer::composeFacing(const GameObject* obj, const psyqo::Matrix33& turn,
                                                                  psyqo::Matrix33* out) {
    psyqo::Matrix33 own;
    if (facing::withoutHeading(&obj->rotation.vs[0].x.value, &own.vs[0].x.value)) {
        psyqo::GteMath::multiplyMatrix33(own, turn, out);
    } else {
        *out = turn;
    }
}

void psxsplash::Renderer::setupObjectTransform(
    GameObject* obj, const psyqo::Vec3& cameraPosition) {
    ::clear<Register::TRX, Safe>();
    ::clear<Register::TRY, Safe>();
    ::clear<Register::TRZ, Safe>();
    writeSafe<PseudoRegister::Rotation>(m_currentCamera->GetRotation());
    writeSafe<PseudoRegister::V0>(obj->position);
    Kernels::mvmva<Kernels::MX::RT, Kernels::MV::V0, Kernels::TV::TR>();
    psyqo::Vec3 objectPosition = readSafe<PseudoRegister::SV>();
    objectPosition.x += cameraPosition.x;
    objectPosition.y += cameraPosition.y;
    objectPosition.z += cameraPosition.z;
    psyqo::Matrix33 finalMatrix;
    // Arguments are reversed against the old MatrixMultiplyGTE: that one loaded
    // its FIRST argument into RT and so computed matA * matB, while GteMath
    // computes out = m2 * m1. Same clobber set (RT, V0, IR1-3, MAC1-3), and RT
    // is rewritten immediately below either way.
#if PSXSPLASH_FEATURE_LIGHTS
    const psyqo::Matrix33* drawnRotation = &obj->rotation;
    psyqo::Matrix33 faced;
#endif
    const uint32_t facingMode = obj->facing();
    if (facingMode == facing::OFF) {
        psyqo::GteMath::multiplyMatrix33(obj->rotation, m_currentCamera->GetRotation(), &finalMatrix);
    } else {
        const int k = facingMode != facing::UPRIGHT;
        composeFacing(obj, m_facingView[k], &finalMatrix);
#if PSXSPLASH_FEATURE_LIGHTS
        // The lights are moved into the space of the mesh as drawn. Here, before RT is loaded.
        if (m_lightCount > 0 && obj->isDynamicLit()) {
            composeFacing(obj, m_facingTurn[k], &faced);
            drawnRotation = &faced;
        }
#endif
    }
    writeSafe<PseudoRegister::Translation>(objectPosition);
    writeSafe<PseudoRegister::Rotation>(finalMatrix);
#if PSXSPLASH_FEATURE_SHADOWS
    setCasterCap(obj);
#endif

#if PSXSPLASH_FEATURE_LIGHTS
    m_objLit = false;
    if (m_lightCount > 0 && obj->isDynamicLit()) beginObjectLights(obj, *drawnRotation);
#endif
#if PSXSPLASH_FEATURE_SHINE
    m_objShine = nullptr;
    if (m_shineByObject) {
        const uint32_t i = uint32_t(obj - m_shineFirstObject);
        if (i < m_shineObjectCount) m_objShine = m_shineByObject[i];
        m_objPolys = obj->polygons;
        if (m_objShine) {
            const ShineRecord* r = m_objShine;
            m_shineHalf = r->blend == SHINE_HALF;
            __builtin_memcpy(&m_shineTPage, &r->tpage, sizeof(uint16_t));
            m_shineTPage.set(m_shineHalf ? psyqo::Prim::TPageAttr::HalfBackAndHalfFront
                                         : psyqo::Prim::TPageAttr::FullBackAndFullFront);
            m_shineClut = psyqo::PrimPieces::ClutIndex(r->clutX, r->clutY);
            m_shineGrey = r->strength * 0x010101u;
        }
    }
#endif
}

// ============================================================================
// Render paths
// ============================================================================

uint8_t psxsplash::Renderer::beginFrame() {
    // Re-sync GTE H register each frame (supports dynamic FOV / cutscene H tracks)
    setProjectionH(screenProjH());
    ScreenFx::get().beginFrame();
    beginSplitFrame();
    uint8_t parity = m_gpu.getParity();
    auto& ot = *m_ots[parity]; auto& balloc = *m_ballocs[parity];
    notePeakBump(balloc);
    balloc.reset();
    auto& ditherCmd = balloc.allocateFragment<psyqo::Prim::TPage>();
    ditherCmd.primitive.attr.setDithering(true);
    ditherCmd.primitive.attr.set(psyqo::Prim::TPageAttr::FullBackAndFullFront);
    ot.insert(ditherCmd, m_otSize - 1);
    beginCaptureTags();
    return parity;
}

void psxsplash::Renderer::endFrame(uint8_t parity) {
    auto& ot = *m_ots[parity]; auto& clear = m_clear[parity]; auto& balloc = *m_ballocs[parity];
    // Sprites go in before the UI: both head-insert, so inserting the UI
    // later is what keeps it on top within its band.
    ScreenFx::get().drawWorld(ot, balloc, parity, m_otSize);
#if PSXSPLASH_FEATURE_SPRITES
    if (m_tileSystem) m_tileSystem->renderOT(ot, balloc);
    if (m_spriteSystem) m_spriteSystem->renderOT(ot, balloc);
#endif
#if PSXSPLASH_FEATURE_UI
    if (m_uiSystem) m_uiSystem->renderOT(m_gpu, ot, balloc);
#endif
#ifdef PSXSPLASH_MEMOVERLAY
    if (m_memOverlay) m_memOverlay->renderOT(ot, balloc);
#endif
#ifdef PSXSPLASH_PROFILER
    psxsplash::debug::Profiler::getInstance().renderOT(ot, balloc);
#endif
    endCaptureTags();
    frameClear(clear.primitive);
    emitPaletteUploads(ot, balloc);
    m_gpu.chain(clear); m_gpu.chain(ot);
#if PSXSPLASH_FEATURE_UI
    if (m_uiSystem) m_uiSystem->renderText(m_gpu);
#endif
#ifdef PSXSPLASH_MEMOVERLAY
    if (m_memOverlay) m_memOverlay->renderText(m_gpu);
#endif
#ifdef PSXSPLASH_PROFILER
    psxsplash::debug::Profiler::getInstance().renderText(m_gpu);
#endif
    ScreenFx::get().drawOverlay(m_gpu, balloc);
    reportPeaks();
    m_frameCount++;
}

void psxsplash::Renderer::renderMovedObjects(eastl::vector<GameObject*>& objects, const Frustum& frustum,
                                             const psyqo::Vec3& cameraPosition, int32_t fogFarSZ,
                                             OT& ot, Balloc& balloc) {
    for (size_t oi = 0; oi < objects.size(); oi++) {
        GameObject* obj = objects[oi];
        if (!obj->isDrawn() || !obj->inOwnPass()) continue;
        if (obj->isSkinned()) continue;
        if (inHiddenRoom(obj)) continue;
        if (!inView(frustum, *obj)) continue;
        setupObjectTransform(obj, cameraPosition);
        tagObject(oi, obj);
        RENDER_LOST(m_lost.tris += obj->polyCount);
        onScratchpadStack([&] {
            drawObject(obj, fogFarSZ, ot, balloc);
        });
    }
}

void psxsplash::Renderer::Render(eastl::vector<GameObject*>& objects) {
    psyqo::Kernel::assert(m_currentCamera != nullptr, "PSXSPLASH: Tried to render without an active camera");
    uint8_t parity = beginFrame();
    auto& ot = *m_ots[parity]; auto& balloc = *m_ballocs[parity];

    psyqo::Vec3 cameraPosition = computeCameraViewPos();
    int32_t fogFarSZ = m_fog.fogFarSZ;
    beginFade(fogFarSZ);
#if PSXSPLASH_FEATURE_SHINE
    beginShineFrame(ot, balloc);
#endif
#if PSXSPLASH_FEATURE_SHADOWS
    if (features::used(Feature::Shadows)) prepareShadows(objects, cameraPosition, fogFarSZ);
#endif
    for (auto& obj : objects) {
        if (!obj->isDrawn()) continue;
        if (obj->isSkinned()) continue;
        setupObjectTransform(obj, cameraPosition);
        tagObject(&obj - objects.data(), obj);
        RENDER_LOST(m_lost.tris += obj->polyCount);
        onScratchpadStack([&] {
            drawObject(obj, fogFarSZ, ot, balloc);
        });
    }
#if PSXSPLASH_FEATURE_TERRAIN
    if (m_terrainCount) {
        Frustum frustum;
        m_currentCamera->ExtractFrustum(frustum);
        renderTerrains(objects, frustum, fogFarSZ, ot, balloc);
    }
#endif
#if PSXSPLASH_FEATURE_SKIN
    if (features::used(Feature::Skin)) renderSkinnedObjects(objects, cameraPosition, fogFarSZ, ot, balloc);
#endif
#if PSXSPLASH_FEATURE_SHADOWS
    if (features::used(Feature::Shadows)) renderShadows(ot, balloc);
#endif
    // After the world: in a shared bucket the last insert draws first, so a
    // triangle at a layer's own depth stays in front of it.
#if PSXSPLASH_FEATURE_BACKGROUNDS
    if (m_backgroundSystem) m_backgroundSystem->renderOT(ot, balloc, m_otSize);
#endif
#if PSXSPLASH_FEATURE_PARTICLES
    if (m_particleSystem)
        m_particleSystem->renderOT(m_currentCamera->GetRotation(), cameraPosition, screenProjH(),
                                   m_nearSZ, (int32_t)m_otSize, fogFarSZ, ot, balloc);
#endif
    endFrame(parity);
}

void psxsplash::Renderer::RenderWithBVH(eastl::vector<GameObject*>& objects, const BVHManager& bvh) {
    psyqo::Kernel::assert(m_currentCamera != nullptr, "PSXSPLASH: Tried to render without an active camera");
    if (!bvh.isLoaded()) { Render(objects); return; }
    uint8_t parity = beginFrame();
    auto& ot = *m_ots[parity]; auto& balloc = *m_ballocs[parity];

    Frustum frustum; m_currentCamera->ExtractFrustum(frustum);
    int visibleCount = bvh.cullFrustum(frustum, m_visibleRanges, m_visibleCapacity);
    psyqo::Vec3 cameraPosition = computeCameraViewPos();
    int32_t fogFarSZ = m_fog.fogFarSZ;
    beginFade(fogFarSZ);
#if PSXSPLASH_FEATURE_SHINE
    beginShineFrame(ot, balloc);
#endif
#if PSXSPLASH_FEATURE_SHADOWS
    if (features::used(Feature::Shadows)) prepareShadows(objects, cameraPosition, fogFarSZ);
#endif
    RefObject last;
    onScratchpadStack([&] { drawRefs(objects, bvh.triangleRefs(), m_visibleRanges, visibleCount, last, frustum, cameraPosition, fogFarSZ, ot, balloc); });

    // Second pass: render dynamically-moved objects (their BVH references are stale)
    // and those with levels of detail, which have none.
    // Uses per-object AABB frustum test then renders all triangles - like the non-BVH path.
    renderMovedObjects(objects, frustum, cameraPosition, fogFarSZ, ot, balloc);
#if PSXSPLASH_FEATURE_TERRAIN
    if (m_terrainCount) renderTerrains(objects, frustum, fogFarSZ, ot, balloc);
#endif

#if PSXSPLASH_FEATURE_SKIN
    if (features::used(Feature::Skin)) renderSkinnedObjects(objects, cameraPosition, fogFarSZ, ot, balloc, &frustum);
#endif
#if PSXSPLASH_FEATURE_SHADOWS
    if (features::used(Feature::Shadows)) renderShadows(ot, balloc);
#endif
#if PSXSPLASH_FEATURE_PARTICLES
    if (m_particleSystem)
        m_particleSystem->renderOT(m_currentCamera->GetRotation(), cameraPosition, screenProjH(),
                                   m_nearSZ, (int32_t)m_otSize, fogFarSZ, ot, balloc);
#endif

    // After the world: in a shared bucket the last insert draws first, so a
    // triangle at a layer's own depth stays in front of it.
#if PSXSPLASH_FEATURE_BACKGROUNDS
    if (m_backgroundSystem) m_backgroundSystem->renderOT(ot, balloc, m_otSize);
#endif
    endFrame(parity);
}

void psxsplash::Renderer::VramUpload(const uint16_t* imageData, int16_t posX,
                                     int16_t posY, int16_t width, int16_t height) {
    psyqo::Rect uploadRect{.a = {.x = posX, .y = posY}, .b = {width, height}};
    m_gpu.uploadToVRAM(imageData, uploadRect);
}
