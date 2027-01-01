#pragma once

#include <stddef.h>
#include <stdint.h>

namespace psxsplash {

// Forward declaration for Frustum::testAABB overload
struct RoomCell;

/// Triangle reference - points to a specific triangle in a specific object
struct TriangleRef {
    uint16_t objectIndex;
    uint16_t triangleIndex;
};
static_assert(sizeof(TriangleRef) == 4, "TriangleRef must be 4 bytes");

/// Neighbouring entries of a TriangleRef array.
struct RefRange {
    uint16_t first;
    uint16_t count;
};

/// BVH Node - stored in binary file
struct BVHNode {
    int32_t minX, minY, minZ;  
    int32_t maxX, maxY, maxZ; 

    uint16_t leftChild; 
    uint16_t rightChild; 

    uint16_t firstTriangle; 
    uint16_t triangleCount; 

    bool isLeaf() const {
        return leftChild == 0xFFFF && rightChild == 0xFFFF;
    }

    bool testPlane(int32_t nx, int32_t ny, int32_t nz, int32_t d) const {
        int32_t px = (nx >= 0) ? maxX : minX;
        int32_t py = (ny >= 0) ? maxY : minY;
        int32_t pz = (nz >= 0) ? maxZ : minZ;

        int64_t dot = ((int64_t)px * nx + (int64_t)py * ny + (int64_t)pz * nz) >> 12;
        return (dot + d) >= 0;
    }
};
static_assert(sizeof(BVHNode) == 32, "BVHNode must be 32 bytes");

/// BVH Tree header in binary file
struct BVHHeader {
    uint16_t nodeCount;
    uint16_t triangleRefCount;
};
static_assert(sizeof(BVHHeader) == 4, "BVHHeader must be 4 bytes");

/// Frustum planes for culling (6 planes)
struct Frustum {
    struct Plane {
        int32_t nx, ny, nz, d;
    };
    Plane planes[6]; 

    bool testAABB(const BVHNode& node) const {
        for (int i = 0; i < 6; i++) {
            if (!node.testPlane(planes[i].nx, planes[i].ny, planes[i].nz, planes[i].d)) {
                return false;  
            }
        }
        return true;
    }

    static constexpr uint32_t ALL_PLANES = 0x3f, OUTSIDE = ~0u;
    /// Tests the planes of `mask` (bit i: planes[i]) and returns those that
    /// cut the box, or OUTSIDE when it is behind one. What is inside the box is
    /// on the same side of every other plane, so it needs only these.
    uint32_t cutBy(const BVHNode& node, uint32_t mask) const {
        uint32_t cut = 0;
        for (int i = 0; mask != 0; i++, mask >>= 1) {
            if (!(mask & 1)) continue;
            const Plane& p = planes[i];
            if (!node.testPlane(p.nx, p.ny, p.nz, p.d)) return OUTSIDE;
            // The corner farthest behind the plane, as testPlane takes the one farthest in front.
            const int32_t x = p.nx >= 0 ? node.minX : node.maxX, y = p.ny >= 0 ? node.minY : node.maxY,
                          z = p.nz >= 0 ? node.minZ : node.maxZ;
            if ((((int64_t)x * p.nx + (int64_t)y * p.ny + (int64_t)z * p.nz) >> 12) + p.d < 0) cut |= 1u << i;
        }
        return cut;
    }

    // RoomCell overload defined after RoomCell struct (see below)
    inline bool testAABB(const RoomCell& cell) const;
};

/// BVH Manager - handles traversal and culling
class BVHManager {
public:
    /// Initialize from separate pointers (used by splashpack loader)
    void initialize(const BVHNode* nodes, uint16_t nodeCount,
                   const TriangleRef* triangleRefs, uint16_t triangleRefCount);

    /// The triangles in view, as ranges of triangleRefs(): one a leaf, or less,
    /// where neighbours in the list are both in view. Returns how many ranges.
    int cullFrustum(const Frustum& frustum, RefRange* out, int maxRanges) const;
    /// The most ranges cullFrustum can return.
    int getLeafCount() const { return (m_nodeCount + 1) / 2; }

    const TriangleRef* triangleRefs() const { return m_triangleRefs; }

    /// Get node count
    int getNodeCount() const { return m_nodeCount; }

    /// Get triangle ref count
    int getTriangleRefCount() const { return m_triangleRefCount; }

    /// Check if BVH is loaded
    bool isLoaded() const { return m_nodes != nullptr; }

