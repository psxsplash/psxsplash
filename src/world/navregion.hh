#pragma once

/**
 * navregion.hh - Convex Region Navigation System
 *
 * Architecture:
 *   - Walkable surface decomposed into convex polygonal regions (XZ plane).
 *   - Adjacent regions share portal edges.
 *   - Player has a single current region index.
 *   - Movement: point-in-polygon test, portal crossing, neighbor update.
 *   - Floor Y: project XZ onto region's floor plane, or the terrain under it.
 */

#include <stdint.h>
#include <psyqo/fixed-point.hh>
#include <psyqo/vector.hh>

#include "../features.hh"
#include "../core/gameobject.hh"
#include "../mesh/terrain.hh"
#include "movingplatform.hh"
#include "platformmath.hh"

namespace psxsplash {

// ============================================================================
// Constants
// ============================================================================
static constexpr int NAV_MAX_VERTS_PER_REGION = 8;   // Max polygon verts
static constexpr int NAV_MAX_NEIGHBORS = 8;           // Max portal edges per region
static constexpr int NAV_MAX_PATH_STEPS = 32;         // Max A* path length
static constexpr int NAV_MAX_SEARCH_REGIONS = 256;    // Max regions searched by runtime pathfinding
static constexpr uint16_t NAV_NO_REGION = 0xFFFF;     // Sentinel: no region
static constexpr int32_t NAV_ATTACH_DISTANCE = 512;
static constexpr int32_t NAV_BELOW_SLACK = 32;        // findRegionClosest takes a floor this far above the point
static constexpr uint8_t NAV_FLAG_PLATFORM = 0x01;
static constexpr uint8_t NAV_FLAG_TERRAIN = 0x02;     // the floor is the heightmap terrain, not the plane
// ============================================================================
// Surface type for navigation regions
// ============================================================================
enum NavSurfaceType : uint8_t {
    NAV_SURFACE_FLAT    = 0,
    NAV_SURFACE_RAMP    = 1,
    NAV_SURFACE_STAIRS  = 2,
};

// ============================================================================
// Portal edge: shared edge between two adjacent regions
// ============================================================================
struct NavPortal {
    int32_t  ax, az;            // Portal edge start (20.12 XZ)
    int32_t  bx, bz;            // Portal edge end (20.12 XZ)
    uint16_t neighborRegion;    // Index of the region on the other side
    int16_t  heightDelta;       // Vertical step in 4.12 (stairs, ledges)
};
static_assert(sizeof(NavPortal) == 20, "NavPortal must be 20 bytes");

// ============================================================================
// Nav Region: convex polygon on the XZ plane with floor info
// ============================================================================
struct NavRegion {
    // Convex polygon vertices (XZ, 20.12 fixed-point)
    // Stored in CCW winding order
    int32_t vertsX[NAV_MAX_VERTS_PER_REGION];  // 32 bytes
    int32_t vertsZ[NAV_MAX_VERTS_PER_REGION];  // 32 bytes

    // Floor plane: Y = planeA * X + planeB * Z + planeD (all 20.12)
    // For flat floors: planeA = planeB = 0, planeD = floorY
    int32_t planeA, planeB, planeD;             // 12 bytes

    // Portal neighbors
    uint16_t portalStart;   // Index into portal array    2 bytes
    uint8_t  portalCount;   // Number of portals          1 byte
    uint8_t  vertCount;     // Number of polygon verts    1 byte

    // Metadata
    NavSurfaceType surfaceType;  // 1 byte
    uint8_t  roomIndex;          // Interior room (0xFF = exterior)  1 byte
    uint8_t  flags;              // bit 0 = platform (unwalled, walkoff all boundary edges), bit 1 = terrain  1 byte
    uint8_t  walkoffEdgeMask;    // bit i = edge i to (i+1)%vertCount allows walkoff  1 byte
    // Total: 32 + 32 + 12 + 4 + 4 = 84 bytes
};
static_assert(sizeof(NavRegion) == 84, "NavRegion must be 84 bytes");

// ============================================================================
// Nav data header
// ============================================================================
struct NavDataHeader {
    uint16_t regionCount;
    uint16_t portalCount;
    uint16_t startRegion;   // Region the player spawns in
    uint16_t pad;
};
static_assert(sizeof(NavDataHeader) == 8, "NavDataHeader must be 8 bytes");

// ============================================================================
// Path result for A* (used by NPC pathfinding)
// ============================================================================
struct NavPath {
    uint16_t regions[NAV_MAX_PATH_STEPS];
    int stepCount;
};

// ============================================================================
// NavRegionSystem: manages navigation at runtime
// ============================================================================
class NavRegionSystem {
public:
    NavRegionSystem() = default;

