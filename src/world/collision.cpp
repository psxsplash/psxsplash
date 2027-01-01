#include "collision.hh"
#include "../scene/scenemanager.hh"
#include "triggershape.hh"

#include <psyqo/alloc.h>
#include <psyqo/fixed-point.hh>
#include <psyqo/xprintf.h>

using FP = psyqo::FixedPoint<12>;

namespace psxsplash {

psyqo::FixedPoint<12> SpatialGrid::WORLD_MIN = FP(-16);
psyqo::FixedPoint<12> SpatialGrid::WORLD_MAX = FP(16);
psyqo::FixedPoint<12> SpatialGrid::CELL_SIZE = FP(4);

void AABB::expand(const psyqo::Vec3& delta) {
    psyqo::FixedPoint<12> zero;
    if (delta.x > zero) max.x = max.x + delta.x;
    else min.x = min.x + delta.x;
    if (delta.y > zero) max.y = max.y + delta.y;
    else min.y = min.y + delta.y;
    if (delta.z > zero) max.z = max.z + delta.z;
    else min.z = min.z + delta.z;
}

// ============================================================================
// SpatialGrid Implementation
// ============================================================================

void SpatialGrid::clear() {
    for (int i = 0; i < CELL_COUNT; i++) {
        m_cells[i].count = 0;
    }
}

void SpatialGrid::worldToGrid(const psyqo::Vec3& pos, int& gx, int& gy, int& gz) const {
    auto px = pos.x;
    auto py = pos.y;
    auto pz = pos.z;
    
    if (px < WORLD_MIN) px = WORLD_MIN;
    if (px > WORLD_MAX) px = WORLD_MAX;
    if (py < WORLD_MIN) py = WORLD_MIN;
    if (py > WORLD_MAX) py = WORLD_MAX;
    if (pz < WORLD_MIN) pz = WORLD_MIN;
    if (pz > WORLD_MAX) pz = WORLD_MAX;
    
    gx = ((px - WORLD_MIN) / CELL_SIZE).integer();
    gy = ((py - WORLD_MIN) / CELL_SIZE).integer();
    gz = ((pz - WORLD_MIN) / CELL_SIZE).integer();
    
    if (gx < 0) gx = 0;
    if (gx >= GRID_SIZE) gx = GRID_SIZE - 1;
    if (gy < 0) gy = 0;
    if (gy >= GRID_SIZE) gy = GRID_SIZE - 1;
    if (gz < 0) gz = 0;
    if (gz >= GRID_SIZE) gz = GRID_SIZE - 1;
}

void SpatialGrid::insert(uint16_t objectIndex, const AABB& bounds) {
    int minGx, minGy, minGz;
    int maxGx, maxGy, maxGz;
    
    worldToGrid(bounds.min, minGx, minGy, minGz);
    worldToGrid(bounds.max, maxGx, maxGy, maxGz);
    
    for (int gz = minGz; gz <= maxGz; gz++) {
        for (int gy = minGy; gy <= maxGy; gy++) {
            for (int gx = minGx; gx <= maxGx; gx++) {
                int cellIndex = gx + gy * GRID_SIZE + gz * GRID_SIZE * GRID_SIZE;
                Cell& cell = m_cells[cellIndex];
                
                if (cell.count < MAX_OBJECTS_PER_CELL) {
                    cell.objectIndices[cell.count++] = objectIndex;
                }
            }
        }
    }
}

int SpatialGrid::queryAABB(const AABB& bounds, uint16_t* output, int maxResults) const {
    int resultCount = 0;
    
    int minGx, minGy, minGz;
    int maxGx, maxGy, maxGz;
    
    worldToGrid(bounds.min, minGx, minGy, minGz);
    worldToGrid(bounds.max, maxGx, maxGy, maxGz);
    
    uint32_t addedMaskLow = 0;
    uint32_t addedMaskHigh = 0;
    
    for (int gz = minGz; gz <= maxGz; gz++) {
        for (int gy = minGy; gy <= maxGy; gy++) {
            for (int gx = minGx; gx <= maxGx; gx++) {
                int cellIndex = gx + gy * GRID_SIZE + gz * GRID_SIZE * GRID_SIZE;
                const Cell& cell = m_cells[cellIndex];
                
                for (int i = 0; i < cell.count; i++) {
                    uint16_t objIndex = cell.objectIndices[i];
                    
                    if (objIndex < 32) {
                        uint32_t bit = 1U << objIndex;
                        if (addedMaskLow & bit) continue;
                        addedMaskLow |= bit;
                    } else if (objIndex < 64) {
                        uint32_t bit = 1U << (objIndex - 32);
                        if (addedMaskHigh & bit) continue;
                        addedMaskHigh |= bit;
                    }
                    
                    if (resultCount < maxResults) {
                        output[resultCount++] = objIndex;
                    }
                }
            }
        }
    }
    
    return resultCount;
}

// ============================================================================
// CollisionSystem Implementation
// ============================================================================

void CollisionSystem::init(int colliderCount, int triggerBoxCount, int hitBoxCount) {
    release();
    if (colliderCount > MAX_COLLIDERS) colliderCount = MAX_COLLIDERS;
    if (triggerBoxCount > MAX_TRIGGER_BOXES) triggerBoxCount = MAX_TRIGGER_BOXES;
    if (colliderCount <= 0) colliderCount = 0;
    if (triggerBoxCount <= 0) triggerBoxCount = 0;
    if (hitBoxCount > HitBoxes::MAX) {
        printf("Collision: %d hit boxes, only the first %d work\n", hitBoxCount, HitBoxes::MAX);
        hitBoxCount = HitBoxes::MAX;
    }
    if (hitBoxCount <= 0) hitBoxCount = 0;
    if (colliderCount == 0 && triggerBoxCount == 0 && hitBoxCount == 0) return;

    static_assert(alignof(SpatialGrid) <= 8 && alignof(CollisionResult) <= 4 && alignof(CollisionData) <= 4 &&
                      alignof(TriggerBoxData) <= 4 && alignof(TriggerPair) <= 4,
                  "storage layout assumes 4-byte alignment");
    const uint32_t gridBytes = colliderCount ? sizeof(SpatialGrid) : 0;
    const uint32_t resultBytes = colliderCount ? MAX_COLLISION_RESULTS * sizeof(CollisionResult) : 0;
    const uint32_t bytes = gridBytes + resultBytes + colliderCount * sizeof(CollisionData) +
                           triggerBoxCount * (sizeof(TriggerBoxData) + sizeof(TriggerPair)) +
                           (hitBoxCount ? HitBoxes::bytesFor(hitBoxCount) : 0);
    m_storage = psyqo_malloc(bytes);
    if (!m_storage) {
        printf("Collision: no heap for %d colliders / %d triggers / %d hit boxes (%u bytes), collision disabled\n",
               colliderCount, triggerBoxCount, hitBoxCount, (unsigned)bytes);
        return;
    }
    m_storageBytes = bytes;
    uint8_t* p = static_cast<uint8_t*>(m_storage);
    if (colliderCount) {
        m_grid = reinterpret_cast<SpatialGrid*>(p);
        p += gridBytes;
        m_results = reinterpret_cast<CollisionResult*>(p);
        p += resultBytes;
        m_colliders = reinterpret_cast<CollisionData*>(p);
        p += colliderCount * sizeof(CollisionData);
    }
    if (triggerBoxCount) {
        m_triggerBoxes = reinterpret_cast<TriggerBoxData*>(p);
        p += triggerBoxCount * sizeof(TriggerBoxData);
        m_triggerPairs = reinterpret_cast<TriggerPair*>(p);
        p += triggerBoxCount * sizeof(TriggerPair);
    }
    if (hitBoxCount) m_hitBoxes.attach(p, hitBoxCount);
    m_colliderCapacity = colliderCount;
    m_triggerBoxCapacity = triggerBoxCount;
    reset();
}

void CollisionSystem::release() {
    if (m_storage) psyqo_free(m_storage);
    m_storage = nullptr;
    m_storageBytes = 0;
    m_colliders = nullptr;
    m_triggerBoxes = nullptr;
    m_grid = nullptr;
    m_results = nullptr;
    m_triggerPairs = nullptr;
    m_hitBoxes.detach();
    m_colliderCapacity = 0;
    m_triggerBoxCapacity = 0;
    reset();
}

void CollisionSystem::reset() {
    m_colliderCount = 0;
    m_triggerBoxCount = 0;
    m_resultCount = 0;
    m_triggerPairCount = 0;
    if (m_grid) m_grid->clear();
}

void CollisionSystem::registerCollider(uint16_t gameObjectIndex, const AABB& localBounds,
                                        CollisionType type, CollisionMask mask) {
    if (m_colliderCount >= m_colliderCapacity) return;

    CollisionData& data = m_colliders[m_colliderCount++];
    data.localBounds = localBounds;
    data.bounds = localBounds;
    data.type = type;
    data.layerMask = mask;
    data.gameObjectIndex = gameObjectIndex;
}

void CollisionSystem::registerTriggerBox(const AABB& bounds, int16_t luaFileIndex, uint16_t followObject,
                                         uint8_t shape) {
    if (m_triggerBoxCount >= m_triggerBoxCapacity) return;

    TriggerBoxData& tb = m_triggerBoxes[m_triggerBoxCount++];
    tb.bounds = bounds;
    tb.luaFileIndex = luaFileIndex;
    tb.followObject = followObject;
    tb.flags = 0;
    tb.shape = shape;
}

void CollisionSystem::registerHitBox(uint16_t gameObjectIndex, const AABB& localBounds, uint8_t shape, uint8_t groups,
                                     uint8_t hits) {
    const int32_t lo[3] = {localBounds.min.x.value, localBounds.min.y.value, localBounds.min.z.value};
    const int32_t hi[3] = {localBounds.max.x.value, localBounds.max.y.value, localBounds.max.z.value};
    m_hitBoxes.add(gameObjectIndex, lo, hi, shape, groups, hits);
}

void CollisionSystem::detectHits(const AABB& playerAABB, SceneManager& scene) {
    if (!m_hitBoxes.count()) return;
    const int32_t lo[3] = {playerAABB.min.x.value, playerAABB.min.y.value, playerAABB.min.z.value};
    const int32_t hi[3] = {playerAABB.max.x.value, playerAABB.max.y.value, playerAABB.max.z.value};
    m_hitBoxes.update(
        [&scene](uint32_t object, int32_t* at, bool& wasOff) {
            GameObject* go = scene.getGameObject(object);
            if (!go) return false;
            wasOff = go->wasTurnedOff();
            go->clearTurnedOff();
            if (!go->isActive()) return false;
            at[0] = go->position.x.value;
            at[1] = go->position.y.value;
            at[2] = go->position.z.value;
            return true;
        },
        lo, hi);
    auto isOn = [&scene](uint32_t object) {
        const GameObject* go = scene.getGameObject(object);
        return go && go->isActive() && !go->wasTurnedOff();
    };
    m_hitBoxes.dispatch(isOn, [&scene](uint32_t self, uint32_t other) { scene.fireCollision(self, other, true); },
                        [&scene](uint32_t self, uint32_t other) { scene.fireCollision(self, other, false); },
                        [&scene](uint32_t self) { scene.fireCollideWithPlayer(self); });
}

int CollisionSystem::detectCollisions(const AABB& playerAABB, psyqo::Vec3& pushBack, SceneManager& scene) {
    m_resultCount = 0;
    const FP zero(0);
    pushBack = psyqo::Vec3{zero, zero, zero};
    if (!m_grid) return 0;

    // Rebuild spatial grid with active colliders only
    m_grid->clear();
    for (int i = 0; i < m_colliderCount; i++) {
        auto* go = scene.getGameObject(m_colliders[i].gameObjectIndex);
        if (go && go->isActive()) {
            // Where the object is now.
            m_colliders[i].bounds.min = m_colliders[i].localBounds.min + go->position;
            m_colliders[i].bounds.max = m_colliders[i].localBounds.max + go->position;
            m_grid->insert(i, m_colliders[i].bounds);
        }
    }
    
    // Test player AABB against all colliders for push-back
    uint16_t nearby[32];
    int nearbyCount = m_grid->queryAABB(playerAABB, nearby, 32);
    
    for (int j = 0; j < nearbyCount; j++) {
        int idx = nearby[j];
        const CollisionData& collider = m_colliders[idx];
        if (collider.type == CollisionType::None) continue;
        
        psyqo::Vec3 normal;
        psyqo::FixedPoint<12> penetration;
        
        if (testAABB(playerAABB, collider.bounds, normal, penetration)) {
            // Accumulate push-back along the separation normal
            pushBack.x = pushBack.x + normal.x * penetration;
            pushBack.y = pushBack.y + normal.y * penetration;
            pushBack.z = pushBack.z + normal.z * penetration;
            
            if (m_resultCount < MAX_COLLISION_RESULTS) {
                CollisionResult& result = m_results[m_resultCount++];
                result.objectA = 0xFFFF; // player
                result.objectB = collider.gameObjectIndex;
                result.normal = normal;
                result.penetration = penetration;
            }
        }
    }
    
    return m_resultCount;
}

void CollisionSystem::detectTriggers(const AABB& playerAABB, SceneManager& scene) {
    // Mark all existing pairs as potentially stale
    for (int i = 0; i < m_triggerPairCount; i++) {
        m_triggerPairs[i].framesSinceContact++;
    }

    // Test player against each trigger box
    for (int ti = 0; ti < m_triggerBoxCount; ti++) {
        TriggerBoxData& tb = m_triggerBoxes[ti];
        // Good for one check, and read before any Lua below can set it again.
        const bool silent = tb.flags & TriggerBoxData::SILENT;
        tb.flags &= ~TriggerBoxData::SILENT;

        TriggerPair* pair = nullptr;
        for (int pi = 0; pi < m_triggerPairCount; pi++) {
            if (m_triggerPairs[pi].triggerIndex == ti) {
                pair = &m_triggerPairs[pi];
                break;
            }
        }

        if (tb.flags & TriggerBoxData::DISABLED) {
            if (pair) pair->state = silent ? TriggerPair::DROP : TriggerPair::EXIT;
            continue;
        }

        // A box on an entity goes where the entity is now.
        AABB bounds = tb.bounds;
        if (tb.followObject) {
            const GameObject* go = scene.getGameObject(tb.followObject - 1);
            if (go) {
                bounds.min += go->position;
                bounds.max += go->position;
            }
        }

        if (!playerAABB.intersects(bounds)) continue;
        if (tb.shape != triggershape::BOX) {
            const int32_t min[3] = {bounds.min.x.value, bounds.min.y.value, bounds.min.z.value};
            const int32_t max[3] = {bounds.max.x.value, bounds.max.y.value, bounds.max.z.value};
            const int32_t lo[3] = {playerAABB.min.x.value, playerAABB.min.y.value, playerAABB.min.z.value};
            const int32_t hi[3] = {playerAABB.max.x.value, playerAABB.max.y.value, playerAABB.max.z.value};
            if (!triggershape::touches(tb.shape, min, max, lo, hi)) continue;
        }

        if (pair) {
            pair->framesSinceContact = 0;
        } else if (m_triggerPairCount < m_triggerBoxCapacity) {
            m_triggerPairs[m_triggerPairCount++] = {
                .triggerIndex = uint16_t(ti),
                .framesSinceContact = 0,
                .state = silent ? TriggerPair::INSIDE : TriggerPair::ENTER,
            };
        }
    }

    // Process pairs: fire events and clean up exited pairs
    int writeIndex = 0;
    for (int i = 0; i < m_triggerPairCount; i++) {
        TriggerPair& pair = m_triggerPairs[i];
        const TriggerBoxData& tb = m_triggerBoxes[pair.triggerIndex];

        if (pair.state == TriggerPair::DROP) continue;
        if (pair.state == TriggerPair::ENTER) {
            // Turned off by a callback earlier in this loop
            if (tb.flags & TriggerBoxData::DISABLED) continue;
            pair.state = TriggerPair::INSIDE;
            scene.fireTriggerEnter(tb.luaFileIndex, pair.triggerIndex);
        } else if (pair.state == TriggerPair::EXIT || pair.framesSinceContact > 2) {
            pair.state = TriggerPair::EXIT;
            scene.fireTriggerExit(tb.luaFileIndex, pair.triggerIndex);
            continue;
        }
        m_triggerPairs[writeIndex++] = pair;
    }
    m_triggerPairCount = writeIndex;
}

void CollisionSystem::setTriggerEnabled(int triggerIndex, bool enabled, bool fireEvents) {
    if (triggerIndex < 0 || triggerIndex >= m_triggerBoxCount) return;
    TriggerBoxData& tb = m_triggerBoxes[triggerIndex];
    if (enabled == !(tb.flags & TriggerBoxData::DISABLED)) return;
    tb.flags = (enabled ? 0 : TriggerBoxData::DISABLED) | (fireEvents ? 0 : TriggerBoxData::SILENT);
}

bool CollisionSystem::isTriggerEnabled(int triggerIndex) const {
    if (triggerIndex < 0 || triggerIndex >= m_triggerBoxCount) return false;
    return !(m_triggerBoxes[triggerIndex].flags & TriggerBoxData::DISABLED);
}

bool CollisionSystem::isInsideTrigger(int triggerIndex) const {
    if (!isTriggerEnabled(triggerIndex)) return false;
    for (int i = 0; i < m_triggerPairCount; i++) {
        const TriggerPair& pair = m_triggerPairs[i];
        if (pair.triggerIndex == triggerIndex) return pair.state != TriggerPair::EXIT;
    }
    return false;
}

uint32_t CollisionSystem::disabledTriggers() const {
    static_assert(MAX_TRIGGER_BOXES <= 32, "one bit per box");
    uint32_t mask = 0;
    for (int i = 0; i < m_triggerBoxCount; i++) {
        if (m_triggerBoxes[i].flags & TriggerBoxData::DISABLED) mask |= 1u << i;
    }
    return mask;
}

bool CollisionSystem::testAABB(const AABB& a, const AABB& b,
                                psyqo::Vec3& normal, psyqo::FixedPoint<12>& penetration) const {
    if (a.max.x < b.min.x || a.min.x > b.max.x) return false;
    if (a.max.y < b.min.y || a.min.y > b.max.y) return false;
    if (a.max.z < b.min.z || a.min.z > b.max.z) return false;
    
    auto overlapX1 = a.max.x - b.min.x;
    auto overlapX2 = b.max.x - a.min.x;
    auto overlapY1 = a.max.y - b.min.y;
    auto overlapY2 = b.max.y - a.min.y;
    auto overlapZ1 = a.max.z - b.min.z;
    auto overlapZ2 = b.max.z - a.min.z;
    
    auto minOverlapX = (overlapX1 < overlapX2) ? overlapX1 : overlapX2;
    auto minOverlapY = (overlapY1 < overlapY2) ? overlapY1 : overlapY2;
    auto minOverlapZ = (overlapZ1 < overlapZ2) ? overlapZ1 : overlapZ2;
    
    const FP zero(0);
    const FP one(1);
    const FP negOne(-1);
    
    if (minOverlapX <= minOverlapY && minOverlapX <= minOverlapZ) {
        penetration = minOverlapX;
        normal = psyqo::Vec3{(overlapX1 < overlapX2) ? negOne : one, zero, zero};
    } else if (minOverlapY <= minOverlapZ) {
        penetration = minOverlapY;
        normal = psyqo::Vec3{zero, (overlapY1 < overlapY2) ? negOne : one, zero};
    } else {
        penetration = minOverlapZ;
        normal = psyqo::Vec3{zero, zero, (overlapZ1 < overlapZ2) ? negOne : one};
    }
    
    return true;
}

} // namespace psxsplash
