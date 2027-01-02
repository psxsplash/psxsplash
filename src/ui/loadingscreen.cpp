#include "loadingscreen.hh"
#include "../storage/fileloader.hh"
#include <psyqo/kernel.hh>
#include "../render/renderer.hh"
#include "uiimagedraw.hh"
#include "uitriangledraw.hh"

#include <psyqo/hardware/gpu.hh>
#include <psyqo/primitives/rectangles.hh>
#include <psyqo/primitives/misc.hh>
#include <psyqo/primitives/triangles.hh>
#include <psyqo/primitives/sprites.hh>
#include <psyqo/primitives/control.hh>

namespace psxsplash {

static constexpr int16_t kBuffer1Y = 256;

// This file has duplicate code from UISystem... This is terrible...

// ----------------------------------------------------------------
// Load
// ----------------------------------------------------------------
bool LoadingScreen::load(psyqo::GPU& gpu, psyqo::Font<>& systemFont, int sceneIndex, int language) {
    // Build filename using the active backend's naming convention
    char filename[32];
    FileLoader::BuildLoadingFilename(sceneIndex, filename, sizeof(filename));
    int fileSize = 0;
    uint8_t* data = FileLoader::Get().LoadFileSyncIfThere(filename, fileSize);   // most scenes have none
    if (!data || fileSize < (int)sizeof(LoaderPackHeader)) {
        if (data) FileLoader::Get().FreeFile(data);
        return false;
    }

    auto* header = reinterpret_cast<const LoaderPackHeader*>(data);
    if (header->magic[0] != 'L' || header->magic[1] != 'P') {
        FileLoader::Get().FreeFile(data);
        return false;
    }

    // Reject any pack whose layout this build can't parse. A stale .loading
    // file from an older format passes the magic check but has a different
    // struct layout, so parsing it would read garbage offsets and corrupt
    // memory. Treat an unrecognised version as "no loading screen".
    if (header->version < kLoaderPackOldestVersion || header->version > kLoaderPackVersion) {
        FileLoader::Get().FreeFile(data);
        return false;
    }

    m_data = data;
    m_dataSize = fileSize;
    m_font = &systemFont;
    m_active = true;
    m_resW = (int16_t)header->resW;
    m_resH = (int16_t)header->resH;

    // Upload texture atlases and CLUTs to VRAM (before setting DrawingOffset)
    uploadTextures(gpu);

    // Initialize UISystem with the system font and parse the loader pack
    m_ui.init(systemFont);
    m_ui.loadFromSplashpack(data, header->canvasCount, header->fontCount, header->tableOffset);
    m_ui.uploadFonts(gpu);
    applyLanguage(language);

    // Ensure canvas 0 is visible
    if (m_ui.getCanvasCount() > 0) {
        m_ui.setCanvasVisible(0, true);
    }

    // Find the progress bar named "loading"
    findProgressBar();

    return true;
}

// ----------------------------------------------------------------
// Upload atlas/CLUT data to VRAM (RAM -> VRAM blit)
// ----------------------------------------------------------------
void LoadingScreen::uploadTextures(psyqo::GPU& gpu) {
    auto* header = reinterpret_cast<const LoaderPackHeader*>(m_data);

    // Atlas and CLUT entries start right after the header
    const uint8_t* ptr = m_data + sizeof(LoaderPackHeader) + (header->version - 2) * sizeof(uint32_t);

    for (int ai = 0; ai < header->atlasCount; ai++) {
        auto* atlas = reinterpret_cast<const LoaderPackAtlas*>(ptr);
        ptr += sizeof(LoaderPackAtlas);

        if (atlas->pixelDataOffset != 0 && atlas->width > 0 && atlas->height > 0) {
            const uint16_t* pixels = reinterpret_cast<const uint16_t*>(m_data + atlas->pixelDataOffset);
            psyqo::Rect region{.a = {.x = (int16_t)atlas->x, .y = (int16_t)atlas->y},
                               .b = {(int16_t)atlas->width, (int16_t)atlas->height}};
            gpu.uploadToVRAM(pixels, region);
        }
    }

    for (int ci = 0; ci < header->clutCount; ci++) {
        auto* clut = reinterpret_cast<const LoaderPackClut*>(ptr);
        ptr += sizeof(LoaderPackClut);

        if (clut->clutDataOffset != 0 && clut->length > 0) {
            const uint16_t* palette = reinterpret_cast<const uint16_t*>(m_data + clut->clutDataOffset);
            psyqo::Rect region{.a = {.x = (int16_t)(clut->clutX * 16), .y = (int16_t)clut->clutY},
                               .b = {(int16_t)clut->length, 1}};
            gpu.uploadToVRAM(palette, region);
        }
    }
}

// ----------------------------------------------------------------
// Texts in the language the game runs in
// ----------------------------------------------------------------
void LoadingScreen::applyLanguage(int language) {
    if (reinterpret_cast<const LoaderPackHeader*>(m_data)->version < 3) return;
    const uint32_t offset = *reinterpret_cast<const uint32_t*>(m_data + sizeof(LoaderPackHeader));
    if (!offset) return;
    const auto* languages = reinterpret_cast<const LoaderPackLanguages*>(m_data + offset);
    if (language < 2 || language > languages->languageCount) return;
    const auto* text = reinterpret_cast<const uint32_t*>(languages + 1);
    for (int i = 0; i < languages->textCount; i++, text += languages->languageCount) {
        const char* translated = reinterpret_cast<const char*>(m_data + text[language - 1]);
        m_ui.setText(m_ui.getCanvasElementHandle(0, (int)text[0]), translated);
    }
}

// ----------------------------------------------------------------
// Find progress bar
// ----------------------------------------------------------------
void LoadingScreen::findProgressBar() {
    m_hasProgressBar = false;

    int canvasCount = m_ui.getCanvasCount();
    for (int ci = 0; ci < canvasCount; ci++) {
        int handle = m_ui.findElement(ci, "loading");
        if (handle >= 0 && m_ui.getElementType(handle) == UIElementType::Progress) {
            m_hasProgressBar = true;

            m_ui.getPosition(handle, m_barX, m_barY);
            m_ui.getSize(handle, m_barW, m_barH);
            m_ui.getColor(handle, m_barFillR, m_barFillG, m_barFillB);
            m_ui.getProgressBgColor(handle, m_barBgR, m_barBgG, m_barBgB);
            break;
        }
    }
}

// ----------------------------------------------------------------
// Draw a filled rectangle (immediate mode, no DMA chain).
// Coordinates are logical - DrawingOffset shifts them to the target buffer.
// ----------------------------------------------------------------
void LoadingScreen::drawRect(psyqo::GPU& gpu, int16_t x, int16_t y,
                              int16_t w, int16_t h,
                              uint8_t r, uint8_t g, uint8_t b) {
    if (w <= 0 || h <= 0) return;
    psyqo::Prim::Rectangle rect;
    rect.setColor(psyqo::Color{.r = r, .g = g, .b = b});
    rect.position = {.x = x, .y = y};
    rect.size = {.x = w, .y = h};
    rect.setOpaque();
    gpu.sendPrimitive(rect);
}

static void sendSprite(psyqo::GPU& gpu, psyqo::Prim::Sprite& sprite, uint8_t bitDepth) {
    if (texrect::needsCut(sprite.texInfo.u, sprite.size.x, bitDepth)) {
        psyqo::Prim::Sprite rest;
        texrect::cut(sprite, rest);
        gpu.sendPrimitive(rest);
    }
    gpu.sendPrimitive(sprite);
}

// ----------------------------------------------------------------
// Draw a textured image (a sprite at 1:1, else two triangles; sendPrimitive).
// The triangles carry their own TPage; the sprite needs a TPage sent first.
// DrawingOffset shifts logical coordinates to the correct framebuffer.
// ----------------------------------------------------------------
void LoadingScreen::drawImage(psyqo::GPU& gpu, int handle,
                               int16_t x, int16_t y, int16_t w, int16_t h,
                               uint8_t r, uint8_t g, uint8_t b) {
    const UIImageData* img = m_ui.getImageData(handle);
    if (!img) return;

    const psyqo::PrimPieces::TPageAttr tpage = uiimage::texturePage(*img);
    const uiimage::Placed image = {*img, x, y, w, h, {.r = r, .g = g, .b = b}, false};
    if (image.drawnAsSprite()) {
        psyqo::Prim::TPage tp;
        tp.attr = tpage;
        gpu.sendPrimitive(tp);
        psyqo::Prim::Sprite spr;
        image.setSprite(spr);
        sendSprite(gpu, spr, img->bitDepth);
        return;
    }
    for (int i = 0; i < 2; i++) {
        psyqo::Prim::GouraudTexturedTriangle tri;
        image.setTriangle(i, tpage, tri);
        gpu.sendPrimitive(tri);
    }
}

// ----------------------------------------------------------------
// Draw a Triangle element, blended as UISystem::renderElement does: its draw
// mode, then the triangle. The drawing area cuts what lies off the screen.
// ----------------------------------------------------------------
void LoadingScreen::drawTriangle(psyqo::GPU& gpu, int handle) {
    const UITriangleData* data;
    uitriangle::Shape shape;
    if (!m_ui.getTriangle(handle, data, shape)) return;
    const UIBlend blend = m_ui.getBlend(handle);
    if (uitriangle::needsDrawMode(shape, blend)) {
        gpu.sendPrimitive(uitriangle::drawMode(shape, *data, blend));
    }
    uitriangle::sendTriangle(shape, *data, blend, [&](const auto& prim) { gpu.sendPrimitive(prim); });
}

// ----------------------------------------------------------------
// Draw custom-font text via sendPrimitive (TPage + Sprite per glyph).
// DrawingOffset shifts logical coordinates to the correct framebuffer.
// ----------------------------------------------------------------
void LoadingScreen::drawCustomText(psyqo::GPU& gpu, int handle,
                                    int16_t x, int16_t y,
                                    uint8_t r, uint8_t g, uint8_t b) {
    uint8_t fontIdx = m_ui.getTextFontIndex(handle);
    if (fontIdx == 0) return; // system font, not custom
    const UIFontDesc* fd = m_ui.getFontDesc(fontIdx - 1); // 1-based -> 0-based
    if (!fd) return;

    const char* text = m_ui.getText(handle);
    if (!text || !text[0]) return;

    // Set TPage for this font's texture page
    psyqo::Prim::TPage tpCmd;
    tpCmd.attr.setPageX(fd->vramX >> 6);
    tpCmd.attr.setPageY(fd->vramY >> 8);
    tpCmd.attr.set(psyqo::Prim::TPageAttr::Tex4Bits);
    tpCmd.attr.setDithering(false);
    gpu.sendPrimitive(tpCmd);

    // CLUT reference (same as renderProportionalText in UISystem)
    psyqo::Vertex clutPos = {{.x = (int16_t)fd->vramX, .y = (int16_t)fd->clutY}};
    psyqo::PrimPieces::ClutIndex clutIdx(clutPos);
    psyqo::Color color = {.r = r, .g = g, .b = b};

    int glyphsPerRow = 256 / fd->glyphW;
    uint8_t baseV = fd->vramY & 0xFF;

    int16_t cursorX = x;
    while (*text) {
        uint8_t c = (uint8_t)*text++;
        if (c < 32 || c > 127) c = '?';
        uint8_t charIdx = c - 32;
        uint8_t advance = fd->advanceWidths[charIdx];

        if (c == ' ') {
            cursorX += advance;
            continue;
        }

        int charRow = charIdx / glyphsPerRow;
        int charCol = charIdx % glyphsPerRow;
        uint8_t u = (uint8_t)(charCol * fd->glyphW);
        uint8_t v = (uint8_t)(baseV + charRow * fd->glyphH);

        int16_t spriteW = (advance > 0 && advance < fd->glyphW) ? (int16_t)advance : (int16_t)fd->glyphW;

        psyqo::Prim::Sprite sprite;
        sprite.setColor(color);
        sprite.position = {.x = cursorX, .y = y};
        sprite.size = {.x = spriteW, .y = (int16_t)fd->glyphH};
        psyqo::PrimPieces::TexInfo texInfo;
        texInfo.u = u;
        texInfo.v = v;
        texInfo.clut = clutIdx;
        sprite.texInfo = texInfo;
        sendSprite(gpu, sprite, 0);

        cursorX += advance;
    }
}

// ----------------------------------------------------------------
// Render ALL elements to ONE framebuffer at the given VRAM Y offset.
// Uses DrawingOffset so all draw functions use logical coordinates.
// ----------------------------------------------------------------
void LoadingScreen::renderToBuffer(psyqo::GPU& gpu, int16_t yOffset, int16_t areaX, int16_t areaY, int16_t areaW,
                                   int16_t areaH) {
    // Configure GPU drawing area for this framebuffer
    gpu.sendPrimitive(psyqo::Prim::DrawingAreaStart(psyqo::Vertex{{.x = areaX, .y = (int16_t)(yOffset + areaY)}}));
    gpu.sendPrimitive(psyqo::Prim::DrawingAreaEnd(
        psyqo::Vertex{{.x = (int16_t)(areaX + areaW), .y = (int16_t)(yOffset + areaY + areaH)}}));
    gpu.sendPrimitive(psyqo::Prim::DrawingOffset(psyqo::Vertex{{.x = 0, .y = yOffset}}));

    // Clear this buffer to black (Rectangle is shifted by DrawingOffset)
    drawRect(gpu, 0, 0, m_resW, m_resH, 0, 0, 0);

    int canvasCount = m_ui.getCanvasCount();
    for (int ci = 0; ci < canvasCount; ci++) {
        if (!m_ui.isCanvasVisible(ci)) continue;
        int elemCount = m_ui.getCanvasElementCount(ci);

        for (int ei = 0; ei < elemCount; ei++) {
            int handle = m_ui.getCanvasElementHandle(ci, ei);
            if (handle < 0 || !m_ui.isElementVisible(handle)) continue;

            UIElementType type = m_ui.getElementType(handle);
            int16_t x, y, w, h;
            m_ui.getPosition(handle, x, y);
            m_ui.getSize(handle, w, h);
            uint8_t r, g, b;
            m_ui.getColor(handle, r, g, b);

            switch (type) {
            case UIElementType::Box:
                drawRect(gpu, x, y, w, h, r, g, b);
                break;

            case UIElementType::Progress: {
                uint8_t bgr, bgg, bgb;
                m_ui.getProgressBgColor(handle, bgr, bgg, bgb);
                drawRect(gpu, x, y, w, h, bgr, bgg, bgb);

                uint8_t val = m_ui.getProgress(handle);
                int fillW = (int)val * w / 100;
                if (fillW > 0)
                    drawRect(gpu, x, y, (int16_t)fillW, h, r, g, b);
                break;
            }

            case UIElementType::Image:
                drawImage(gpu, handle, x, y, w, h, r, g, b);
                break;

            case UIElementType::Triangle:
                drawTriangle(gpu, handle);
                break;

            case UIElementType::Text: {
                m_ui.getTextPosition(handle, x, y);
                uint8_t fontIdx = m_ui.getTextFontIndex(handle);
                if (fontIdx > 0) {
                    drawCustomText(gpu, handle, x, y, r, g, b);
                } else if (m_font) {
                    m_font->print(gpu, m_ui.getText(handle),
                        {{.x = x, .y = y}},
                        {{.r = r, .g = g, .b = b}});
                }
                break;
            }
            }
        }
    }
}

// ----------------------------------------------------------------
// Images that move
// ----------------------------------------------------------------
// The data port by hand: a transfer by DMA pumps callbacks while it waits.
static void startTransfer(psyqo::GPU& gpu, uint32_t command, int16_t x, int16_t y, int16_t w, int16_t h) {
    gpu.waitReady();
    psyqo::GPU::sendRaw(command);
    psyqo::GPU::sendRaw(uint32_t(y) << 16 | uint32_t(x));
    psyqo::GPU::sendRaw(uint32_t(h) << 16 | uint32_t(w));
}

void LoadingScreen::keepFrames(psyqo::GPU& gpu) {
    if (reinterpret_cast<const LoaderPackHeader*>(m_data)->version < 4) return;
    const uint32_t offset = reinterpret_cast<const uint32_t*>(m_data + sizeof(LoaderPackHeader))[1];
    if (!offset) return;
    const uint32_t count = *reinterpret_cast<const uint32_t*>(m_data + offset);
    const auto* records = reinterpret_cast<const LoaderPackAnim*>(m_data + offset + sizeof(uint32_t));
    const LoaderPackAnim* sources[kMaxAnims];
    uint32_t words = 0;
    for (uint32_t i = 0; i < count && m_animCount < kMaxAnims; i++) {
        const LoaderPackAnim& r = records[i];
        const int handle = m_ui.getCanvasElementHandle(0, r.element);
        if (!m_ui.getImageData(handle) || !m_ui.isElementVisible(handle) || r.frameCount < 2) continue;
        Anim& a = m_anims[m_animCount];
        int16_t x, y, w, h;
        m_ui.getPosition(handle, x, y);
        m_ui.getSize(handle, w, h);
        a.x = x < 0 ? 0 : x;
        a.y = y < 0 ? 0 : y;
        a.w = int16_t((x + w > m_resW ? m_resW : x + w) - a.x);
        a.h = int16_t((y + h > m_resH ? m_resH : y + h) - a.y);
        if (a.w <= 0 || a.h <= 0) continue;
        a.frameCount = r.frameCount;
        a.frameDuration = r.frameDuration ? r.frameDuration : 1;
        a.loop = r.loop != 0;
        a.frame = a.timer = 0;
        sources[m_animCount++] = &r;
        words += a.words() * a.frameCount;
    }
    if (words) m_frames = new uint32_t[words];
    if (!m_frames) {
        m_animCount = 0;
        return;
    }
    uint32_t* out = m_frames;
    for (int i = 0; i < m_animCount; i++) {
        Anim& a = m_anims[i];
        const int handle = m_ui.getCanvasElementHandle(0, sources[i]->element);
        a.frames = out;
        // From the last to the first, which the screen then starts with.
        for (int f = a.frameCount - 1; f >= 0; f--) {
            m_ui.setFrame(handle, sources[i]->firstFrame + f);
            renderToBuffer(gpu, kBuffer1Y, a.x, a.y, a.w, a.h);
            startTransfer(gpu, 0xc0000000, a.x, int16_t(kBuffer1Y + a.y), a.w, a.h);
            while (!(psyqo::Hardware::GPU::Ctrl & uint32_t(0x08000000))) {
            }
            uint32_t* const pixels = out + a.words() * f;
            for (uint32_t n = 0; n < a.words(); n++) pixels[n] = psyqo::Hardware::GPU::Data;
        }
        out += a.words() * a.frameCount;
    }
    m_lastVsync = gpu.getLiveFrameCount();
}

void LoadingScreen::move(psyqo::GPU& gpu) {
    if (!m_frames) return;
    const uint32_t now = gpu.getLiveFrameCount();
    const uint32_t vsyncs = now - m_lastVsync;
    m_lastVsync = now;
    for (int i = 0; i < m_animCount; i++) {
        Anim& a = m_anims[i];
        const uint8_t before = a.frame;
        for (uint32_t v = 0; v < vsyncs; v++) {
            if (++a.timer < a.frameDuration) continue;
            a.timer = 0;
            if (a.frame + 1 < a.frameCount) a.frame++;
            else if (a.loop) a.frame = 0;
        }
        if (a.frame == before) continue;
        const uint32_t* const pixels = a.frames + a.words() * a.frame;
        for (const int16_t yOffset : {int16_t(0), kBuffer1Y}) {
            startTransfer(gpu, 0xa0000000, a.x, int16_t(yOffset + a.y), a.w, a.h);
            for (uint32_t n = 0; n < a.words(); n++) psyqo::GPU::sendRaw(pixels[n]);
        }
    }
}

void LoadingScreen::makeRoom(uint32_t bytes) {
    if (!m_frames) return;
    uint8_t* const room = new uint8_t[bytes];
    if (!room) stopMoving();
    delete[] room;
}

void LoadingScreen::stopMoving() {
    delete[] m_frames;
    m_frames = nullptr;
    m_animCount = 0;
}

LoadingScreen::Moving::Moving(LoadingScreen& screen, psyqo::GPU& gpu) : m_gpu(gpu) {
    if (!screen.m_frames) return;
    LoadingScreen* const moved = &screen;
    psyqo::GPU* const on = &gpu;
    m_timer = gpu.armPeriodicTimer(8000, [moved, on](uint32_t) { moved->move(*on); });
}

LoadingScreen::Moving::~Moving() {
    if (m_timer) m_gpu.cancelTimer(m_timer);
}

// ----------------------------------------------------------------
// Render to both framebuffers, then FREE all loaded data
// ----------------------------------------------------------------
void LoadingScreen::renderInitialAndFree(psyqo::GPU& gpu) {
    if (!m_data) return;

    keepFrames(gpu);

    // Render to framebuffer 0 (Y = 0)
    renderToBuffer(gpu, 0);
    gpu.pumpCallbacks();

    // Render to framebuffer 1 (Y = 256 - psyqo's hardcoded buffer-1 offset)
    renderToBuffer(gpu, kBuffer1Y);
    gpu.pumpCallbacks();

    // Restore normal scissor for the active framebuffer
    gpu.enableScissor();

    // FREE all loaded data - the splashpack needs this memory. The UI pools
    // were allocated after the pack, so both blocks go back together and
    // updateProgress only reads the cached bar layout from here on.
    m_ui.release();
    FileLoader::Get().FreeFile(m_data);
    m_data = nullptr;
    m_dataSize = 0;
}

// ----------------------------------------------------------------
// Update progress bar in BOTH framebuffers
// ----------------------------------------------------------------
void LoadingScreen::updateProgress(psyqo::GPU& gpu, uint8_t percent) {
    if (!m_hasProgressBar || !m_active) return;
    if (percent > 100) percent = 100;

    int fillW = (int)percent * m_barW / 100;

    // Draw into both framebuffers using DrawingOffset
    for (int buf = 0; buf < 2; buf++) {
        int16_t yOff = (buf == 0) ? 0 : kBuffer1Y;

        gpu.sendPrimitive(psyqo::Prim::DrawingAreaStart(psyqo::Vertex{{.x = 0, .y = yOff}}));
        gpu.sendPrimitive(psyqo::Prim::DrawingAreaEnd(psyqo::Vertex{{.x = m_resW, .y = (int16_t)(yOff + m_resH)}}));
        gpu.sendPrimitive(psyqo::Prim::DrawingOffset(psyqo::Vertex{{.x = 0, .y = yOff}}));

        // Background
        drawRect(gpu, m_barX, m_barY, m_barW, m_barH,
                 m_barBgR, m_barBgG, m_barBgB);

        // Fill
        if (fillW > 0) {
            drawRect(gpu, m_barX, m_barY, (int16_t)fillW, m_barH,
                     m_barFillR, m_barFillG, m_barFillB);
        }
    }

    // Restore normal scissor
    gpu.enableScissor();
    gpu.pumpCallbacks();
}

} // namespace psxsplash
