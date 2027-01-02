#include "navregion.hh"

#include "agentmath.hh"
#include "navmath.hh"

#include <psyqo/fixed-point.hh>
#include <psyqo/vector.hh>
#include <psyqo/xprintf.h>

/**
 * navregion.cpp - Convex Region Navigation System
 *
 * Key operations:
 *   - resolvePosition: O(1) typical (check current + neighbors via portals)
 *   - pointInRegion: O(n) per polygon vertices (convex cross test)
 *   - getFloorY: O(1) plane equation evaluation
 *   - findRegion: O(R) brute force, used only at init
 */

namespace psxsplash {

// ============================================================================
// Fixed-point helpers
// ============================================================================

static constexpr int FRAC_BITS = 12;

static inline int32_t fpmul(int32_t a, int32_t b) {
    return (int32_t)(((int64_t)a * b) >> FRAC_BITS);
}

// ============================================================================
// Initialization
// ============================================================================

const uint8_t* NavRegionSystem::initializeFromData(const uint8_t* data) {
    const auto* hdr = reinterpret_cast<const NavDataHeader*>(data);
    m_header = *hdr;
    data += sizeof(NavDataHeader);

    m_regions = reinterpret_cast<const NavRegion*>(data);
    data += m_header.regionCount * sizeof(NavRegion);
    m_hasPlatforms = false;
    for (uint16_t i = 0; i < m_header.regionCount; i++) m_hasPlatforms |= isRegionPlatform(i);

    m_portals = reinterpret_cast<const NavPortal*>(data);
    data += m_header.portalCount * sizeof(NavPortal);



    return data;
}

// ============================================================================
// Point-in-convex-polygon (XZ plane)
// ============================================================================

bool NavRegionSystem::pointInConvexPoly(int32_t px, int32_t pz,
                                         const int32_t* vertsX, const int32_t* vertsZ,
                                         int vertCount) {
    return navmath::pointInConvexPoly(px, pz, vertsX, vertsZ, vertCount);
}

// ============================================================================
// Closest point on segment (XZ only)
// ============================================================================

void NavRegionSystem::closestPointOnSegment(int32_t px, int32_t pz,
                                             int32_t ax, int32_t az,
                                             int32_t bx, int32_t bz,
                                             int32_t& outX, int32_t& outZ) {
    navmath::closestPointOnSegment(px, pz, ax, az, bx, bz, outX, outZ);
}

// ============================================================================
// Get floor Y at position (plane equation)
// ============================================================================

int32_t NavRegionSystem::getFloorY(int32_t x, int32_t z, uint16_t regionIndex) const {
    if (regionIndex >= m_header.regionCount) return 0;
    const auto& reg = m_regions[regionIndex];

    // Y = planeA * X + planeB * Z + planeD
    // (all in 20.12, products need 64-bit intermediate)
    const int32_t plane = fpmul(reg.planeA, x) + fpmul(reg.planeB, z) + reg.planeD;
#if PSXSPLASH_FEATURE_TERRAIN
    if ((reg.flags & NAV_FLAG_TERRAIN) && m_terrainCount) {
        // Where terrains overlap, the one the region's plane was fitted to.
        int32_t best = 0, bestGap = -1;
        for (int i = 0; i < m_terrainCount; i++) {
            const TerrainRecord& t = *m_terrains[i].rec;
            const psyqo::Vec3& at = m_objects[t.objectIndex]->position;
            int32_t y;
            if (!terrain::heightAt(m_terrains[i], x - at.x.value - t.originX, z - at.z.value - t.originZ, y)) continue;
            y += at.y.value;
            const int32_t gap = y < plane ? plane - y : y - plane;
            if (bestGap < 0 || gap < bestGap) best = y, bestGap = gap;
        }
        if (bestGap >= 0) return best;
    }
#endif
    return plane;
}

// ============================================================================
// Point in region test
// ============================================================================

bool NavRegionSystem::pointInRegion(int32_t x, int32_t z, uint16_t regionIndex) const {
    if (regionIndex >= m_header.regionCount) return false;
    const auto& reg = m_regions[regionIndex];
    return pointInConvexPoly(x, z, reg.vertsX, reg.vertsZ, reg.vertCount);
}

// ============================================================================
// Find region (brute force, for initialization)
// ============================================================================

uint16_t NavRegionSystem::findRegion(int32_t x, int32_t z) const {
    // Prefer the highest surface (smallest Y in Y-down space)
    uint16_t best = NAV_NO_REGION;
    int32_t bestY = 0x7FFFFFFF;
    for (uint16_t i = 0; i < m_header.regionCount; i++) {
        if (pointInRegion(x, z, i)) {
            int32_t fy = getFloorY(x, z, i);
            if (fy < bestY) {
                bestY = fy;
                best = i;
            }
        }
    }
    return best;
}

bool NavRegionSystem::keepsStorey(int32_t x, int32_t z, int32_t feet, uint16_t regionIndex, uint16_t below,
                                  int32_t playerHeight) const {
    if (regionIndex == below || regionIndex >= m_header.regionCount || below >= m_header.regionCount) return false;
    const int32_t floorY = getFloorY(x, z, regionIndex);
    if (getFloorY(x, z, below) - floorY <= playerHeight || feet - floorY > playerHeight) return false;
    if (isRegionPlatform(regionIndex)) return true;
    int32_t cx = x, cz = z;
    clampToRegionSelective(cx, cz, regionIndex);
    return cx != x || cz != z;
}

platformmath::Gap NavRegionSystem::crossGap(platformmath::Step& step) const {
    if (!m_hasPlatforms) return platformmath::Gap::None;
    return platformmath::cross(step, m_regions, m_header.regionCount, NAV_FLAG_PLATFORM,
                               [this](uint16_t i, int32_t x, int32_t z) { return getFloorY(x, z, i); });
}

uint16_t NavRegionSystem::findRegionClosest(int32_t x, int32_t y, int32_t z) const {
    // Prefer the closest surface to y, skipping regions the player is below
    
    uint16_t best = NAV_NO_REGION;
    int32_t shortestDistance = 0x7FFFFFFF;
    for (uint16_t i = 0; i < m_header.regionCount; i++) {
        if (pointInRegion(x, z, i)) {
            int32_t fy = getFloorY(x, z, i);

            // Player below the region so skip
            if(y - NAV_BELOW_SLACK > fy){
                continue;
            }
            int32_t distance = getYDistance(y,fy);
            if (distance < shortestDistance) {
                shortestDistance = distance;
                best = i;
            }
        }
    }
    if(best >= m_header.regionCount || shortestDistance > NAV_ATTACH_DISTANCE)
    {
        return NAV_NO_REGION;
    }
    return best;
}

uint16_t NavRegionSystem::regionOnFoot(int32_t x, int32_t z, int32_t feet, uint16_t home, uint16_t found,
                                       int32_t playerHeight) const {
    if (found == home || found >= m_header.regionCount || home >= m_header.regionCount) return found;
    if (!navmath::tooHighOnFoot(getFloorY(x, z, home), getFloorY(x, z, found), feet, playerHeight) ||
        navmath::nearByPortals(home, found, m_regions, m_header.regionCount, m_portals, m_header.portalCount))
        return found;
    return findRegionClosest(x, feet - playerHeight / 2 + NAV_BELOW_SLACK, z);
}

uint16_t NavRegionSystem::findFloorUnder(int32_t x, int32_t z, int32_t yTop, int32_t yBottom, int32_t maxDrop,
                                         int32_t& floorY) const {
    uint16_t best = NAV_NO_REGION;
    int32_t bestDist = 0x7FFFFFFF;
    for (uint16_t i = 0; i < m_header.regionCount; i++) {
        if (!pointInRegion(x, z, i)) continue;
        int32_t fy = getFloorY(x, z, i);
        if (fy < yTop || fy > yBottom + maxDrop) continue;
        int32_t d = fy - yBottom;
        if (d < 0) d = -d;
        if (d < bestDist) {
            bestDist = d;
            best = i;
            floorY = fy;
        }
    }
    return best;
}

// Squared XZ distance from p to the segment ab, in 64 bits: closestPointOnSegment
// works in 4.12 products, which lose a short edge entirely at small GTE scales.
static int64_t segmentDistSq(int32_t px, int32_t pz, int32_t ax, int32_t az, int32_t bx, int32_t bz) {
    int64_t abx = (int64_t)bx - ax, abz = (int64_t)bz - az;
    int64_t apx = (int64_t)px - ax, apz = (int64_t)pz - az;
    int64_t lenSq = abx * abx + abz * abz;
    int64_t dot = apx * abx + apz * abz;
    int64_t dx, dz;
    if (lenSq == 0 || dot <= 0) {
        dx = apx; dz = apz;
    } else if (dot >= lenSq) {
        dx = (int64_t)px - bx; dz = (int64_t)pz - bz;
    } else {
        // t = dot / lenSq in 4.12, in 32-bit division (the engine links no
        // 64-bit one): scale both down until dot << 12 fits.
        while (lenSq > (1 << 18)) {
            lenSq >>= 1;
            dot >>= 1;
        }
        int32_t t = ((int32_t)dot << 12) / (int32_t)lenSq;
        dx = apx - ((abx * t) >> 12);
        dz = apz - ((abz * t) >> 12);
    }
    return dx * dx + dz * dz;
}

int32_t NavRegionSystem::distanceToWalkoffEdge(int32_t x, int32_t z, uint16_t regionIndex) const {
    if (regionIndex >= m_header.regionCount) return 0x7FFFFFFF;
    const auto& reg = m_regions[regionIndex];
    int64_t best = -1;
    for (int i = 0; i < reg.vertCount; i++) {
        if (!(reg.walkoffEdgeMask & (1u << i))) continue;
        int next = (i + 1) % reg.vertCount;
        int64_t d = segmentDistSq(x, z, reg.vertsX[i], reg.vertsZ[i], reg.vertsX[next], reg.vertsZ[next]);
        if (best < 0 || d < best) best = d;
    }
    if (best < 0) return 0x7FFFFFFF;
    int64_t r = 0;
    // floor(sqrt(best)), at most 2^31.
    for (int64_t bit = (int64_t)1 << 62; bit; bit >>= 2) {
        if (best >= r + bit) {
            best -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
    }
    return r > 0x7FFFFFFF ? 0x7FFFFFFF : (int32_t)r;
}

uint16_t NavRegionSystem::findRegionNearest(int32_t x, int32_t y, int32_t z) const {
    uint16_t closest = findRegionClosest(x, y, z);
    if (closest != NAV_NO_REGION) return closest;

    // Fallback: actor is outside all region polygons (e.g. spawned at edge).
    // Return the nearest region by centroid XZ distance so agents can still path.
    uint16_t nearest = NAV_NO_REGION;
    int32_t nearestDist = 0x7FFFFFFF;
    for (uint16_t i = 0; i < m_header.regionCount; i++) {
        int32_t cx = 0, cy = 0, cz = 0;
        if (!getRegionCenter(i, cx, cy, cz)) continue;
        int32_t dx = cx - x; if (dx < 0) dx = -dx;
        int32_t dz = cz - z; if (dz < 0) dz = -dz;
        int32_t dist = dx > dz ? dx : dz;
        if (dist < nearestDist) {
            nearestDist = dist;
            nearest = i;
        }
    }
    return nearest;
}

bool NavRegionSystem::getRegionCenter(uint16_t regionIndex, int32_t& outX, int32_t& outY, int32_t& outZ) const {
    if (regionIndex >= m_header.regionCount || m_regions == nullptr) return false;

    const auto& reg = m_regions[regionIndex];
    if (reg.vertCount < 3) return false;

    int32_t sumX = 0;
    int32_t sumZ = 0;
    for (int i = 0; i < reg.vertCount; ++i) {
        sumX += reg.vertsX[i];
        sumZ += reg.vertsZ[i];
    }

    outX = sumX / reg.vertCount;
    outZ = sumZ / reg.vertCount;
    outY = getFloorY(outX, outZ, regionIndex);
    return true;
}

bool NavRegionSystem::isOffNavRegion(int32_t x, int32_t y, int32_t z) const {
    uint16_t bestRegion = findRegionClosest(x,y,z);
    if(bestRegion == NAV_NO_REGION)
    {
        return true;
    }

    return false;
}

// ============================================================================
// Clamp position to region boundary
// ============================================================================

void NavRegionSystem::clampToRegion(int32_t& x, int32_t& z, uint16_t regionIndex) const {
    navmath::clampNearby(x, z, regionIndex, false, m_regions, m_header.regionCount, m_portals, m_header.portalCount);
}

// ============================================================================
// Clamp position to non-walkoff boundary edges only
// ============================================================================

void NavRegionSystem::clampToRegionSelective(int32_t& x, int32_t& z, uint16_t regionIndex) const {
    navmath::clampNearby(x, z, regionIndex, true, m_regions, m_header.regionCount, m_portals, m_header.portalCount);
}

// ============================================================================
// Resolve position (main per-frame call)
// ============================================================================

int32_t NavRegionSystem::resolvePosition(int32_t& newX, int32_t& newY, int32_t& newZ,
                                          uint16_t& currentRegion) const {
    if (!isLoaded() || m_header.regionCount == 0) return 0;

    // If no valid region, find one
    if (currentRegion == NAV_NO_REGION || currentRegion >= m_header.regionCount) {
        currentRegion = findRegionClosest(newX, newY, newZ);
        if (currentRegion == NAV_NO_REGION) return 0;
    }

    // Check if still in current region
    if (pointInRegion(newX, newZ, currentRegion)) {
        int32_t fy = getFloorY(newX, newZ, currentRegion);

        // Prefer portal neighbor with a higher floor (smaller Y in Y-down space)
        const auto& reg = m_regions[currentRegion];
        for (int i = 0; i < reg.portalCount; i++) {
            uint16_t portalIdx = reg.portalStart + i;
            if (portalIdx >= m_header.portalCount) break;
            uint16_t neighbor = m_portals[portalIdx].neighborRegion;
            if (neighbor >= m_header.regionCount) continue;
            if (pointInRegion(newX, newZ, neighbor)) {
                int32_t nfy = getFloorY(newX, newZ, neighbor);
                if (nfy < fy) {  // Higher physical surface (Y-down: smaller = higher)
                    currentRegion = neighbor;
                    fy = nfy;
                }
            }
        }

        return fy;
    }



    // Check portal neighbors
    const auto& reg = m_regions[currentRegion];
    for (int i = 0; i < reg.portalCount; i++) {
        uint16_t portalIdx = reg.portalStart + i;
        if (portalIdx >= m_header.portalCount) break;

        const auto& portal = m_portals[portalIdx];
        uint16_t neighbor = portal.neighborRegion;

        if (neighbor < m_header.regionCount && pointInRegion(newX, newZ, neighbor)) {
            currentRegion = neighbor;
            return getFloorY(newX, newZ, neighbor);
        }
    }

    /*
    // Not in current region or any neighbor -- try broader search 
    // This handles jumping/falling to non-adjacent regions (e.g., landing on a platform) 
    { 
        uint16_t found = findRegionClosest(newX, newY, newZ); 
        if (found != NAV_NO_REGION) { 
            currentRegion = found; 
            return getFloorY(newX, newZ, found); 
        } 
    } 
    */
    //printf("Region is %d\n", currentRegion);
    // Off all regions -- clamp to current region boundary
    clampToRegion(newX, newZ, currentRegion);
    
    return getFloorY(newX, newZ, currentRegion);
}

// ============================================================================
// Pathfinding stub
// ============================================================================

bool NavRegionSystem::nextCorner(const NavPath& path, int& index, int32_t x, int32_t z, int32_t& outX,
                                 int32_t& outZ) const {
    const int32_t targetX = outX, targetZ = outZ;
    // Gate i is the portal from region i of the path to region i + 1.
    auto gate = [&](int i) {
        const NavRegion& from = m_regions[path.regions[i]];
        int32_t cx = 0, cz = 0;
        for (int v = 0; v < from.vertCount; v++) cx += from.vertsX[v], cz += from.vertsZ[v];
        cx /= from.vertCount, cz /= from.vertCount;
        for (int p = 0; p < from.portalCount; p++) {
            const NavPortal& portal = m_portals[from.portalStart + p];
            if (portal.neighborRegion != path.regions[i + 1]) continue;
            return agentmath::gateFrom(cx, cz, portal.ax, portal.az, portal.bx, portal.bz);
        }
        return agentmath::Gate{targetX, targetZ, targetX, targetZ};  // findPath only takes regions with one
    };
    const int gates = path.stepCount - 1;
    while (true) {
        outX = targetX, outZ = targetZ;
        const int at = agentmath::firstCorner(x, z, index > 0 ? index - 1 : 0, gates, gate, outX, outZ);
        if (at >= gates) return true;
        // On the corner already: the way goes on behind it.
        if (agentmath::xzDistance(outX - x, outZ - z) > 1) return false;
        index = at + 2;
    }
}

bool NavRegionSystem::findPath(uint16_t startRegion, uint16_t endRegion,
                                NavPath& path) const {
    path.stepCount = 0;
    if (!isLoaded() || m_regions == nullptr) return false;
    if (startRegion >= m_header.regionCount || endRegion >= m_header.regionCount) return false;

    if (startRegion == endRegion) {
        path.regions[0] = startRegion;
        path.stepCount = 1;
        return true;
    }

    if (m_header.regionCount > NAV_MAX_SEARCH_REGIONS) {
        return false;
    }

    static constexpr int32_t kInfiniteCost = 0x3FFFFFFF;

    uint8_t openSet[NAV_MAX_SEARCH_REGIONS] = {};
    uint8_t closedSet[NAV_MAX_SEARCH_REGIONS] = {};
    uint16_t cameFrom[NAV_MAX_SEARCH_REGIONS];
    int32_t gScore[NAV_MAX_SEARCH_REGIONS];
    int32_t fScore[NAV_MAX_SEARCH_REGIONS];

    for (uint16_t i = 0; i < m_header.regionCount; ++i) {
        cameFrom[i] = NAV_NO_REGION;
        gScore[i] = kInfiniteCost;
        fScore[i] = kInfiniteCost;
    }

    auto regionHeuristic = [this](uint16_t fromRegion, uint16_t toRegion) -> int32_t {
        int32_t fromX, fromY, fromZ;
        int32_t toX, toY, toZ;
        if (!getRegionCenter(fromRegion, fromX, fromY, fromZ)) return 0;
        if (!getRegionCenter(toRegion, toX, toY, toZ)) return 0;

        int32_t dx = fromX - toX;
        int32_t dz = fromZ - toZ;
        if (dx < 0) dx = -dx;
        if (dz < 0) dz = -dz;
        return dx + dz;
    };

    auto edgeCost = [this](uint16_t fromRegion, uint16_t toRegion) -> int32_t {
        int32_t fromX, fromY, fromZ;
        int32_t toX, toY, toZ;
        if (!getRegionCenter(fromRegion, fromX, fromY, fromZ)) return 1;
        if (!getRegionCenter(toRegion, toX, toY, toZ)) return 1;

        int32_t dx = fromX - toX;
        int32_t dz = fromZ - toZ;
        if (dx < 0) dx = -dx;
        if (dz < 0) dz = -dz;
        int32_t cost = dx + dz;
        return cost > 0 ? cost : 1;
    };

    openSet[startRegion] = 1;
    gScore[startRegion] = 0;
    fScore[startRegion] = regionHeuristic(startRegion, endRegion);

    while (true) {
        uint16_t current = NAV_NO_REGION;
        int32_t bestScore = kInfiniteCost;

        for (uint16_t i = 0; i < m_header.regionCount; ++i) {
            if (!openSet[i]) continue;
            if (fScore[i] < bestScore) {
                bestScore = fScore[i];
                current = i;
            }
        }

        if (current == NAV_NO_REGION) {
            return false;
        }

        if (current == endRegion) {
            uint16_t reversePath[NAV_MAX_PATH_STEPS];
            int count = 0;
            uint16_t walk = endRegion;
            while (walk != NAV_NO_REGION && count < NAV_MAX_PATH_STEPS) {
                reversePath[count++] = walk;
                if (walk == startRegion) break;
                walk = cameFrom[walk];
            }

            if (count == 0 || reversePath[count - 1] != startRegion) {
                path.stepCount = 0;
                return false;
            }

            path.stepCount = count;
            for (int i = 0; i < count; ++i) {
                path.regions[i] = reversePath[count - 1 - i];
            }
            return true;
        }

        openSet[current] = 0;
        closedSet[current] = 1;

        const auto& reg = m_regions[current];
        for (int i = 0; i < reg.portalCount; ++i) {
            uint16_t portalIdx = reg.portalStart + i;
            if (portalIdx >= m_header.portalCount) break;

            uint16_t neighbor = m_portals[portalIdx].neighborRegion;
            if (neighbor >= m_header.regionCount) continue;
            if (closedSet[neighbor]) continue;

            int32_t tentativeG = gScore[current] + edgeCost(current, neighbor);
            if (!openSet[neighbor] || tentativeG < gScore[neighbor]) {
                cameFrom[neighbor] = current;
                gScore[neighbor] = tentativeG;
                fScore[neighbor] = tentativeG + regionHeuristic(neighbor, endRegion);
                openSet[neighbor] = 1;
            }
        }
    }
}

// ============================================================================
// Get Y Distance (For region and player)
// ============================================================================

int32_t NavRegionSystem::getYDistance(int32_t firstY, int32_t secondY){
    int32_t result = firstY - secondY;
    return result < 0 ? -result : result;
}

// ============================================================================
// Region flag accessors
// ============================================================================

bool NavRegionSystem::isRegionPlatform(uint16_t regionIndex) const {
    if (regionIndex >= m_header.regionCount) return false;
    return (m_regions[regionIndex].flags & NAV_FLAG_PLATFORM) != 0;
}

uint8_t NavRegionSystem::getWalkoffEdgeMask(uint16_t regionIndex) const {
    if (regionIndex >= m_header.regionCount) return 0;
    return m_regions[regionIndex].walkoffEdgeMask;
}

}  // namespace psxsplash
