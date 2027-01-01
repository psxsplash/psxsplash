#include "../math/gtemath.hh"
#include "interactmath.hh"
#include "../render/renderer.hh"
#include "internal.hh"

#include <psyqo/soft-math.hh>

using namespace psyqo::trig_literals;
using namespace psyqo::fixed_point_literals;
using namespace psxsplash;

void psxsplash::SceneManager::fireTriggerEnter(int16_t luaFileIndex, uint16_t triggerIndex) {
    if (luaFileIndex < 0) return;
    L.OnTriggerEnterScript(luaFileIndex, triggerIndex);
}

void psxsplash::SceneManager::fireTriggerExit(int16_t luaFileIndex, uint16_t triggerIndex) {
    if (luaFileIndex < 0) return;
    L.OnTriggerExitScript(luaFileIndex, triggerIndex);
}

// ============================================================================
// HIT BOX EVENTS AND THE WALKABLE AREA
// ============================================================================

void psxsplash::SceneManager::fireCollision(uint16_t self, uint16_t other, bool begins) {
    GameObject* a = getGameObject(self);
    GameObject* b = getGameObject(other);
    if (!a || !b) return;
    if (begins) {
        L.OnCollision(a, b);
    } else {
        L.OnCollisionEnd(a, b);
    }
}

void psxsplash::SceneManager::fireCollideWithPlayer(uint16_t self) {
    if (GameObject* go = getGameObject(self)) L.OnCollideWithPlayer(go);
}

// onLeaveWalkable: once, when an object that was above a walkable floor no
// longer is. How far below the floor lies does not count.
void psxsplash::SceneManager::checkLeaveWalkable() {
    if (!m_navRegions.isLoaded()) return;
    // An object stands on the floor to within a rounding, or sinks into it a bit.
    const int32_t sunk = m_playerHeight.raw() / 2;
    for (auto* go : m_gameObjects) {
        if (!go || !(go->eventMask & EVENT_ON_LEAVE_WALKABLE) || !go->isActive()) continue;
        const int32_t y = go->position.y.value;
        int32_t floorY;
        const bool over = m_navRegions.findFloorUnder(go->position.x.value, go->position.z.value, y - sunk, y,
                                                      0x40000000, floorY) != NAV_NO_REGION;
        const bool left = !over && go->isOverWalkable();
        go->setOverWalkable(over);
        if (left) L.OnLeaveWalkable(go);
    }
}

// ============================================================================
// INTERACTION SYSTEM
// ============================================================================

void psxsplash::SceneManager::updateLods() {
    const psyqo::Vec3& camera = m_currentCamera.GetPosition();
    for (int i = 0; i < m_lodCount; i++) {
        LodRecord& r = m_lods[i];
        if (r.count == 0) continue;
        GameObject* base = m_gameObjects[r.objects[0]];
        if (base->isActive()) {
            const uint32_t dx = lodmath::gap(camera.x.value, base->aabbMinX, base->aabbMaxX);
            const uint32_t dy = lodmath::gap(camera.y.value, base->aabbMinY, base->aabbMaxY);
            const uint32_t dz = lodmath::gap(camera.z.value, base->aabbMinZ, base->aabbMaxZ);
            r.current = lodmath::pick(r, dx * dx + dy * dy + dz * dz, r.current);
        }
        base->setOtherLod(r.current != 0);
        base->setLodGone(r.current >= r.count);
        for (int v = 1; v < r.count; v++) {
            GameObject* other = m_gameObjects[r.objects[v]];
            const bool drawn = v == r.current && base->isActive() && base->isVisible();
            other->setOtherLod(!drawn);
            if (!drawn) continue;
            // It is where the first version is. Turning an object or scrolling
            // its texture does not mark it as moved.
            other->rotation = base->rotation;
            other->uvOffset = base->uvOffset;
            if (!base->isDynamicMoved()) continue;
            other->position = base->position;
            other->aabbMinX = base->aabbMinX; other->aabbMinY = base->aabbMinY; other->aabbMinZ = base->aabbMinZ;
            other->aabbMaxX = base->aabbMaxX; other->aabbMaxY = base->aabbMaxY; other->aabbMaxZ = base->aabbMaxZ;
            other->setDynamicMoved(true);
        }
    }
}

