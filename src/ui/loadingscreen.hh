#pragma once

#include <stdint.h>
#include <psyqo/font.hh>
#include <psyqo/gpu.hh>
#include <psyqo/primitives/common.hh>
#include "../features.hh"
#include "uisystem.hh"

namespace psxsplash {

// Loader pack binary layout version this build understands. Must match
// PSXLoaderPackWriter.LOADER_PACK_VERSION on the toolchain side.
// Version 3 puts the texts in the other languages behind the header; a pack
// without any is still written as 2.
static constexpr uint16_t kLoaderPackVersion = 3;
static constexpr uint16_t kLoaderPackOldestVersion = 2;

struct LoaderPackHeader {
    char magic[2];       // "LP"
    uint16_t version;    // 2 or 3
    uint8_t fontCount;
    uint8_t canvasCount; // always 1
    uint16_t resW;
    uint16_t resH;
    uint8_t atlasCount;  // texture atlases for UI images
    uint8_t clutCount;   // CLUTs for indexed-color images
    uint32_t tableOffset;
};
static_assert(sizeof(LoaderPackHeader) == 16, "LoaderPackHeader must be 16 bytes");

// From version 3 on a uint32_t follows the header: the absolute offset of this
// record. Behind it, for each text: a uint32_t, its element's index in the
// canvas, and languageCount - 1 offsets of its text in languages 2, 3...
// The element itself carries language 1.
struct LoaderPackLanguages {
    uint16_t languageCount;
    uint16_t textCount;
};
static_assert(sizeof(LoaderPackLanguages) == 4, "LoaderPackLanguages must be 4 bytes");

struct LoaderPackAtlas {
    uint32_t pixelDataOffset; // absolute offset in file
    uint16_t width, height;
    uint16_t x, y;            // VRAM position
};
static_assert(sizeof(LoaderPackAtlas) == 12, "LoaderPackAtlas must be 12 bytes");

struct LoaderPackClut {
    uint32_t clutDataOffset;  // absolute offset in file
    uint16_t clutX;           // VRAM X (in 16-pixel units x 16)
    uint16_t clutY;           // VRAM Y
    uint16_t length;          // number of palette entries
    uint16_t pad;
};
static_assert(sizeof(LoaderPackClut) == 12, "LoaderPackClut must be 12 bytes");

#if !PSXSPLASH_FEATURE_UI
// Loading screens are UI canvases. Without the UI feature a scene loads behind
// a black screen.
class LoadingScreen {
public:
    bool load(psyqo::GPU&, psyqo::Font<>&, int, int) { return false; }
    void renderInitialAndFree(psyqo::GPU&) {}
    void updateProgress(psyqo::GPU&, uint8_t) {}
    bool isActive() const { return false; }
};
#else
class LoadingScreen {
public:
    /// Try to load a loader pack from a file.
    /// Returns true if a loading screen was successfully loaded.
    /// @param gpu       GPU reference for rendering.
    /// @param systemFont  System font used if no custom font for text.
    /// @param sceneIndex  Scene index to derive the filename (scene_N.loading).
    /// @param language    The language its texts are shown in, from 1. One the
    ///                    pack does not have shows the first.
    bool load(psyqo::GPU& gpu, psyqo::Font<>& systemFont, int sceneIndex, int language);

    /// Render all loading screen elements to BOTH framebuffers,
    /// then FREE all loaded data. After this, only updateProgress works.
    void renderInitialAndFree(psyqo::GPU& gpu);

    /// Update the progress bar to the given percentage (0-100).
    /// Redraws the progress bar rectangles in both framebuffers.
    /// Safe after data is freed - uses only cached layout values.
    void updateProgress(psyqo::GPU& gpu, uint8_t percent);

    /// Returns true if a loading screen was loaded (even after data freed).
    bool isActive() const { return m_active; }

private:
    /// Render a filled rectangle at an absolute VRAM position.
    void drawRect(psyqo::GPU& gpu, int16_t x, int16_t y, int16_t w, int16_t h,
                  uint8_t r, uint8_t g, uint8_t b);

    /// Render an image element (two textured triangles).
    /// Assumes DrawingOffset is already configured for the target buffer.
    void drawImage(psyqo::GPU& gpu, int handle, int16_t x, int16_t y,
                   int16_t w, int16_t h, uint8_t r, uint8_t g, uint8_t b);

    /// Draw a Triangle element via sendPrimitive, blended as in the game.
    /// Assumes DrawingOffset is already configured for the target buffer.
    void drawTriangle(psyqo::GPU& gpu, int handle);

    /// Render custom-font text via sendPrimitive (TPage + Sprite per glyph).
    /// Assumes DrawingOffset is already configured for the target buffer.
    void drawCustomText(psyqo::GPU& gpu, int handle, int16_t x, int16_t y,
                        uint8_t r, uint8_t g, uint8_t b);

    /// Render ALL elements to a single framebuffer at the given VRAM Y offset.
    void renderToBuffer(psyqo::GPU& gpu, int16_t yOffset);

    /// Upload atlas/CLUT data to VRAM.
    void uploadTextures(psyqo::GPU& gpu);

    /// Put the texts of a language from 2 on in place of the first's.
    void applyLanguage(int language);

    /// Find the "loading" progress bar element and cache its layout.
    void findProgressBar();

    uint8_t* m_data = nullptr;
    int m_dataSize = 0;
    psyqo::Font<>* m_font = nullptr;
    bool m_active = false;

    // Temporary UISystem to parse the loader pack's canvas/element data
    UISystem m_ui;

    // Cached layout for the "loading" progress bar (resolved at load time)
    bool m_hasProgressBar = false;
    int16_t m_barX = 0, m_barY = 0, m_barW = 0, m_barH = 0;
    uint8_t m_barFillR = 255, m_barFillG = 255, m_barFillB = 255;
    uint8_t m_barBgR = 0, m_barBgG = 0, m_barBgB = 0;

    // Resolution from the loader pack
    int16_t m_resW = 320, m_resH = 240;
};
#endif

} // namespace psxsplash
