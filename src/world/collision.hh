#pragma once

#include <psyqo/fixed-point.hh>
#include <psyqo/vector.hh>
#include <EASTL/vector.h>

#include "../core/gameobject.hh"
#include "hitbox.hh"

namespace psxsplash {

class SceneManager;

enum class CollisionType : uint8_t {
    None = 0,
    Solid = 1,
};

using CollisionMask = uint8_t;

struct AABB {
    psyqo::Vec3 min;
    psyqo::Vec3 max;
    
    bool intersects(const AABB& other) const {
        return (min.x <= other.max.x && max.x >= other.min.x) &&
               (min.y <= other.max.y && max.y >= other.min.y) &&
               (min.z <= other.max.z && max.z >= other.min.z);
    }
    
    bool contains(const psyqo::Vec3& point) const {
        return (point.x >= min.x && point.x <= max.x) &&
               (point.y >= min.y && point.y <= max.y) &&
               (point.z >= min.z && point.z <= max.z);
    }
    
    void expand(const psyqo::Vec3& delta);
};
static_assert(sizeof(AABB) == 24);

struct CollisionData {
    AABB localBounds;  // relative to the object's position
    AABB bounds;       // in the world, of this frame's check
    CollisionType type;
    CollisionMask layerMask;
    uint16_t gameObjectIndex;
};

struct CollisionResult {
    uint16_t objectA;
    uint16_t objectB;
    psyqo::Vec3 normal;
    psyqo::FixedPoint<12> penetration;
};

struct TriggerBoxData {
    static constexpr uint8_t DISABLED = 1 << 0;  // off: the player is never inside
    static constexpr uint8_t SILENT = 1 << 1;    // the last on/off change fires no enter/exit

    AABB bounds;  // world space, or relative to the followed object's position
    int16_t luaFileIndex;
    uint16_t followObject;  // GameObject index + 1, 0 = fixed in the world
    uint8_t flags;
    uint8_t shape;  // triggershape.hh; its bounds are the ones above
    uint8_t padding[2];
};

struct TriggerPair {
    enum State : uint8_t { ENTER, INSIDE, EXIT, DROP };  // DROP: gone without an event

    uint16_t triggerIndex;
    uint8_t framesSinceContact;
    uint8_t state;
};

class SpatialGrid {
public:
    static constexpr int GRID_SIZE = 8;
    static constexpr int CELL_COUNT = GRID_SIZE * GRID_SIZE * GRID_SIZE;
    static constexpr int MAX_OBJECTS_PER_CELL = 16;

    static psyqo::FixedPoint<12> WORLD_MIN;
    static psyqo::FixedPoint<12> WORLD_MAX;
    static psyqo::FixedPoint<12> CELL_SIZE;

    struct Cell {
        uint16_t objectIndices[MAX_OBJECTS_PER_CELL];
        uint8_t count;
        uint8_t padding[3];
    };

    void clear();
    void insert(uint16_t objectIndex, const AABB& bounds);
    int queryAABB(const AABB& bounds, uint16_t* output, int maxResults) const;

private:
    Cell m_cells[CELL_COUNT];
    void worldToGrid(const psyqo::Vec3& pos, int& gx, int& gy, int& gz) const;
};

class CollisionSystem {
public:
    static constexpr int MAX_COLLIDERS = 64;
    static constexpr int MAX_TRIGGER_BOXES = 32;
    static constexpr int MAX_TRIGGER_PAIRS = 32;
    static constexpr int MAX_COLLISION_RESULTS = 32;

    CollisionSystem() = default;
    ~CollisionSystem() { release(); }
    CollisionSystem(const CollisionSystem&) = delete;
    CollisionSystem& operator=(const CollisionSystem&) = delete;

    /// Allocates room for a scene's colliders, trigger boxes and hit boxes
    /// (capped at MAX_COLLIDERS / MAX_TRIGGER_BOXES / HitBoxes::MAX) in one heap
    /// block. A scene with none allocates nothing, and every query below is then
    /// a no-op.
    void init(int colliderCount, int triggerBoxCount, int hitBoxCount);
    /// Frees the block. Runs with the scene teardown.
    void release();
    void reset();

    /// Heap bytes held for the loaded scene (0 when it has no colliders/triggers).
    uint32_t storageBytes() const { return m_storageBytes; }

    // localBounds: relative to the object's position, which it moves with.
    void registerCollider(uint16_t gameObjectIndex, const AABB& localBounds,
                          CollisionType type, CollisionMask mask);

    // followObject: GameObject index + 1 the box moves with (bounds relative
    // to its position), 0 for a box fixed in the world.
    void registerTriggerBox(const AABB& bounds, int16_t luaFileIndex, uint16_t followObject = 0, uint8_t shape = 0);

    // localBounds: as registerCollider.
    void registerHitBox(uint16_t gameObjectIndex, const AABB& localBounds, uint8_t shape, uint8_t groups, uint8_t hits);

    /// Which objects touch which, and the onCollision events of it.
    void detectHits(const AABB& playerAABB, class SceneManager& scene);
    HitBoxes& hitBoxes() { return m_hitBoxes; }

    int detectCollisions(const AABB& playerAABB, psyqo::Vec3& pushBack, class SceneManager& scene);

    void detectTriggers(const AABB& playerAABB, class SceneManager& scene);

    int getTriggerBoxCount() const { return m_triggerBoxCount; }
    /// Turns a box on or off. The enter (on, with the player in it) or exit
    /// (off, same) fires at the next detectTriggers, unless fireEvents is false.
    void setTriggerEnabled(int triggerIndex, bool enabled, bool fireEvents);
    bool isTriggerEnabled(int triggerIndex) const;
    /// Whether the player is in the box: from its enter to its exit event.
    bool isInsideTrigger(int triggerIndex) const;
    /// Bit n set = box n is off.
    uint32_t disabledTriggers() const;

    const CollisionResult* getResults() const { return m_results; }
    int getResultCount() const { return m_resultCount; }

    int getColliderCount() const { return m_colliderCount; }

private:
    // All of these point into m_storage (null when the scene has none), and
    // so does m_hitBoxes. The grid
    // and results exist only with colliders; the pairs only with trigger boxes
    // (each box makes at most one pair with the player).
    void* m_storage = nullptr;
    uint32_t m_storageBytes = 0;

    CollisionData* m_colliders = nullptr;
    int m_colliderCapacity = 0;
    int m_colliderCount = 0;

    TriggerBoxData* m_triggerBoxes = nullptr;
    int m_triggerBoxCapacity = 0;
    int m_triggerBoxCount = 0;

    SpatialGrid* m_grid = nullptr;

    CollisionResult* m_results = nullptr;
    int m_resultCount = 0;

    TriggerPair* m_triggerPairs = nullptr;
    int m_triggerPairCount = 0;

    HitBoxes m_hitBoxes;

    bool testAABB(const AABB& a, const AABB& b,
                  psyqo::Vec3& normal, psyqo::FixedPoint<12>& penetration) const;
};

} // namespace psxsplash