    /// Initialize from splashpack data. Returns pointer past the data.
    const uint8_t* initializeFromData(const uint8_t* data);

    /// Is nav data loaded? Always false without the nav feature, which turns
    /// every nav path in the engine into dead code.
    bool isLoaded() const { return PSXSPLASH_FEATURE_NAV && m_regions != nullptr; }

    /// The scene's terrains and its objects, for the regions on a terrain.
    void setTerrains(const Terrain* terrains, int count, const GameObject* const* objects) {
        m_terrains = terrains;
        m_terrainCount = count;
        m_objects = objects;
    }

    void relocate(intptr_t delta) {
        if (m_regions) m_regions = reinterpret_cast<const NavRegion*>(reinterpret_cast<intptr_t>(m_regions) + delta);
        if (m_portals) m_portals = reinterpret_cast<const NavPortal*>(reinterpret_cast<intptr_t>(m_portals) + delta);
    }

    /// Get the number of regions
    uint16_t getRegionCount() const { return m_header.regionCount; }

    /// Get the start region
    uint16_t getStartRegion() const { return m_header.startRegion; }

    /// Get the room index for a given nav region (0xFF = exterior/unknown)
    uint8_t getRoomIndex(uint16_t regionIndex) const {
        if (m_regions == nullptr || regionIndex >= m_header.regionCount) return 0xFF;
        return m_regions[regionIndex].roomIndex;
    }

    // ========================================================================
    // Player movement - called every frame
    // ========================================================================

    /// Given a new XZ position and the player's current region,
    /// determine the correct region and return the floor Y.
    /// Updates currentRegion in-place.
    /// newX/newZ are clamped to stay within the region boundary.
    /// Returns the Y position for the player's feet.
    int32_t resolvePosition(int32_t& newX, int32_t& newY, int32_t& newZ,
                            uint16_t& currentRegion) const;

    /// Test if a point (XZ) is inside a specific region.
    bool pointInRegion(int32_t x, int32_t z, uint16_t regionIndex) const;

    /// Compute floor Y at a given XZ within a region: the terrain in a region
    /// flagged NAV_FLAG_TERRAIN, else the floor plane.
    int32_t getFloorY(int32_t x, int32_t z, uint16_t regionIndex) const;

    /// Find which region contains a point (brute-force, for initialization).
    uint16_t findRegion(int32_t x, int32_t z) const;

    /// Find which region contains a point (brute-force, for initialization).
    uint16_t findRegionClosest(int32_t x, int32_t y, int32_t z) const;

    /// The region a player on the ground is over: `found`, which is findRegionClosest's
    /// for its eyes, unless that is a floor it cannot get to on foot from `home`, as
    /// the top of a shelf it walks into. Then the closest one that is no more than
    /// half its height above its feet, or NAV_NO_REGION. feet: before this frame's
    /// fall, which tells standing from falling.
    uint16_t regionOnFoot(int32_t x, int32_t z, int32_t feet, uint16_t home, uint16_t found, int32_t playerHeight) const;

    /// findRegionClosest, falling back to the region whose centroid is nearest in
    /// XZ when the point is on no region. Never NAV_NO_REGION while any region
    /// exists, so it is for agent pathing only: the player's movement relies on
    /// findRegionClosest returning NAV_NO_REGION to walk off an edge.
    uint16_t findRegionNearest(int32_t x, int32_t y, int32_t z) const;

    /// The floor under an object spanning yTop..yBottom (Y down, so yTop <
    /// yBottom): of the regions containing XZ whose floor at XZ is no higher
    /// than yTop and no more than maxDrop below yBottom, the one whose floor is
    /// nearest yBottom. Its floor Y goes in floorY. NAV_NO_REGION when none.
    /// Unlike findRegionClosest this reaches far below the point, for shadows
    /// of objects in the air.
    uint16_t findFloorUnder(int32_t x, int32_t z, int32_t yTop, int32_t yBottom, int32_t maxDrop,
                            int32_t& floorY) const;

