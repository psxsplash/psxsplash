#pragma once

#include <stdint.h>
#include "uiblend.hh"
#include "uilayout.hh"
#include "uitriangle.hh"
#include "../render/renderer.hh"
#include <psyqo/font.hh>
#include <psyqo/gpu.hh>
#include <psyqo/primitives/common.hh>
#include <psyqo/primitives/misc.hh>
#include <psyqo/primitives/rectangles.hh>
#include <psyqo/primitives/triangles.hh>
#include <psyqo/primitives/lines.hh>

namespace psxsplash {

class SpriteSystem;

// The element pool is what an authored UI costs, and it is what caps how much of
// a game's screen can be built in the editor instead of assembled from sprites at
// run time. 128 was enough while a canvas was a list of text rows; a scene that
// authors its panels - a bezel, a gauge, four keys and their lamps - spends
// dozens per panel, so the pool is the budget for the whole approach. 256
// elements is ~29 KB of static RAM, which buys every canvas in a scene being
// authored rather than a handful. The pools are allocated on the heap when a scene
// (or a loading screen) has canvases, sized to what it authored, so a game that
// builds no UI does not pay for them.
static constexpr int UI_MAX_CANVASES  = 24;
static constexpr int UI_MAX_ELEMENTS  = 256;
static constexpr int UI_TEXT_BUF      = 64;
static constexpr int UI_MAX_FONTS     = 4;  // 0 = system font, 1-3 = custom

enum class UIElementType : uint8_t {
    Image    = 0,
    Box      = 1,
    Text     = 2,
    Progress = 3,
    Line     = 4,
    Triangle = 5,
};

/// A UI image is a rectangle of the VRAM atlas drawn at the element's rect.
///
/// When the exporter knows that rectangle is one CELL of a sprite sheet - which
/// is what a PSXUISprite authors - it also stores the cell grid, and that is what
/// makes an authored image switchable: `UI.SetFrame` re-points the UVs at another
/// cell of the same sheet without touching VRAM. A plain PSXUIImage leaves
/// `cellW`/`cellH` zero, and SetFrame on one is a no-op rather than a corruption.
struct UIImageData {
    uint8_t  texpageX, texpageY;
    uint16_t clutX, clutY;
    uint8_t  u0, v0, u1, v1;
    uint8_t  bitDepth; // 0=4bit, 1=8bit, 2=16bit
    // --- sheet grid (sheet-backed images only; 0 = not sheet-backed) ---
    uint8_t  cellW, cellH;   // cell size in texels
    uint8_t  cols;           // cells per row
    uint8_t  baseU, baseV;   // texel of cell 0 within the texture page
    uint8_t  frame;          // current cell, kept so getFrame needs no division
};

/// The sheet animation of an image, in place of its text buffer.
struct UIImageAnim {
    int8_t  anim;   // index into SpriteSystem's animations, or -1
    uint8_t frame;  // within the animation
    uint8_t timer;
    bool    playing;
};

struct UIProgressData {
    uint8_t bgR, bgG, bgB;
    uint8_t value; // 0-100, mutable
};

struct UITextData {
    uint8_t fontIndex; // 0 = system font, 1+ = custom font
    uilayout::TextAlign align;
};

struct UILineData {
    uint16_t x1, y1;
    uint16_t x2, y2;
    uint8_t colorR, colorG, colorB;
};

/// A Triangle: its record in the splashpack and the texels it is drawn with.
struct UITriangleRef {
    const UITriangleData* data;
    uitriangle::Texels texels;
};

struct UIElement {
    UIElementType type;
    bool          visible;
    bool          behindScene; // an image drawn before the 3D instead of over it
    const char*   name;        // points into splashpack data
    int16_t x, y, w, h;       // pixel rect / offset in PS1 screen space
    uint8_t anchorMinX, anchorMinY, anchorMaxX, anchorMaxY; // 8.8 fixed
    uint8_t colorR, colorG, colorB;
    UIBlend blend;             // every type but system-font Text; see uiblend.hh
    union { UIImageData image; UIProgressData progress; UITextData textData; UILineData lineData;
            UITriangleRef triangle; };
    union {
        char textBuf[UI_TEXT_BUF]; // UIText: mutable, starts with default
        UIImageAnim imageAnim;     // Image
    };
};

static_assert(sizeof(void*) != 4 || sizeof(UIElement) == 108, "UIElement size, budgeted per authored element");

struct UICanvas {
    const char* name;
    bool        visible;
    uint8_t     sortOrder;
    UIElement*  elements;  // slice into m_elements pool
    uint8_t     elementCount;
};

/// Font descriptor loaded from the splashpack (for VRAM upload).
struct UIFontDesc {
    uint8_t  glyphW, glyphH;
    uint16_t vramX, vramY;
    uint16_t textureH;
    uint16_t clutY;           // vramY + textureH when a 16-entry palette follows the sheet, else vramY
    const uint8_t* pixelData; // raw 4bpp, points into splashpack
    uint32_t pixelDataSize;
    uint8_t  advanceWidths[96]; // per-char advance (ASCII 0x20-0x7F) in pixels
};

class UISystem {
public:
    UISystem() = default;
    ~UISystem() { release(); }
    UISystem(const UISystem&) = delete;
    UISystem& operator=(const UISystem&) = delete;

