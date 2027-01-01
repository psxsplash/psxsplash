#pragma once

#include <psyqo/matrix.hh>
#include <psyqo/vector.hh>

#include "../audio/audiomanager.hh"
#include "../mesh/compactmesh.hh"
#include "../mesh/mesh.hh"

namespace psxsplash {

class Lua;  // Forward declaration

// Component index constants - 0xFFFF means no component
constexpr uint16_t NO_COMPONENT = 0xFFFF;

/**
 * GameObject flags, one bit each. The exporter and SceneManager also read and
 * write these as raw masks on flagsAsInt, so the values here are the contract.
 *
 * Bit 0: active - whether object is active in scene
 * Bit 1: pendingEnable - flag for deferred enable (to batch Lua calls)
 * Bit 2: pendingDisable - flag for deferred disable
 * Bit 3: dynamicMoved - object position was changed at runtime (BVH stale)
 * Bit 4: skinned - drawn by the skinned-mesh pass
 * Bit 5: backgroundHidden - runtime only: baked into the background showing,
 *        so not drawn (still active: it collides and triggers)
 * Bit 6: hidden - not drawn, no shadow (still active: it collides, triggers and
 *        runs its script). Set by the exporter and by Entity.SetVisible
 * Bit 7: overWalkable - runtime only: there was a walkable floor under it at the
 *        last check (kept for objects with onLeaveWalkable)
 * Bit 8: turnedOff - runtime only: switched off since the last hit box check, and
 *        maybe on again
 * Bit 9: otherLod - runtime only: another version of it is drawn at this distance
 *        (lodmath.hh)
 * Bit 10: lodVersion - runtime only: it is a farther version of another object;
 *        scripts do not see it
 * Bit 11: lodGone - runtime only: past its last distance, nothing of it is drawn
 * Bit 12: ownPass - runtime only: drawn like a moved object, not from the BVH
 * Bit 16: dynamicLit - point lights are applied to this mesh at runtime
 * Bit 17: dynamicLitSmooth - ... per vertex rather than per triangle
 * Bits 18-19: facing - drawn turned to the camera (facing.hh Mode)
 * Bit 20: compact - its triangles are a CompactMesh, not an array of Tri
 */
class GameObject final {
    static constexpr uint32_t kActive = 0x01;
    static constexpr uint32_t kPendingEnable = 0x02;
    static constexpr uint32_t kPendingDisable = 0x04;
    static constexpr uint32_t kDynamicMoved = 0x08;
    static constexpr uint32_t kSkinned = 0x10;
    static constexpr uint32_t kBackgroundHidden = 0x20;
    static constexpr uint32_t kHidden = 0x40;
    static constexpr uint32_t kOverWalkable = 0x80;
    static constexpr uint32_t kTurnedOff = 0x100;
    static constexpr uint32_t kOtherLod = 0x200;
    static constexpr uint32_t kLodVersion = 0x400;
    static constexpr uint32_t kLodGone = 0x800;
    static constexpr uint32_t kOwnPass = 0x1000;

    bool hasFlag(uint32_t f) const { return (flagsAsInt & f) != 0; }
    void setFlag(uint32_t f, bool on) { flagsAsInt = on ? (flagsAsInt | f) : (flagsAsInt & ~f); }

  public:
    union {
        Tri *polygons;
        CompactMesh *compactMesh;  // with isCompact()
        uint32_t polygonsOffset;
    };
    psyqo::Vec3 position;
    psyqo::Matrix33 rotation;
    
    // Mesh data
    uint16_t polyCount;
    int16_t luaFileIndex;
    
    uint32_t flagsAsInt;
    
    // Component indices (0xFFFF = no component)
    uint16_t interactableIndex;
    psyqo::PrimPieces::UVCoords uvOffset;       // Was healthIndex (legacy)
    // Runtime-only: Lua event bitmask (set during RegisterGameObject)
    // In the splashpack binary these 4 bytes are _reserved1 + _reserved2 (zeros).
    uint32_t eventMask;
    
    // World-space AABB (20.12 fixed-point, 24 bytes)
    // Used for per-object frustum culling before iterating triangles
    int32_t aabbMinX, aabbMinY, aabbMinZ;
    int32_t aabbMaxX, aabbMaxY, aabbMaxZ;
    
    // Basic accessors
    bool isActive() const { return hasFlag(kActive); }
    
