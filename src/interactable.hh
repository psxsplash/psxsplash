#pragma once

#include <stdint.h>
#include <psyqo/fixed-point.hh>

namespace psxsplash {

/**
 * Interactable component - enables player interaction with objects.
 *
 * When the player is within interaction radius and presses the interact button,
 * the onInteract Lua event fires on the associated GameObject. onInteractEnter and
 * onInteractExit fire when the player comes within the radius and leaves it.
 */
struct Interactable {
    // Interaction radius squared: from the object's position, or with BOX_SHAPE
    // from each side of its bounds (fixed-point 12-bit, pre-squared for fast distance checks)
    psyqo::FixedPoint<12> radiusSquared;

    // Button index that triggers interaction (0-15, matches psyqo::AdvancedPad::Button)
    uint8_t interactButton;

    // Configuration flags
    uint8_t flags;  // bit 0: isRepeatable, bit 1: showPrompt, bit 2: requireLineOfSight, bit 3: disabled,
                    // bits 4-5: runtime, clear in the pack: player inside, enter/exit to fire,
                    // bit 6: box shape

    // Cooldown between interactions (in frames)
    uint16_t cooldownFrames;

    // Runtime state
    uint16_t currentCooldown;  // Frames remaining until can interact again
    uint16_t gameObjectIndex;  // Index of associated GameObject

    // Prompt canvas name (null-terminated, max 15 chars + null)
    char promptCanvasName[16];

    // v27+: cosine (fp12) of the widest angle between the player's forward
    // direction and the object that still counts as facing it, for
    // requireLineOfSight. 0 is 90 degrees either side. Older packs read as 0.
    int16_t facingCosine;
    uint16_t reserved;

    // Flag accessors
    bool isRepeatable() const { return flags & 0x01; }
    bool showPrompt() const { return flags & 0x02; }
    bool requireLineOfSight() const { return flags & 0x04; }
    bool isDisabled() const { return flags & 0x08; }
    void setDisabled(bool disabled) {
        if (disabled) flags |= 0x08;
        else flags &= ~0x08;
    }
    static constexpr uint8_t BOX_SHAPE = 0x40;
    static constexpr uint8_t INSIDE = 0x10;
    static constexpr uint8_t INSIDE_CHANGED = 0x20;
    // The player is within the radius, and the object is on.
    bool isInside() const { return (flags & INSIDE) && !isDisabled(); }
    // This frame's distance check. Returns true when it is a change.
    bool setInside(bool inside) {
        if (inside == !!(flags & INSIDE)) return false;
        flags ^= INSIDE | INSIDE_CHANGED;
        return true;
    }
    // True once after a change.
    bool takeInsideChange() {
        bool changed = flags & INSIDE_CHANGED;
        flags &= ~INSIDE_CHANGED;
        return changed;
    }
    void setRequireLineOfSight(bool require) {
        if (require) flags |= 0x04;
        else flags &= ~0x04;
    }

    // Check if ready to interact
    bool canInteract() const {
        // Non-repeatable interactions: once cooldown was set, it stays permanently
        if (!isRepeatable() && cooldownFrames > 0 && currentCooldown == 0) {
            // Check if we already triggered once (cooldownFrames acts as sentinel)
            // We use a special value to mark "already used"
        }
        return currentCooldown == 0;
    }

    // Called when interaction happens
    void triggerCooldown() {
        if (isRepeatable()) {
            currentCooldown = cooldownFrames;
        } else {
            // Non-repeatable: set to max to permanently disable
            currentCooldown = 0xFFFF;
        }
    }

    // Called each frame to decrement cooldown
    void update() {
        if (currentCooldown > 0 && currentCooldown != 0xFFFF) currentCooldown--;
    }
};
static_assert(sizeof(Interactable) == 32, "Interactable must be 32 bytes");
// Record size before v27, which ended at the prompt canvas name.
static constexpr uint32_t kInteractableSizeV26 = 28;

}  // namespace psxsplash