    /// XZ distance from a point to the nearest walk-off edge of a region
    /// (walkoffEdgeMask: a platform's or walk-off zone's boundary, where the
    /// floor really ends; other boundary edges sit a player radius inside a
    /// wall or a drop). 0x7FFFFFFF when the region has none.
    int32_t distanceToWalkoffEdge(int32_t x, int32_t z, uint16_t regionIndex) const;

    /// Compute a simple centroid/floor point for a region.
    bool getRegionCenter(uint16_t regionIndex, int32_t& outX, int32_t& outY, int32_t& outZ) const;

    /// Is the player off the nav region?
    bool isOffNavRegion(int32_t x, int32_t y, int32_t z) const;

    /// Clamp an XZ position off the region to the nearest boundary point of
    /// the region or of a region a few portals away (navmath::clampNearby).
    void clampToRegion(int32_t& x, int32_t& z, uint16_t regionIndex) const;

    /// Clamp to non-walkoff boundary edges only. Walkoff edges are skipped,
    /// allowing the player to leave the region through those edges.
    void clampToRegionSelective(int32_t& x, int32_t& z, uint16_t regionIndex) const;

    /// True if a player at (x, z), just past `regionIndex`'s outline, stays on
    /// its storey: `below` is more than playerHeight lower and the edge there is
    /// no walk-off. Two regions one over the other are at least that far apart.
    /// Not if its feet are that far below already: then it is not on this one.
    bool keepsStorey(int32_t x, int32_t z, int32_t feet, uint16_t regionIndex, uint16_t below, int32_t playerHeight) const;

    /// platformmath::cross on this scene's regions. None in a scene without
    /// platforms.
    platformmath::Gap crossGap(platformmath::Step& step) const;

    /// True if the region has the platform flag set.
    bool isRegionPlatform(uint16_t regionIndex) const;

    /// Moves `count` regions from `first` on, with the portals between them
    /// (movingplatform.hh). They lie in the splashpack, which is in RAM.
    void shiftRegions(uint16_t first, uint16_t count, int32_t fromX, int32_t fromZ, int32_t dx, int32_t dy, int32_t dz) {
        platformmath::shift(const_cast<NavRegion*>(m_regions) + first, count, const_cast<NavPortal*>(m_portals), fromX,
                            fromZ, dx, dy, dz);
    }

    /// True if one of `count` regions from `first` on is no farther than
    /// `radius` from (x, z), by their bounding boxes.
    bool nearRegions(uint16_t first, uint16_t count, int32_t x, int32_t z, int32_t radius) const {
        for (int i = first; i < first + count; i++)
            if (navmath::boxDistanceSq(x, z, m_regions[i]) <= (int64_t)radius * radius) return true;
        return false;
    }

    /// Return the walkoff edge bitmask for a region.
    uint8_t getWalkoffEdgeMask(uint16_t regionIndex) const;

    /// Where to walk from (x, z) on `path` toward the target, which (outX, outZ) is on entry: the next corner
    /// of the shortest way through the path's portals. `index` is the next region to enter, and moves on past
    /// the regions that are behind. True when the target itself is next.
    bool nextCorner(const NavPath& path, int& index, int32_t x, int32_t z, int32_t& outX, int32_t& outZ) const;

    bool findPath(uint16_t startRegion, uint16_t endRegion,
                  NavPath& path) const;

    private:
    NavDataHeader m_header = {};
    const NavRegion* m_regions = nullptr;
    const NavPortal* m_portals = nullptr;
    const Terrain* m_terrains = nullptr;
    int m_terrainCount = 0;
    const GameObject* const* m_objects = nullptr;
    bool m_hasPlatforms = false;

    /// Point-in-convex-polygon test (XZ plane).
    /// Uses cross-product sign consistency (all edges same winding).
    static bool pointInConvexPoly(int32_t px, int32_t pz,
                                  const int32_t* vertsX, const int32_t* vertsZ,
                                  int vertCount);

    /// Closest point on a line segment to a point (XZ only)
    static void closestPointOnSegment(int32_t px, int32_t pz,
                                      int32_t ax, int32_t az,
                                      int32_t bx, int32_t bz,
                                      int32_t& outX, int32_t& outZ);

    static int32_t getYDistance(int32_t firstY, int32_t secondY);

};

}  // namespace psxsplash