void psxsplash::SceneManager::updateInteractionSystem() {
    // Tick cooldowns for all interactables
    for (auto* interactable : m_interactables) {
        if (interactable) interactable->update();
    }

    // Player position for distance checks
    psyqo::FixedPoint<12> playerX = static_cast<psyqo::FixedPoint<12>>(m_playerPosition.x);
    psyqo::FixedPoint<12> playerY = static_cast<psyqo::FixedPoint<12>>(m_playerPosition.y);
    psyqo::FixedPoint<12> playerZ = static_cast<psyqo::FixedPoint<12>>(m_playerPosition.z);

    // Player forward direction from Y rotation (for line-of-sight checks)
    psyqo::FixedPoint<12> forwardX = s_interactTrig.sin(playerRotationY);
    psyqo::FixedPoint<12> forwardZ = s_interactTrig.cos(playerRotationY);

    // First pass: find which interactable is closest and in range (for prompt display)
    Interactable* inRange = nullptr;
    uint64_t closestDistSq = ~(uint64_t)0;
    bool insideChanged = false;

    for (auto* interactable : m_interactables) {
        if (!interactable) continue;

        // Off, or on an inactive object: the player is not inside.
        auto* go = getGameObject(interactable->gameObjectIndex);
        if (interactable->isDisabled() || !go || !go->isActive()) {
            insideChanged |= interactable->setInside(false);
            continue;
        }

        // Distance check, summed exactly from the raw values: fp12 squares of
        // scene-sized distances round to zero term by term (interactmath.hh).
        psyqo::FixedPoint<12> dx = playerX - go->position.x;
        psyqo::FixedPoint<12> dy = playerY - go->position.y;
        psyqo::FixedPoint<12> dz = playerZ - go->position.z;
        const bool box = interactable->flags & Interactable::BOX_SHAPE;
        if (box) {
            // From the player to the object's bounds. Up and down it is the
            // whole body that is near them: the position is the eyes.
            const AABB body = playerBox();
            dx.value = interactmath::gapToRange(playerX.value, go->aabbMinX, go->aabbMaxX);
            dz.value = interactmath::gapToRange(playerZ.value, go->aabbMinZ, go->aabbMaxZ);
            dy.value = body.max.y.value < go->aabbMinY   ? body.max.y.value - go->aabbMinY
                       : body.min.y.value > go->aabbMaxY ? body.min.y.value - go->aabbMaxY
                                                         : 0;
        }
        uint64_t distSq = interactmath::distanceSquared(dx.value, dy.value, dz.value);

        bool inside = box ? interactmath::inBoxRange(dx.value, dy.value, dz.value, interactable->radiusSquared.value)
                          : interactmath::inRange(distSq, interactable->radiusSquared.value);
        insideChanged |= interactable->setInside(inside);
        if (!inside) continue;

        // Facing check, in the XZ plane. dx/dz point from the object to the
        // player, so the direction to the object is (-dx, -dz). The object is
        // faced when the angle between it and forward has a cosine of at least
        // facingCosine: dot >= facingCosine * |(dx, dz)|, compared squared to
        // avoid the square root. Done on the raw values in 64 bits, because
        // scene distances are small fractions of a unit and fp12 squares of
        // them round to zero.
        // A box is faced toward its closest point, and from within it always.
        if (interactable->requireLineOfSight() && !(box && dx.value == 0 && dz.value == 0)) {
            int64_t dot = -((int64_t)forwardX.value * dx.value + (int64_t)forwardZ.value * dz.value);
            int64_t lenSq = (int64_t)dx.value * dx.value + (int64_t)dz.value * dz.value;
            int64_t cosine = interactable->facingCosine;
            int64_t dotSq = dot * dot;
            int64_t limitSq = cosine * cosine * lenSq;
            if (cosine >= 0) {
                if (dot <= 0 || dotSq < limitSq) continue;
            } else {
                if (dot < 0 && dotSq > limitSq) continue;
            }
        }

        if (distSq < closestDistSq) {
            inRange = interactable;
            closestDistSq = distSq;
        }
    }

    // Nothing to use until its cooldown ends
    if (inRange && !inRange->canInteract()) inRange = nullptr;
    m_interactTarget = inRange;

    // onInteractEnter / onInteractExit, after the pass: a script may turn
    // interactables on or off.
    if (insideChanged) {
        for (auto* interactable : m_interactables) {
            if (!interactable || !interactable->takeInsideChange()) continue;
            auto* go = getGameObject(interactable->gameObjectIndex);
            if (!go) continue;
            if (!(interactable->flags & Interactable::INSIDE)) {
                L.OnInteractExit(go);
            } else if (interactable->isDisabled() || !go->isActive()) {
                // Turned off by a callback before its own enter
                interactable->flags &= ~Interactable::INSIDE;
            } else {
                L.OnInteractEnter(go);
            }
        }
        if (inRange) {
            auto* go = getGameObject(inRange->gameObjectIndex);
            if (inRange->isDisabled() || !go || !go->isActive()) m_interactTarget = inRange = nullptr;
        }
    }

#if PSXSPLASH_FEATURE_UI
    // Prompt canvas management: show only when in range AND can interact
    int newPromptCanvas = -1;
    if (inRange && inRange->showPrompt() && inRange->promptCanvasName[0] != '\0') {
        newPromptCanvas = m_uiSystem.findCanvas(inRange->promptCanvasName);
    }

    if (newPromptCanvas != s_activePromptCanvas) {
        // Hide old prompt
        if (s_activePromptCanvas >= 0) {
            m_uiSystem.setCanvasVisible(s_activePromptCanvas, false);
        }
        // Show new prompt
        if (newPromptCanvas >= 0) {
            m_uiSystem.setCanvasVisible(newPromptCanvas, true);
        }
        s_activePromptCanvas = newPromptCanvas;
    }
#endif

    if (!inRange) return;

    // Pressed this frame: one of the Interact action's inputs if a script set
    // it, else this interactable's own button.
    uint32_t inputs = playeractions::interactInputs(m_playerBindings, inRange->interactButton);
    if (!(inputs & m_controls[0].getButtonsPressed())) return;

    // Trigger the interaction
    triggerInteraction(getGameObject(inRange->gameObjectIndex));
    inRange->triggerCooldown();
}