    /// Frees the canvas/element pools from the previous load (if any).
    void init(psyqo::Font<>& systemFont);

    /// Frees the canvas/element pools and forgets every canvas. Must run
    /// before the splashpack the names point into is freed.
    void release();

    /// Heap bytes held by the pools (0 when nothing is loaded).
    uint32_t poolBytes() const { return m_poolBytes; }

    /// Called from SplashPackLoader after splashpack is loaded.
    /// Parses font descriptors (before canvas data) and canvas/element tables.
    void loadFromSplashpack(uint8_t* data, uint16_t canvasCount,
                            uint8_t fontCount, uint32_t tableOffset);

    /// Upload custom font textures to VRAM.
    /// Must be called AFTER loadFromSplashpack and BEFORE first render.
    void uploadFonts(psyqo::GPU& gpu);

    void relocate(intptr_t delta);

    // Phase 1: Insert OT primitives for boxes, images, progress bars, and custom font text.
    // Called BEFORE gpu.chain(ot) from inside the renderer.
    void renderOT(psyqo::GPU& gpu,
                  Renderer::OT& ot,
                  Renderer::Balloc& balloc);

    // Phase 2: Emit system font text via psyqo font chaining.
    // Called AFTER gpu.chain(ot).
    void renderText(psyqo::GPU& gpu);

    // Canvas API
    int  findCanvas(const char* name) const;
    void setCanvasVisible(int idx, bool v);
    bool isCanvasVisible(int idx) const;

