#include "uisystem.hh"

#include <psyqo/alloc.h>
#include <psyqo/kernel.hh>
#include <psyqo/xprintf.h>
#include "../core/screenmode.hh"
#include "../core/streq.hh"
#include "uilayout.hh"

namespace psxsplash {

// ============================================================================
// Init
// ============================================================================

void UISystem::init(psyqo::Font<>& systemFont) {
    release();
    m_systemFont = &systemFont;
}

void UISystem::release() {
    if (m_pool) psyqo_free(m_pool);
    m_pool = nullptr;
    m_poolBytes = 0;
    m_canvases = nullptr;
    m_elements = nullptr;
    m_pendingTexts = nullptr;
    m_canvasCount  = 0;
    m_elementCount = 0;
    m_pendingTextCount = 0;
    m_fontCount = 0;
}

// ============================================================================
// Pointer relocation after buffer shrink
// ============================================================================

void UISystem::relocate(intptr_t delta) {
    for (int ci = 0; ci < m_canvasCount; ci++) {
        if (m_canvases[ci].name && m_canvases[ci].name[0] != '\0')
            m_canvases[ci].name = reinterpret_cast<const char*>(reinterpret_cast<intptr_t>(m_canvases[ci].name) + delta);
    }
    for (int ei = 0; ei < m_elementCount; ei++) {
        if (m_elements[ei].name && m_elements[ei].name[0] != '\0')
            m_elements[ei].name = reinterpret_cast<const char*>(reinterpret_cast<intptr_t>(m_elements[ei].name) + delta);
        if (m_elements[ei].type == UIElementType::Triangle && m_elements[ei].triangle.data)
            m_elements[ei].triangle.data = reinterpret_cast<const UITriangleData*>(reinterpret_cast<intptr_t>(m_elements[ei].triangle.data) + delta);
    }
    for (int fi = 0; fi < m_fontCount; fi++) {
        m_fontDescs[fi].pixelData = nullptr;
    }
}

// ============================================================================
// Load from splashpack (zero-copy, pointer fixup)
// ============================================================================

void UISystem::loadFromSplashpack(uint8_t* data, uint16_t canvasCount,
                                   uint8_t fontCount, uint32_t tableOffset) {
    if (tableOffset == 0) return;

    uint8_t* ptr = data + tableOffset;

    // -- Parse font descriptors (112 bytes each, before canvas data) --
    // Layout: glyphW(1) glyphH(1) vramX(2) vramY(2) textureH(2)
    //         dataOffset(4) dataSize(4) advanceWidths(96)
    if (fontCount > UI_MAX_FONTS - 1) fontCount = UI_MAX_FONTS - 1;
    m_fontCount = fontCount;
    for (int fi = 0; fi < fontCount; fi++) {
        UIFontDesc& fd = m_fontDescs[fi];
        fd.glyphW        = ptr[0];
        fd.glyphH        = ptr[1];
        fd.vramX         = *reinterpret_cast<uint16_t*>(ptr + 2);
        fd.vramY         = *reinterpret_cast<uint16_t*>(ptr + 4);
        fd.textureH      = *reinterpret_cast<uint16_t*>(ptr + 6);
        uint32_t dataOff = *reinterpret_cast<uint32_t*>(ptr + 8);
        fd.pixelDataSize = *reinterpret_cast<uint32_t*>(ptr + 12);
        fd.pixelData     = (dataOff != 0) ? (data + dataOff) : nullptr;
        // A 16-entry palette (32 bytes) after the sheet goes in the row below it
        fd.clutY         = (fd.pixelDataSize >= 128u * fd.textureH + 32)
                           ? (uint16_t)(fd.vramY + fd.textureH) : fd.vramY;
        // Read 96 advance width bytes
        for (int i = 0; i < 96; i++) {
            fd.advanceWidths[i] = ptr[16 + i];
        }
        ptr += 112;
    }

    // Canvas descriptors follow immediately after font descriptors.
    // Font pixel data is in the dead zone (at absolute offsets in the descriptors).

    // -- Parse canvas descriptors --
    if (canvasCount == 0) return;
    if (canvasCount > UI_MAX_CANVASES) canvasCount = UI_MAX_CANVASES;

    // Canvas descriptor table: 12 bytes per entry
    // struct { uint32_t dataOffset; uint8_t nameLen; uint8_t sortOrder;
    //          uint8_t elementCount; uint8_t flags; uint32_t nameOffset; }
    uint8_t* tablePtr = ptr; // starts after font descriptors AND pixel data

    // Size the pools from the table: elementCount is byte 6 of each entry.
    int elementTotal = 0;
    for (int ci = 0; ci < canvasCount; ci++) elementTotal += tablePtr[ci * 12 + 6];
    if (elementTotal > UI_MAX_ELEMENTS) elementTotal = UI_MAX_ELEMENTS;

    static_assert(sizeof(UICanvas) % alignof(UIElement) == 0, "pool layout");
    static_assert(sizeof(UIElement) % alignof(PendingText) == 0, "pool layout");
    uint32_t bytes = canvasCount * sizeof(UICanvas) +
                     elementTotal * (sizeof(UIElement) + sizeof(PendingText));
    m_pool = psyqo_malloc(bytes);
    if (!m_pool) {
        printf("UI: no heap for %d canvases / %d elements (%u bytes), UI disabled\n",
               canvasCount, elementTotal, (unsigned)bytes);
        return;
    }
    m_poolBytes = bytes;
    m_canvases = static_cast<UICanvas*>(m_pool);
    m_elements = reinterpret_cast<UIElement*>(m_canvases + canvasCount);
    m_pendingTexts = reinterpret_cast<PendingText*>(m_elements + elementTotal);

    m_canvasCount = canvasCount;
    m_elementCount = 0;
    m_animAccum = 0;

    for (int ci = 0; ci < canvasCount; ci++) {
        uint32_t dataOffset    = *reinterpret_cast<uint32_t*>(tablePtr); tablePtr += 4;
        uint8_t  nameLen       = *tablePtr++;
        uint8_t  sortOrder     = *tablePtr++;
        uint8_t  elementCount  = *tablePtr++;
        uint8_t  flags         = *tablePtr++;
        uint32_t nameOffset    = *reinterpret_cast<uint32_t*>(tablePtr); tablePtr += 4;

        UICanvas& cv = m_canvases[ci];
        cv.name = (nameLen > 0 && nameOffset != 0)
                  ? reinterpret_cast<const char*>(data + nameOffset)
                  : "";
        cv.visible    = (flags & 0x01) != 0;
        cv.sortOrder  = sortOrder;
        cv.elements   = &m_elements[m_elementCount];

        // Cap element count against pool
        if (m_elementCount + elementCount > elementTotal)
            elementCount = (uint8_t)(elementTotal - m_elementCount);
        cv.elementCount = elementCount;

        // Parse element array (48 bytes per entry)
        uint8_t* elemPtr = data + dataOffset;
        for (int ei = 0; ei < elementCount; ei++) {
            UIElement& el = m_elements[m_elementCount++];

            // Identity (8 bytes)
            el.type    = static_cast<UIElementType>(*elemPtr++);
            uint8_t eFlags = *elemPtr++;
            el.visible = (eFlags & 0x01) != 0;
            el.blend   = uiblend::fromFlags(eFlags);
            el.behindScene = false;
            uint8_t eNameLen = *elemPtr++;
            // An Image's sheet animation: its index + 1 in the low 7 bits, 0 for none,
            // and bit 7 when it plays from the start. 0 in packs older than it.
            const uint8_t eAnim = *elemPtr++;
            uint32_t eNameOff = *reinterpret_cast<uint32_t*>(elemPtr); elemPtr += 4;
            el.name = (eNameLen > 0 && eNameOff != 0)
                      ? reinterpret_cast<const char*>(data + eNameOff)
                      : "";

            // Layout (8 bytes)
            el.x = *reinterpret_cast<int16_t*>(elemPtr); elemPtr += 2;
            el.y = *reinterpret_cast<int16_t*>(elemPtr); elemPtr += 2;
            el.w = *reinterpret_cast<int16_t*>(elemPtr); elemPtr += 2;
            el.h = *reinterpret_cast<int16_t*>(elemPtr); elemPtr += 2;

            // Anchors (4 bytes)
            el.anchorMinX = *elemPtr++;
            el.anchorMinY = *elemPtr++;
            el.anchorMaxX = *elemPtr++;
            el.anchorMaxY = *elemPtr++;

            // Primary color (4 bytes)
            el.colorR = *elemPtr++;
            el.colorG = *elemPtr++;
            el.colorB = *elemPtr++;
            elemPtr++; // pad1

            // Type-specific data (16 bytes)
            uint8_t* typeData = elemPtr;
            elemPtr += 16;

            // Initialize union to zero
            for (int i = 0; i < (int)sizeof(UIImageData); i++)
                reinterpret_cast<uint8_t*>(&el.image)[i] = 0;

            switch (el.type) {
            case UIElementType::Image:
                el.image.texpageX = typeData[0];
                el.image.texpageY = typeData[1];
                el.image.clutX    = *reinterpret_cast<uint16_t*>(&typeData[2]);
                el.image.clutY    = *reinterpret_cast<uint16_t*>(&typeData[4]);
                el.image.u0       = typeData[6];
                el.image.v0       = typeData[7];
                el.image.u1       = typeData[8];
                el.image.v1       = typeData[9];
                el.image.bitDepth = typeData[10];
                // The sheet grid lives in what used to be five padding bytes, so
                // a pack written before PSXUISprite existed reads cellW = 0 and
                // is simply "not sheet-backed".
                el.image.cellW    = typeData[11];
                el.image.cellH    = typeData[12];
                el.image.cols     = typeData[13];
                el.image.baseU    = typeData[14];
                el.image.baseV    = typeData[15];
                // Recover the authored cell from the UVs rather than spending a
                // sixteenth byte on it: the exporter wrote u0/v0 from the very
                // same grid, so this is exact.
                if (el.image.cellW && el.image.cellH) {
                    uint8_t cols = el.image.cols ? el.image.cols : 1;
                    uint8_t col  = (uint8_t)((el.image.u0 - el.image.baseU) / el.image.cellW);
                    uint8_t row  = (uint8_t)((el.image.v0 - el.image.baseV) / el.image.cellH);
                    el.image.frame = (uint8_t)(row * cols + col);
                }
                break;
            case UIElementType::Progress:
                el.progress.bgR   = typeData[0];
                el.progress.bgG   = typeData[1];
                el.progress.bgB   = typeData[2];
                el.progress.value = typeData[3];
                break;
            case UIElementType::Text:
                el.textData.fontIndex = typeData[0]; // 0=system, 1+=custom
                el.textData.align = static_cast<uilayout::TextAlign>(typeData[1]);
                break;
            case UIElementType::Line:
                //el.lineData.colorR = typeData[0];
                //el.lineData.colorG = typeData[1];
                //el.lineData.colorB = typeData[2];

                el.lineData.x1 = *reinterpret_cast<uint16_t*>(&typeData[0]);
                el.lineData.y1 = *reinterpret_cast<uint16_t*>(&typeData[2]);

                el.lineData.x2 = *reinterpret_cast<uint16_t*>(&typeData[4]);
                el.lineData.y2 = *reinterpret_cast<uint16_t*>(&typeData[6]);

                break;
            case UIElementType::Triangle: {
                const uint32_t recordOff = *reinterpret_cast<uint32_t*>(&typeData[0]);
                el.triangle = {recordOff ? reinterpret_cast<const UITriangleData*>(data + recordOff) : nullptr, {}};
                break;
            }
            default:
                break;
            }

            // Text content offset (8 bytes)
            uint32_t textOff = *reinterpret_cast<uint32_t*>(elemPtr); elemPtr += 4;
            elemPtr += 4; // pad2

            // Initialize text buffer
            el.textBuf[0] = '\0';
            if (el.type == UIElementType::Text && textOff != 0) {
                const char* src = reinterpret_cast<const char*>(data + textOff);
                int ti = 0;
                while (ti < UI_TEXT_BUF - 1 && src[ti] != '\0') {
                    el.textBuf[ti] = src[ti];
                    ti++;
                }
                el.textBuf[ti] = '\0';
            }
            if (el.type == UIElementType::Image)
                el.imageAnim = {static_cast<int8_t>((eAnim & 0x7f) - 1), 0, 0, (eAnim & 0x80) != 0};
        }
    }

    // Insertion sort canvases by sortOrder (ascending = back-to-front)
    for (int i = 1; i < m_canvasCount; i++) {
        UICanvas tmp = m_canvases[i];
        int j = i - 1;
        while (j >= 0 && m_canvases[j].sortOrder > tmp.sortOrder) {
            m_canvases[j + 1] = m_canvases[j];
            j--;
        }
        m_canvases[j + 1] = tmp;
    }
}

// ============================================================================
// Canvas API
// ============================================================================

int UISystem::findCanvas(const char* name) const {
    if (!name) return -1;
    for (int i = 0; i < m_canvasCount; i++) {
        if (m_canvases[i].name && streq(m_canvases[i].name, name))
            return i;
    }
    return -1;
}

void UISystem::setCanvasVisible(int idx, bool v) {
    if (idx >= 0 && idx < m_canvasCount)
        m_canvases[idx].visible = v;
}

bool UISystem::isCanvasVisible(int idx) const {
    if (idx >= 0 && idx < m_canvasCount)
        return m_canvases[idx].visible;
    return false;
}

// ============================================================================
// Element API
// ============================================================================

int UISystem::findElement(int canvasIdx, const char* name) const {
    if (canvasIdx < 0 || canvasIdx >= m_canvasCount || !name) return -1;
    const UICanvas& cv = m_canvases[canvasIdx];
    for (int i = 0; i < cv.elementCount; i++) {
        if (cv.elements[i].name && streq(cv.elements[i].name, name)) {
            // Return flat handle: index into m_elements
            int handle = (int)(cv.elements + i - m_elements);
            return handle;
        }
    }
    return -1;
}

void UISystem::setElementVisible(int handle, bool v) {
    if (handle >= 0 && handle < m_elementCount)
        m_elements[handle].visible = v;
}

bool UISystem::isElementVisible(int handle) const {
    if (handle >= 0 && handle < m_elementCount)
        return m_elements[handle].visible;
    return false;
}

void UISystem::setText(int handle, const char* text) {
    if (handle < 0 || handle >= m_elementCount) return;
    UIElement& el = m_elements[handle];
    if (el.type != UIElementType::Text) return;
    if (!text) { el.textBuf[0] = '\0'; return; }
    int i = 0;
    while (i < UI_TEXT_BUF - 1 && text[i] != '\0') {
        el.textBuf[i] = text[i];
        i++;
    }
    el.textBuf[i] = '\0';
}

const char* UISystem::getText(int handle) const {
    if (handle < 0 || handle >= m_elementCount) return "";
    const UIElement& el = m_elements[handle];
    if (el.type != UIElementType::Text) return "";
    return el.textBuf;
}

void UISystem::setProgress(int handle, uint8_t value) {
    if (handle < 0 || handle >= m_elementCount) return;
    UIElement& el = m_elements[handle];
    if (el.type != UIElementType::Progress) return;
    if (value > 100) value = 100;
    el.progress.value = value;
}

void UISystem::setColor(int handle, uint8_t r, uint8_t g, uint8_t b) {
    if (handle < 0 || handle >= m_elementCount) return;
    m_elements[handle].colorR = r;
    m_elements[handle].colorG = g;
    m_elements[handle].colorB = b;
}

void UISystem::getColor(int handle, uint8_t& r, uint8_t& g, uint8_t& b) const {
    if (handle < 0 || handle >= m_elementCount) { r = g = b = 0; return; }
    r = m_elements[handle].colorR;
    g = m_elements[handle].colorG;
    b = m_elements[handle].colorB;
}

void UISystem::setPosition(int handle, int16_t x, int16_t y) {
    if (handle < 0 || handle >= m_elementCount) return;
    uilayout::moveTo(m_elements[handle], x, y, currentScreen().width, currentScreen().height);
}

int16_t UISystem::textX(const UIElement& el, int16_t x) const {
    if (el.textData.align == uilayout::TextAlign::Left) return x;
    // Measured each time, so a text a script sets stays aligned. In the rect as
    // authored: resolveLayout's is cut at the screen's edges.
    const uint8_t fi = el.textData.fontIndex;
    const int32_t screenW = currentScreen().width;
    const int32_t left = ((el.anchorMinX * screenW) >> 8) + el.x;
    const int32_t width = uilayout::stretchedSize(el.anchorMinX, el.anchorMaxX, screenW, el.w);
    const int32_t text = uilayout::textWidth(el.textBuf, fi > 0 && fi <= m_fontCount ? m_fontDescs[fi - 1].advanceWidths : nullptr);
    return (int16_t)uilayout::alignedX(el.textData.align, left, width, text);
}

void UISystem::getTextPosition(int handle, int16_t& x, int16_t& y) const {
    getPosition(handle, x, y);
    if (handle >= 0 && handle < m_elementCount && m_elements[handle].type == UIElementType::Text)
        x = textX(m_elements[handle], x);
}

void UISystem::getPosition(int handle, int16_t& x, int16_t& y) const {
    if (handle < 0 || handle >= m_elementCount) { x = y = 0; return; }
    // Resolve full layout to return actual screen position
    int16_t rx, ry, rw, rh;
    resolveLayout(m_elements[handle], rx, ry, rw, rh);
    x = rx;
    y = ry;
}

void UISystem::setSize(int handle, int16_t w, int16_t h) {
    if (handle < 0 || handle >= m_elementCount) return;
    m_elements[handle].w = w;
    m_elements[handle].h = h;
    // Clear stretch anchors so size is explicit
    m_elements[handle].anchorMaxX = m_elements[handle].anchorMinX;
    m_elements[handle].anchorMaxY = m_elements[handle].anchorMinY;
}

void UISystem::getSize(int handle, int16_t& w, int16_t& h) const {
    if (handle < 0 || handle >= m_elementCount) { w = h = 0; return; }
    int16_t rx, ry, rw, rh;
    resolveLayout(m_elements[handle], rx, ry, rw, rh);
    w = rw;
    h = rh;
}

void UISystem::setProgressColors(int handle, uint8_t bgR, uint8_t bgG, uint8_t bgB,
                                  uint8_t fillR, uint8_t fillG, uint8_t fillB) {
    if (handle < 0 || handle >= m_elementCount) return;
    UIElement& el = m_elements[handle];
    if (el.type != UIElementType::Progress) return;
    el.progress.bgR = bgR;
    el.progress.bgG = bgG;
    el.progress.bgB = bgB;
    el.colorR = fillR;
    el.colorG = fillG;
    el.colorB = fillB;
}

void UISystem::setFrame(int handle, uint8_t frame) {
    if (handle < 0 || handle >= m_elementCount) return;
    UIElement& el = m_elements[handle];
    if (el.type != UIElementType::Image) return;
    // Not authored from a sheet: there is no grid to index, and guessing one
    // would point the UVs at whatever happens to sit beside the texture in the
    // atlas. Do nothing instead.
    if (el.image.cellW == 0 || el.image.cellH == 0) return;
    el.imageAnim.playing = false;
    showCell(el.image, frame);
}

void UISystem::showCell(UIImageData& image, uint8_t frame) {
    const uint8_t cols = image.cols ? image.cols : 1;
    image.frame = frame;
    image.u0 = (uint8_t)(image.baseU + (frame % cols) * image.cellW);
    image.v0 = (uint8_t)(image.baseV + (frame / cols) * image.cellH);
    // u1/v1 are the LAST texel, inclusive - the same convention the exporter
    // writes and renderElement samples with.
    image.u1 = (uint8_t)(image.u0 + image.cellW - 1);
    image.v1 = (uint8_t)(image.v0 + image.cellH - 1);
}

int UISystem::getFrame(int handle) const {
    if (handle < 0 || handle >= m_elementCount) return -1;
    const UIElement& el = m_elements[handle];
    if (el.type != UIElementType::Image) return -1;
    if (el.image.cellW == 0 || el.image.cellH == 0) return -1;
    return el.image.frame;
}

uint8_t UISystem::getProgress(int handle) const {
    if (handle < 0 || handle >= m_elementCount) return 0;
    const UIElement& el = m_elements[handle];
    if (el.type != UIElementType::Progress) return 0;
    return el.progress.value;
}

UIElementType UISystem::getElementType(int handle) const {
    if (handle < 0 || handle >= m_elementCount) return UIElementType::Box;
    return m_elements[handle].type;
}

int UISystem::getCanvasElementCount(int canvasIdx) const {
    if (canvasIdx < 0 || canvasIdx >= m_canvasCount) return 0;
    return m_canvases[canvasIdx].elementCount;
}

int UISystem::getCanvasElementHandle(int canvasIdx, int elementIndex) const {
    if (canvasIdx < 0 || canvasIdx >= m_canvasCount) return -1;
    const UICanvas& cv = m_canvases[canvasIdx];
    if (elementIndex < 0 || elementIndex >= cv.elementCount) return -1;
    return (int)(cv.elements + elementIndex - m_elements);
}

void UISystem::getProgressBgColor(int handle, uint8_t& r, uint8_t& g, uint8_t& b) const {
    if (handle < 0 || handle >= m_elementCount) { r = g = b = 0; return; }
    const UIElement& el = m_elements[handle];
    if (el.type != UIElementType::Progress) { r = g = b = 0; return; }
    r = el.progress.bgR;
    g = el.progress.bgG;
    b = el.progress.bgB;
}

int UISystem::getCanvasCount() const {
    return m_canvasCount;
}

void UISystem::setBehindScene(int handle, bool behind) {
    if (handle >= 0 && handle < m_elementCount) m_elements[handle].behindScene = behind;
}

const UIImageData* UISystem::getImageData(int handle) const {
    if (handle < 0 || handle >= m_elementCount) return nullptr;
    const UIElement& el = m_elements[handle];
    if (el.type != UIElementType::Image) return nullptr;
    return &el.image;
}

bool UISystem::resolveTriangle(UIElement& el, int16_t x, int16_t y, int16_t w, int16_t h, uitriangle::Shape& shape) {
    const UITriangleData* t = el.triangle.data;
    if (!t || !uitriangle::resolve(*t, x, y, w, h, el.colorR, el.colorG, el.colorB, shape)) return false;
    if (!shape.textured) return true;
    uitriangle::fitTexels(*t, w, h, el.triangle.texels);
    for (int i = 0; i < 3; i++)
        for (int a = 0; a < 2; a++) shape.uv[i][a] = el.triangle.texels.uv[i][a];
    return true;
}

bool UISystem::getTriangle(int handle, const UITriangleData*& data, uitriangle::Shape& shape) {
    if (handle < 0 || handle >= m_elementCount) return false;
    UIElement& el = m_elements[handle];
    if (el.type != UIElementType::Triangle) return false;
    int16_t x, y, w, h;
    resolveLayout(el, x, y, w, h);
    data = el.triangle.data;
    return resolveTriangle(el, x, y, w, h, shape);
}

UIBlend UISystem::getBlend(int handle) const {
    if (handle < 0 || handle >= m_elementCount) return UIBlend::Opaque;
    return m_elements[handle].blend;
}

const UIFontDesc* UISystem::getFontDesc(int fontIdx) const {
    if (fontIdx < 0 || fontIdx >= m_fontCount) return nullptr;
    return &m_fontDescs[fontIdx];
}

uint8_t UISystem::getTextFontIndex(int handle) const {
    if (handle < 0 || handle >= m_elementCount) return 0;
    const UIElement& el = m_elements[handle];
    if (el.type != UIElementType::Text) return 0;
    return el.textData.fontIndex;
}

} // namespace psxsplash