    // setActive with Lua event support - call the version that takes Lua& for events
    void setActive(bool active) {
        // Before anything can move it: its sounds stay here.
        if (!active) AudioManager::leaveBehind(position);
        flagsAsInt = active ? flagsAsInt | kActive : (flagsAsInt & ~(kActive | kOverWalkable)) | kTurnedOff;
    }
    bool wasTurnedOff() const { return hasFlag(kTurnedOff); }
    void clearTurnedOff() { setFlag(kTurnedOff, false); }
    
    // Deferred enable/disable for batched Lua calls
    bool isPendingEnable() const { return hasFlag(kPendingEnable); }
    bool isPendingDisable() const { return hasFlag(kPendingDisable); }
    void setPendingEnable(bool pending) { setFlag(kPendingEnable, pending); }
    void setPendingDisable(bool pending) { setFlag(kPendingDisable, pending); }
    
    // Dynamic movement tracking (BVH position stale)
    bool isDynamicMoved() const { return hasFlag(kDynamicMoved); }
    void setDynamicMoved(bool moved) { setFlag(kDynamicMoved, moved); }
    
    // Skinned mesh flag (bit 4)
    bool isSkinned() const { return hasFlag(kSkinned); }

    // Drawn this frame: active, not hidden and not baked into the background
    // showing, and the version for this distance. One mask test, so the render loops pay nothing for it.
    bool isDrawn() const { return (flagsAsInt & (kActive | kBackgroundHidden | kHidden | kOtherLod)) == kActive; }
    // Casts a shadow this frame: the baked background holds no shadow of it.
    bool castsShadow() const { return (flagsAsInt & (kActive | kHidden)) == kActive; }
    bool isVisible() const { return !hasFlag(kHidden); }
    void setVisible(bool visible) { setFlag(kHidden, !visible); }
    bool isOtherLod() const { return hasFlag(kOtherLod); }
    void setOtherLod(bool other) { setFlag(kOtherLod, other); }
    bool isLodVersion() const { return hasFlag(kLodVersion); }
    void setLodVersion() { setFlag(kLodVersion, true); }
    bool isLodGone() const { return hasFlag(kLodGone); }
    void setLodGone(bool gone) { setFlag(kLodGone, gone); }
    // Drawn by its own box and all its triangles, not by the BVH's: it moved, or
    // it has levels of detail, whose undrawn versions the BVH walk would have to
    // step over triangle by triangle.
    bool inOwnPass() const { return (flagsAsInt & (kDynamicMoved | kOwnPass)) != 0; }
    void setOwnPass() { setFlag(kOwnPass, true); }
    void setBackgroundHidden(bool hidden) { setFlag(kBackgroundHidden, hidden); }
    bool isOverWalkable() const { return hasFlag(kOverWalkable); }
    void setOverWalkable(bool over) { setFlag(kOverWalkable, over); }

    // Point lights affect this mesh. Skinned meshes ignore it. Bits 16 and 17
    // are raw masks written by the exporter, clear of the low flag bits.
    static constexpr uint32_t DYNAMIC_LIT_BIT = 0x10000;
    bool isDynamicLit() const { return (flagsAsInt & DYNAMIC_LIT_BIT) != 0; }
    // Bit 17: light per vertex instead of per triangle. About 3x the cost per
    // lit triangle in pcsx-redux; only meaningful with bit 16.
    static constexpr uint32_t DYNAMIC_LIT_SMOOTH_BIT = 0x20000;
    bool isDynamicLitSmooth() const { return (flagsAsInt & DYNAMIC_LIT_SMOOTH_BIT) != 0; }
    
    // Bits 18 and 19: drawn turned to the camera, a facing::Mode. The object's
    // rotation is left alone. Skinned meshes ignore it.
    static constexpr uint32_t FACING_SHIFT = 18;
    uint32_t facing() const { return (flagsAsInt >> FACING_SHIFT) & 3; }

    // Read polygons only when this is false, or go through triangle().
    static constexpr uint32_t COMPACT_BIT = 0x100000;
    bool isCompact() const { return (flagsAsInt & COMPACT_BIT) != 0; }

    /// Triangle i of either kind of mesh. Outside the render loops, which keep
    /// a CompactReader open instead. scratch holds a compact mesh's triangle.
    const Tri& triangle(uint32_t i, CompactReader& scratch) const {
        if (!isCompact()) return polygons[i];
        scratch.open(compactMesh);
        return scratch.triangle(i);
    }

    // Component checks
    bool hasInteractable() const { return interactableIndex != NO_COMPONENT; }
};
static_assert(sizeof(GameObject) == 92, "GameObject is not 92 bytes");

}  // namespace psxsplash