    // Element API - returns flat handle into m_elements, or -1
    int  findElement(int canvasIdx, const char* name) const;
    void setElementVisible(int handle, bool v);
    bool isElementVisible(int handle) const;
    void setText(int handle, const char* text);
    const char* getText(int handle) const;
    void setProgress(int handle, uint8_t value);
    void setColor(int handle, uint8_t r, uint8_t g, uint8_t b);
    void getColor(int handle, uint8_t& r, uint8_t& g, uint8_t& b) const;
    void setPosition(int handle, int16_t x, int16_t y);
    void getPosition(int handle, int16_t& x, int16_t& y) const;
    /// Where a Text's first character goes: its position, moved by its alignment.
    void getTextPosition(int handle, int16_t& x, int16_t& y) const;
    void setSize(int handle, int16_t w, int16_t h);
    void getSize(int handle, int16_t& w, int16_t& h) const;
    void setProgressColors(int handle, uint8_t bgR, uint8_t bgG, uint8_t bgB,
                           uint8_t fillR, uint8_t fillG, uint8_t fillB);
    /// Point a sheet-backed image at another cell of its sheet. No effect on any
    /// other element type, or on an image that was not authored from a sheet.
    /// An animation it was playing ends.
    void setFrame(int handle, uint8_t frame);
    /// Play an animation of the image's sheet, -1 for the one it has (authored, or
    /// played last). One that plays already goes on, unless `restart`. False when
    /// the element is no image of a sheet, or the animation is of another sheet.
    bool playAnim(int handle, const SpriteSystem& sprites, int anim, bool restart);
    /// The image keeps the cell it shows.
    void stopAnim(int handle);
    bool isAnimPlaying(int handle) const;
    /// Once per frame, before the draw. Images that are not shown stand still.
    void updateAnims(int32_t dt12, const SpriteSystem& sprites);
    void setBehindScene(int handle, bool behind);
    /// Current cell of a sheet-backed image, or -1 when the element is not one.
    /// The -1 is what lets Lua ask "can I SetFrame this?" without a second call.
    int getFrame(int handle) const;
    uint8_t getProgress(int handle) const;
    UIElementType getElementType(int handle) const;
    int getCanvasElementCount(int canvasIdx) const;
    int getCanvasElementHandle(int canvasIdx, int elementIndex) const;
    void getProgressBgColor(int handle, uint8_t& r, uint8_t& g, uint8_t& b) const;
    int getCanvasCount() const;

    // Raw accessors for loading-screen direct rendering
    const UIImageData* getImageData(int handle) const;
    /// A Triangle's record and its shape on screen; false for any other element
    /// and for a triangle that cannot be drawn.
    bool getTriangle(int handle, const UITriangleData*& data, uitriangle::Shape& shape);
    UIBlend getBlend(int handle) const;
    const UIFontDesc* getFontDesc(int fontIdx) const; // fontIdx = 0-based custom font index
    uint8_t getTextFontIndex(int handle) const;

private:
    psyqo::Font<>* m_systemFont = nullptr;

    UIFontDesc m_fontDescs[UI_MAX_FONTS - 1]; // descriptors from splashpack
    int m_fontCount = 0; // number of custom fonts (0-3)

    // One heap block, sized at load: canvases, then elements, then one pending
    // text slot per element. Null with zero counts when nothing is loaded.
    struct PendingText { int16_t x, y; uint8_t r, g, b; const char* text; };
    void*      m_pool = nullptr;
    uint32_t   m_poolBytes = 0;
    UICanvas*  m_canvases = nullptr;
    UIElement* m_elements = nullptr;
    int m_canvasCount  = 0;
    int m_elementCount = 0;
    int32_t m_animAccum = 0;  // time short of a vsync, 2048 is one

    UIImageAnim* imageAnim(int handle) const;
    static void showCell(UIImageData& image, uint8_t frame);

    // Pending text for system font only (custom fonts render in OT)
    PendingText* m_pendingTexts = nullptr;
    int m_pendingTextCount = 0;

    /// Resolve which Font to use for system font (fontIndex 0).
    psyqo::FontBase* resolveFont(uint8_t fontIndex);

    void resolveLayout(const UIElement& el,
                       int16_t& outX, int16_t& outY,
                       int16_t& outW, int16_t& outH) const;

    /// A Triangle's shape in its resolved rect; false when it cannot be drawn.
    bool resolveTriangle(UIElement& el, int16_t x, int16_t y, int16_t w, int16_t h, uitriangle::Shape& shape);

    void renderElement(UIElement& el,
                       Renderer::OT& ot,
                       Renderer::Balloc& balloc);
    void insertBlendMode(UIBlend blend, int z,
                         Renderer::OT& ot,
                         Renderer::Balloc& balloc);

    int16_t textX(const UIElement& el, int16_t x) const;  // x: where its rect starts on the screen
    void renderProportionalText(int fontIdx, int16_t x, int16_t y,
                                uint8_t r, uint8_t g, uint8_t b,
                                UIBlend blend, const char* text,
                                Renderer::OT& ot,
                                Renderer::Balloc& balloc);
};

} // namespace psxsplash
