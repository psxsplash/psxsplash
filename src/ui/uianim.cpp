#include "../features.hh"
#include "../sprites/spritesystem.hh"
#include "uisystem.hh"

// The sheet animations of UI images (UI.PlayAnim), on the animations the
// sprites have. Without sprites there are none.

#if PSXSPLASH_FEATURE_SPRITES

namespace psxsplash {

UIImageAnim* UISystem::imageAnim(int handle) const {
    if (handle < 0 || handle >= m_elementCount) return nullptr;
    UIElement& el = m_elements[handle];
    return el.type == UIElementType::Image && el.image.cellW && el.image.cellH ? &el.imageAnim : nullptr;
}

bool UISystem::playAnim(int handle, const SpriteSystem& sprites, int index, bool restart) {
    UIImageAnim* state = imageAnim(handle);
    if (!state) return false;
    if (index < 0) index = state->anim;
    const SpriteAnim* anim = sprites.anim(index);
    const SpriteSheet* sheet = anim ? sprites.sheet(anim->sheet) : nullptr;
    UIImageData& image = m_elements[handle].image;
    // An image has no sheet index, but where its cells are in VRAM is its sheet's alone.
    if (!sheet || sheet->texpageX != image.texpageX || sheet->texpageY != image.texpageY ||
        sheet->u0 != image.baseU || sheet->v0 != image.baseV)
        return false;
    if (state->playing && state->anim == index && !restart) return true;
    *state = {static_cast<int8_t>(index), 0, 0, true};
    showCell(image, anim->firstFrame);
    return true;
}

void UISystem::stopAnim(int handle) {
    if (UIImageAnim* state = imageAnim(handle)) state->playing = false;
}

bool UISystem::isAnimPlaying(int handle) const {
    const UIImageAnim* state = imageAnim(handle);
    return state && state->playing;
}

void UISystem::updateAnims(int32_t dt12, const SpriteSystem& sprites) {
    // As in SpriteSystem::update: a frame's duration is in vsyncs, 2048 each.
    m_animAccum += dt12;
    const int vsyncs = m_animAccum / 2048;
    m_animAccum -= vsyncs * 2048;
    for (int c = 0; c < m_canvasCount; c++) {
        const UICanvas& canvas = m_canvases[c];
        if (!canvas.visible) continue;
        for (int i = 0; i < canvas.elementCount; i++) {
            UIElement& el = canvas.elements[i];
            if (el.type != UIElementType::Image || !el.imageAnim.playing || !el.visible) continue;
            UIImageAnim& state = el.imageAnim;
            const SpriteAnim* anim = sprites.anim(state.anim);
            if (!anim || el.image.cellW == 0 || el.image.cellH == 0) {
                state.playing = false;
                continue;
            }
            for (int v = 0; v < vsyncs && state.playing; v++) {
                const auto tick = spritemath::advanceAnim(state.frame, state.timer, anim->frameCount,
                                                          anim->frameDuration, anim->loop);
                state.frame = tick.frame;
                state.timer = tick.timer;
                state.playing = !tick.finished;
            }
            showCell(el.image, static_cast<uint8_t>(anim->firstFrame + state.frame));
        }
    }
}

}  // namespace psxsplash

#endif