    void relocate(intptr_t delta) {
        if (m_nodes) m_nodes = reinterpret_cast<const BVHNode*>(reinterpret_cast<intptr_t>(m_nodes) + delta);
        if (m_triangleRefs) m_triangleRefs = reinterpret_cast<const TriangleRef*>(reinterpret_cast<intptr_t>(m_triangleRefs) + delta);
    }

private:
    const BVHNode* m_nodes = nullptr;
    const TriangleRef* m_triangleRefs = nullptr;
    uint16_t m_nodeCount = 0;
    uint16_t m_triangleRefCount = 0;
};

// -- Room/portal data for interior scene occlusion --

/// Per-room data loaded from splashpack v11+.
/// AABB for point-in-room tests plus a range into the room triangle-ref array.
struct RoomData {
    int32_t aabbMinX, aabbMinY, aabbMinZ;  // 12 bytes
    int32_t aabbMaxX, aabbMaxY, aabbMaxZ;  // 12 bytes
    uint16_t firstTriRef;                   // 2 bytes - index into room tri-ref array
    uint16_t triRefCount;                   // 2 bytes
    uint16_t firstCell;                     // 2 bytes - index into cell array
    uint8_t  cellCount;                     // 1 byte  - typically 8 (2x2x2)
    uint8_t  portalRefCount;                // 1 byte  - number of portal refs for this room
    uint16_t firstPortalRef;                // 2 bytes - index into room-portal-ref array
    uint8_t  reverbPreset;                  // 1 byte  - reverb.hh preset id, 0 = scene default (was padding)
    uint8_t  startState;                    // 1 byte  - roommath::RoomState at load, 0 = normal (was padding)
};
static_assert(sizeof(RoomData) == 36, "RoomData must be 36 bytes");
static_assert(offsetof(RoomData, reverbPreset) == 34, "RoomData::reverbPreset is the low byte of the old pad word");
static_assert(offsetof(RoomData, startState) == 35, "RoomData::startState is the high byte of the old pad word");

/// Per-room portal reference - maps a room to its adjacent portals.
/// Stored in a flat array indexed by RoomData::firstPortalRef + i.
struct RoomPortalRef {
    uint16_t portalIndex;   // index into the portal array
    uint16_t otherRoom;     // room on the other side
};
static_assert(sizeof(RoomPortalRef) == 4, "RoomPortalRef must be 4 bytes");

/// Per-room spatial cell for sub-room frustum culling.
/// Each cell covers a fraction of a room's volume (typically 2x2x2 = 8 cells per room).
/// At runtime, frustum-test each cell's AABB to skip triangles in invisible sub-volumes.
struct RoomCell {
    int32_t minX, minY, minZ;   // 12 bytes - tight AABB around cell's actual triangles
    int32_t maxX, maxY, maxZ;   // 12 bytes
    uint16_t firstTriRef;        // 2 bytes  - index into room tri-ref array
    uint16_t triRefCount;        // 2 bytes

    /// P-vertex frustum plane test (same algorithm as BVHNode::testPlane)
    bool testPlane(int32_t nx, int32_t ny, int32_t nz, int32_t d) const {
        int32_t px = (nx >= 0) ? maxX : minX;
        int32_t py = (ny >= 0) ? maxY : minY;
        int32_t pz = (nz >= 0) ? maxZ : minZ;
        int64_t dot = ((int64_t)px * nx + (int64_t)py * ny + (int64_t)pz * nz) >> 12;
        return (dot + d) >= 0;
    }
};
static_assert(sizeof(RoomCell) == 28, "RoomCell must be 28 bytes");

// Deferred implementation of Frustum::testAABB(RoomCell) - needs full RoomCell definition.
inline bool Frustum::testAABB(const RoomCell& cell) const {
    for (int i = 0; i < 6; i++) {
        if (!cell.testPlane(planes[i].nx, planes[i].ny, planes[i].nz, planes[i].d)) {
            return false;
        }
    }
    return true;
}

/// Per-portal data connecting two rooms.
/// Center position is in fixed-point world/GTE space (20.12).
/// halfW/halfH define the portal opening size.
/// Normal, right, and up define the portal's orientation in world space.
/// Corner vertices are computed as: center +/- right*halfW +/- up*halfH.
struct PortalData {
    uint16_t roomA;                          // 2 bytes
    uint16_t roomB;                          // 2 bytes
    int32_t centerX, centerY, centerZ;       // 12 bytes - portal center (20.12 fp)
    int16_t halfW;                           // 2 bytes - half-width in GTE units (4.12 fp)
    int16_t halfH;                           // 2 bytes - half-height in GTE units (4.12 fp)
    int16_t normalX, normalY, normalZ;       // 6 bytes - facing direction (4.12 fp unit vector)
    int16_t pad;                             // 2 bytes - alignment
    int16_t rightX, rightY, rightZ;          // 6 bytes - local right axis (4.12 fp unit vector)
    int16_t upX, upY, upZ;                   // 6 bytes - local up axis (4.12 fp unit vector)
};
static_assert(sizeof(PortalData) == 40, "PortalData must be 40 bytes");

}  // namespace psxsplash