void psxsplash::SceneManager::triggerInteraction(GameObject* interactable) {
    if (!interactable) return;
    L.OnInteract(interactable);
}

// ============================================================================
// ENABLE/DISABLE SYSTEM
// ============================================================================

void psxsplash::SceneManager::setObjectActive(GameObject* go, bool active) {
    if (!go) return;

    bool wasActive = go->isActive();
    if (wasActive == active) return;  // No change

    go->setActive(active);

    // Fire appropriate event
    if (active) {
        L.OnEnable(go);
    }
    else {
        L.OnDisable(go);
    }
}

int psxsplash::SceneManager::objectIndexOf(const GameObject* go) const {
    if (!go || m_gameObjects.empty()) return -1;
    // The objects are one contiguous run of the pack, so the index is the
    // pointer difference; the lookup then confirms it really is one of them.
    const ptrdiff_t diff = go - m_gameObjects[0];
    if (diff < 0 || size_t(diff) >= m_gameObjects.size() || m_gameObjects[size_t(diff)] != go) return -1;
    return int(diff);
}

void psxsplash::SceneManager::processEnableDisableEvents() {
    // Process any pending enable/disable flags.
    // Uses raw bit manipulation on flagsAsInt instead of the BitField
    // accessors to avoid a known issue where the BitSpan get/set
    // operations don't behave correctly on the MIPS target.
    for (auto* go : m_gameObjects) {
        if (!go) continue;

        // Bit 1 = pendingEnable
        if (go->flagsAsInt & 0x02) {
            go->flagsAsInt &= ~0x02u;  // clear pending
            if (!(go->flagsAsInt & 0x01)) {  // if not already active
                go->flagsAsInt |= 0x01;  // set active
                L.OnEnable(go);
            }
        }

        // Bit 2 = pendingDisable
        if (go->flagsAsInt & 0x04) {
            go->flagsAsInt &= ~0x04u;  // clear pending
            if (go->flagsAsInt & 0x01) {  // if currently active
                go->setActive(false);
                L.OnDisable(go);
            }
        }
    }
}
