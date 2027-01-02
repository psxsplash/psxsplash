#include "../core/usedfeatures.hh"
#include "../math/gtemath.hh"
#include "../effects/particlesystem.hh"
#include "roommath.hh"
#include "../mesh/skinmesh.hh"
#include "internal.hh"

#if PSXSPLASH_FEATURE_BACKGROUNDS
#include "../sprites/backgroundsystem.hh"
#endif

#include <psyqo/kernel.hh>
#include <psyqo/primitives/triangles.hh>

// ============================================================================
// RenderWithRooms - Portal/room occlusion for interior scenes
// ============================================================================

struct ScreenRect { int16_t minX, minY, maxX, maxY; };

static inline bool intersectRect(const ScreenRect& a, const ScreenRect& b, ScreenRect& out) {
    out.minX = (a.minX > b.minX) ? a.minX : b.minX; out.minY = (a.minY > b.minY) ? a.minY : b.minY;
    out.maxX = (a.maxX < b.maxX) ? a.maxX : b.maxX; out.maxY = (a.maxY < b.maxY) ? a.maxY : b.maxY;
    return out.minX < out.maxX && out.minY < out.maxY;
}

// Safety margin added to portal screen rects (pixels).
// Prevents geometry from popping at portal edges due to fixed-point rounding.
static constexpr int16_t PORTAL_MARGIN = 16;

// Transform a world-space point to camera space using the view rotation matrix.
static inline void worldToCamera(int32_t wx, int32_t wy, int32_t wz,
    int32_t camX, int32_t camY, int32_t camZ,
    const psyqo::Matrix33& camRot,
    int32_t& outX, int32_t& outY, int32_t& outZ) {
    int32_t rx = wx - camX, ry = wy - camY, rz = wz - camZ;
    outX = (int32_t)(((int64_t)camRot.vs[0].x.value * rx + (int64_t)camRot.vs[0].y.value * ry +
                       (int64_t)camRot.vs[0].z.value * rz) >> 12);
    outY = (int32_t)(((int64_t)camRot.vs[1].x.value * rx + (int64_t)camRot.vs[1].y.value * ry +
                       (int64_t)camRot.vs[1].z.value * rz) >> 12);
    outZ = (int32_t)(((int64_t)camRot.vs[2].x.value * rx + (int64_t)camRot.vs[2].y.value * ry +
                       (int64_t)camRot.vs[2].z.value * rz) >> 12);
}

// Project a camera-space point to screen coordinates. Returns false if behind near plane.
static inline bool projectToScreen(int32_t vx, int32_t vy, int32_t vz,
    int32_t projH, int16_t& sx, int16_t& sy) {
    if (vz <= 0) return false;
    int32_t vzs = vz >> 4; if (vzs <= 0) vzs = 1;
    int32_t rawX = (vx >> 4) * projH / vzs + currentScreen().width / 2;
    int32_t rawY = (vy >> 4) * projH / vzs + currentScreen().height / 2;
    if (rawX < -2048) rawX = -2048; else if (rawX > 2048) rawX = 2048;
    if (rawY < -2048) rawY = -2048; else if (rawY > 2048) rawY = 2048;
    sx = (int16_t)rawX;
    sy = (int16_t)rawY;
    return true;
}

// Project a portal quad to a screen-space AABB.
// Computes the 4 corners, transforms to camera space, clips against the near plane,
// projects visible points to screen, and returns the bounding rect.
static bool projectPortalRect(const psxsplash::PortalData& portal,
    int32_t camX, int32_t camY, int32_t camZ, const psyqo::Matrix33& camRot,
    int32_t projH, ScreenRect& outRect) {

    // Compute portal corner offsets in world space.
    int32_t rwx = ((int32_t)portal.rightX * portal.halfW) >> 12;
    int32_t rwy = ((int32_t)portal.rightY * portal.halfW) >> 12;
    int32_t rwz = ((int32_t)portal.rightZ * portal.halfW) >> 12;
    int32_t uhx = ((int32_t)portal.upX * portal.halfH) >> 12;
    int32_t uhy = ((int32_t)portal.upY * portal.halfH) >> 12;
    int32_t uhz = ((int32_t)portal.upZ * portal.halfH) >> 12;

    int32_t cx = portal.centerX, cy = portal.centerY, cz = portal.centerZ;

    // Transform 4 corners to camera space
    struct CamVert { int32_t x, y, z; };
    CamVert cv[4];
    int32_t wCorners[4][3] = {
        {cx + rwx + uhx, cy + rwy + uhy, cz + rwz + uhz},
        {cx - rwx + uhx, cy - rwy + uhy, cz - rwz + uhz},
        {cx - rwx - uhx, cy - rwy - uhy, cz - rwz - uhz},
        {cx + rwx - uhx, cy + rwy - uhy, cz + rwz - uhz},
    };

    int behindCount = 0;
    for (int i = 0; i < 4; i++) {
        worldToCamera(wCorners[i][0], wCorners[i][1], wCorners[i][2],
                      camX, camY, camZ, camRot, cv[i].x, cv[i].y, cv[i].z);
        if (cv[i].z <= 0) behindCount++;
    }

    // Any corner behind camera -> conservative fullscreen rect (unless portal center is far behind).
    if (behindCount > 0) {
        int32_t vx, vy, vz;
        worldToCamera(cx, cy, cz, camX, camY, camZ, camRot, vx, vy, vz);
        int32_t portalExtent = portal.halfW > portal.halfH ? portal.halfW : portal.halfH;
        int32_t distLimit = (behindCount == 4) ? portalExtent * 2 : portalExtent * 4;
        if (vz < 0 && -vz > distLimit) return false;
        outRect = {-512, -512, 832, 752};
        return true;
    }

    // Clip against near plane (z=1) and project visible points.
    // For each edge where one vertex is in front and one behind,
    // compute the intersection point and include it in the screen rect.
    constexpr int32_t NEAR_Z = 1;
    int16_t sxMin = 32767, sxMax = -32768;
    int16_t syMin = 32767, syMax = -32768;
    int projCount = 0;

    for (int i = 0; i < 4; i++) {
        int j = (i + 1) % 4;

        // Project vertex i if in front
        if (cv[i].z > 0) {
            int16_t sx, sy;
            if (projectToScreen(cv[i].x, cv[i].y, cv[i].z, projH, sx, sy)) {
                if (sx < sxMin) sxMin = sx;
                if (sx > sxMax) sxMax = sx;
                if (sy < syMin) syMin = sy;
                if (sy > syMax) syMax = sy;
                projCount++;
            }
        }

        // If edge crosses the near plane, clip and project the intersection.
        // All 32-bit arithmetic (no __divdi3 on MIPS R3000).
        bool iFront = cv[i].z > 0;
        bool jFront = cv[j].z > 0;
        if (iFront != jFront) {
            int32_t dz = cv[j].z - cv[i].z;
            if (dz == 0) continue;
            int32_t dzs = dz >> 4;
            if (dzs == 0) dzs = (dz > 0) ? 1 : -1;  // prevent div-by-zero after shift
            // Compute t in 4.12 fixed-point. Shift num/den by 4 to keep * 4096 in 32 bits.
            int32_t t12 = (((NEAR_Z - cv[i].z) >> 4) * 4096) / dzs;
            // Apply t: clip = cv[i] + (cv[j] - cv[i]) * t12 / 4096
            // Shift dx by 4 so (dx>>4)*t12 fits int32, then >>8 to undo (4+8=12 total)
            int32_t clipX = cv[i].x + ((((cv[j].x - cv[i].x) >> 4) * t12) >> 8);
            int32_t clipY = cv[i].y + ((((cv[j].y - cv[i].y) >> 4) * t12) >> 8);
            int16_t sx, sy;
            if (projectToScreen(clipX, clipY, NEAR_Z, projH, sx, sy)) {
                if (sx < sxMin) sxMin = sx;
                if (sx > sxMax) sxMax = sx;
                if (sy < syMin) syMin = sy;
                if (sy > syMax) syMax = sy;
                projCount++;
            }
        }
    }

    if (projCount == 0) return false;

    outRect = {
        (int16_t)(sxMin - PORTAL_MARGIN), (int16_t)(syMin - PORTAL_MARGIN),
        (int16_t)(sxMax + PORTAL_MARGIN), (int16_t)(syMax + PORTAL_MARGIN)
    };
    return true;
}

// Test if a room's AABB is potentially visible to the camera frustum.
// Quick rejection test: if the room is entirely behind the camera, skip it.
static bool isRoomPotentiallyVisible(const psxsplash::RoomData& room,
    int32_t camX, int32_t camY, int32_t camZ, const psyqo::Matrix33& camRot) {
    // Transform the room's AABB center to camera space and check Z.
    // Use the p-vertex approach: find the corner most in the camera forward direction.
    int32_t fwdX = camRot.vs[2].x.value;
    int32_t fwdY = camRot.vs[2].y.value;
    int32_t fwdZ = camRot.vs[2].z.value;

    // p-vertex: corner of AABB closest to camera forward direction
    int32_t px = (fwdX >= 0) ? room.aabbMaxX : room.aabbMinX;
    int32_t py = (fwdY >= 0) ? room.aabbMaxY : room.aabbMinY;
    int32_t pz = (fwdZ >= 0) ? room.aabbMaxZ : room.aabbMinZ;

    // If p-vertex is behind camera, the entire AABB is behind
    int32_t rx = px - camX, ry = py - camY, rz = pz - camZ;
    int64_t dotFwd = ((int64_t)fwdX * rx + (int64_t)fwdY * ry + (int64_t)fwdZ * rz) >> 12;
    if (dotFwd < -4096) return false;  // Entirely behind with 1-unit margin

    return true;
}

// Project an axis-aligned bounding box to a screen-space bounding rectangle.
// Used to test whether a cell's geometry could contribute to the visible portal area.
// Returns false if the AABB is entirely behind the camera.
static bool projectAABBToScreen(
    int32_t bMinX, int32_t bMinY, int32_t bMinZ,
    int32_t bMaxX, int32_t bMaxY, int32_t bMaxZ,
    int32_t camX, int32_t camY, int32_t camZ,
    const psyqo::Matrix33& camRot, int32_t projH,
    ScreenRect& outRect) {

    int16_t sxMin = 32767, sxMax = -32768;
    int16_t syMin = 32767, syMax = -32768;
    int behindCount = 0;

    for (int i = 0; i < 8; i++) {
        int32_t wx = (i & 1) ? bMaxX : bMinX;
        int32_t wy = (i & 2) ? bMaxY : bMinY;
        int32_t wz = (i & 4) ? bMaxZ : bMinZ;
        int32_t vx, vy, vz;
        worldToCamera(wx, wy, wz, camX, camY, camZ, camRot, vx, vy, vz);
        if (vz <= 0) { behindCount++; continue; }
        int16_t sx, sy;
        if (projectToScreen(vx, vy, vz, projH, sx, sy)) {
            if (sx < sxMin) sxMin = sx;
            if (sx > sxMax) sxMax = sx;
            if (sy < syMin) syMin = sy;
            if (sy > syMax) syMax = sy;
        }
    }

    if (behindCount == 8) return false;  // Entirely behind camera
    if (behindCount > 0 || sxMin > sxMax) {
        // Partially behind or no projected points: report conservative fullscreen
        outRect = {-512, -512, 832, 752};
        return true;
    }
    outRect = {sxMin, syMin, sxMax, syMax};
    return true;
}

// Minimum visible portal dimension (pixels) before a room is rendered.
// Portals smaller than this on screen are skipped to avoid rendering
// entire rooms through tiny distant slivers or nearly-closed doors.
static constexpr int16_t MIN_PORTAL_SCREEN_DIM = 8;

#ifdef PSXSPLASH_ROOM_DEBUG
// One overlay line, clamped to the screen: a triangle with two corners on it.
static void drawDebugLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1, psyqo::Color color,
                          psxsplash::Renderer::OT& ot, psxsplash::Renderer::Balloc& balloc) {
    const int16_t maxX = currentScreen().width - 1, maxY = currentScreen().height - 1;
    if (x0 < 0) x0 = 0; if (x0 > maxX) x0 = maxX;
    if (y0 < 0) y0 = 0; if (y0 > maxY) y0 = maxY;
    if (x1 < 0) x1 = 0; if (x1 > maxX) x1 = maxX;
    if (y1 < 0) y1 = 0; if (y1 > maxY) y1 = maxY;

    auto& tri = balloc.allocateFragment<psyqo::Prim::GouraudTriangle>();
    tri.primitive.pointA.x = x0; tri.primitive.pointA.y = y0;
    tri.primitive.pointB.x = x1; tri.primitive.pointB.y = y1;
    tri.primitive.pointC.x = x1; tri.primitive.pointC.y = (int16_t)(y1 + 1);
    tri.primitive.setColorA(color);
    tri.primitive.setColorB(color);
    tri.primitive.setColorC(color);
    tri.primitive.setOpaque();
    ot.insert(tri, 0);
}
#endif

void psxsplash::Renderer::RenderWithRooms(eastl::vector<GameObject*>& objects,
    const RoomData* rooms, int roomCount, const PortalData* portals, int portalCount,
    const TriangleRef* roomTriRefs, const RoomCell* cells,
    const RoomPortalRef* roomPortalRefs, int cameraRoom, int32_t roomMargin) {
    psyqo::Kernel::assert(m_currentCamera != nullptr, "PSXSPLASH: Tried to render without an active camera");
    if (roomCount == 0 || rooms == nullptr) { Render(objects); return; }
    uint8_t parity = beginFrame();
    auto& ot = *m_ots[parity]; auto& balloc = *m_ballocs[parity];

    psyqo::Vec3 cameraPosition = computeCameraViewPos();
    int32_t fogFarSZ = m_fog.fogFarSZ;
    beginFade(fogFarSZ);
#if PSXSPLASH_FEATURE_SHINE
    beginShineFrame(ot, balloc);
#endif
    // Objects not drawn from the room tri-refs (moving, skinned) and shadow
    // casters are filtered by position against the hidden rooms, catch-all
    // excluded. nullptr (no room hidden) skips the test.
    m_hideRooms = m_anyHiddenRoom ? rooms : nullptr;
    m_hideRoomCount = roomCount - 1;
#if PSXSPLASH_FEATURE_SHADOWS
    if (features::used(Feature::Shadows)) prepareShadows(objects, cameraPosition, fogFarSZ);
#endif
    int32_t camX = m_currentCamera->GetPosition().x.raw();
    int32_t camY = m_currentCamera->GetPosition().y.raw();
    int32_t camZ = m_currentCamera->GetPosition().z.raw();
    int32_t projH = screenProjH();
    Frustum frustum; m_currentCamera->ExtractFrustum(frustum);
    int catchAllIdx = roomCount - 1;

    // If no camera room provided (or invalid), fall back to AABB containment.
    // Pick the smallest room whose AABB (with margin) contains the camera.
    if (cameraRoom < 0 || cameraRoom >= catchAllIdx)
        cameraRoom = roommath::roomContaining(rooms, catchAllIdx, camX, camY, camZ, roomMargin);

    m_lastCameraRoom = cameraRoom;

    uint32_t visited = 0;
    if (catchAllIdx < 32) visited = (1u << catchAllIdx);
    const auto& camRot = m_currentCamera->GetRotation();

    struct Entry { int room; int depth; ScreenRect clip; };
    Entry stack[64]; int top = 0;

    auto renderTriRefs = [&](uint16_t first, uint16_t count, RefObject& last) {
        const RefRange range = {first, count};
        onScratchpadStack([&] { drawRefs(objects, roomTriRefs, &range, 1, last, frustum, cameraPosition, fogFarSZ, ot, balloc); });
    };

    const ScreenMode& screen = currentScreen();
    ScreenRect full = {-512, -512, int16_t(screen.width + 512), int16_t(screen.height + 512)};

    // Render a room's geometry, optionally clipped to a portal screen rect.
    // clipRect is the accumulated portal clip rectangle for portal-reached rooms,
    // or the fullscreen rect for the camera room and catch-all.
    auto renderRoom = [&](int ri, const ScreenRect& clipRect) {
        if (m_anyHiddenRoom && m_roomStates[ri] == roommath::ROOM_HIDDEN) return;
        const RoomData& rm = rooms[ri];
        RefObject last;

        if (rm.cellCount > 0 && cells != nullptr) {
            // Only pay for cell-vs-screen projection when the clip rect is narrower
            // than fullscreen (i.e. room was reached through a portal chain).
            bool narrowClip = (clipRect.minX > -512 || clipRect.minY > -512 ||
                               clipRect.maxX < 832 || clipRect.maxY < 752);

            // Cell-based frustum culling: test each cell's AABB before processing its tris.
            for (int ci = 0; ci < rm.cellCount; ci++) {
                const RoomCell& cell = cells[rm.firstCell + ci];
                if (!frustum.testAABB(cell)) continue;

                // For portal-reached rooms, project cell AABB to screen and skip
                // cells that don't overlap the visible portal area.
                if (narrowClip) {
                    ScreenRect cellRect;
                    if (!projectAABBToScreen(cell.minX, cell.minY, cell.minZ,
                                            cell.maxX, cell.maxY, cell.maxZ,
                                            camX, camY, camZ, camRot, projH, cellRect)) continue;
                    ScreenRect clipped;
                    if (!intersectRect(clipRect, cellRect, clipped)) continue;
                }

                renderTriRefs(cell.firstTriRef, cell.triRefCount, last);
            }
        } else {
            // Fallback: render all tris in room (no cell data available)
            renderTriRefs(rm.firstTriRef, rm.triRefCount, last);
        }
    };

    // Always render catch-all room (geometry not assigned to any specific room)
    renderRoom(catchAllIdx, full);

    if (cameraRoom >= 0) {
        if (cameraRoom < 32) visited |= (1u << cameraRoom);
        stack[top++] = {cameraRoom, 0, full};
        while (top > 0) {
            Entry e = stack[--top];
            renderRoom(e.room, e.clip);
            if (e.depth >= 8) continue;  // Depth limit prevents infinite loops

            // Iterate portals connected to this room.
            // If per-room portal refs are available, use the indexed list (O(k) where k = neighbors).
            // Otherwise fall back to scanning all portals (O(N)).
            auto processPortal = [&](int p, int other) {
                if (other < 0 || other >= roomCount) return;
                if (other < 32 && (visited & (1u << other))) return;
                // A hidden room is not drawn, nor anything seen through it. A
                // forced room is drawn whole after the walk, not clipped to
                // this portal, and is no portal source (rooms seen only
                // through it are not drawn).
                if (m_roomStates && m_roomStates[other] != roommath::ROOM_NORMAL) return;

                // Backface cull: skip portals that face away from the camera.
                {
                    int32_t dx = camX - portals[p].centerX;
                    int32_t dy = camY - portals[p].centerY;
                    int32_t dz = camZ - portals[p].centerZ;
                    int64_t dot = (int64_t)dx * portals[p].normalX +
                                  (int64_t)dy * portals[p].normalY +
                                  (int64_t)dz * portals[p].normalZ;
                    const int64_t BACKFACE_THRESHOLD = (int64_t)1024 * 4096;
                    if (portals[p].roomA == e.room) {
                        if (dot > BACKFACE_THRESHOLD) return;
                    } else {
                        if (dot < -BACKFACE_THRESHOLD) return;
                    }
                }

                // Frustum-cull the destination room's AABB.
                if (!isRoomPotentiallyVisible(rooms[other], camX, camY, camZ, camRot)) {
                    return;
                }

                // Project actual portal quad corners to screen.
                ScreenRect pr;
                if (!projectPortalRect(portals[p], camX, camY, camZ, camRot, projH, pr)) {
                    return;
                }
                ScreenRect isect;
                if (!intersectRect(e.clip, pr, isect)) {
                    return;
                }
                // Skip portals whose visible screen area is too small to matter.
                // Prevents rendering entire rooms through tiny distant slivers.
                if ((isect.maxX - isect.minX) < MIN_PORTAL_SCREEN_DIM ||
                    (isect.maxY - isect.minY) < MIN_PORTAL_SCREEN_DIM) return;

                // Project the destination room's AABB to screen and intersect with
                // the portal clip rect. This catches rooms whose geometry footprint
                // doesn't actually overlap the portal opening (e.g. a room off to
                // the side viewed through an oblique portal whose screen AABB is
                // misleadingly wide). Also tightens the clip rect for child portal
                // tests and cell culling.
                {
                    ScreenRect roomRect;
                    if (projectAABBToScreen(rooms[other].aabbMinX, rooms[other].aabbMinY,
                                            rooms[other].aabbMinZ, rooms[other].aabbMaxX,
                                            rooms[other].aabbMaxY, rooms[other].aabbMaxZ,
                                            camX, camY, camZ, camRot, projH, roomRect)) {
                        ScreenRect tighter;
                        if (!intersectRect(isect, roomRect, tighter)) return;
                        isect = tighter;
                        // Re-check minimum size after tightening
                        if ((isect.maxX - isect.minX) < MIN_PORTAL_SCREEN_DIM ||
                            (isect.maxY - isect.minY) < MIN_PORTAL_SCREEN_DIM) return;
                    }
                }

                if (other < 32) visited |= (1u << other);
                if (top < 64) stack[top++] = {other, e.depth + 1, isect};
            };

            if (roomPortalRefs && rooms[e.room].portalRefCount > 0) {
                // Per-room indexed portal list: only iterate portals touching this room.
                for (int pr = 0; pr < rooms[e.room].portalRefCount; pr++) {
                    const auto& ref = roomPortalRefs[rooms[e.room].firstPortalRef + pr];
                    processPortal(ref.portalIndex, ref.otherRoom);
                }
            } else {
                // Fallback: scan all portals to find ones connected to this room.
                for (int p = 0; p < portalCount; p++) {
                    int other = -1;
                    if (portals[p].roomA == e.room) other = portals[p].roomB;
                    else if (portals[p].roomB == e.room) other = portals[p].roomA;
                    else continue;
                    processPortal(p, other);
                }
            }
        }

        // Forced rooms (Room.SetVisible(room, true, true)) the walk did not
        // reach: portals never lead into one, so only the camera room is.
        if (m_anyForcedRoom) {
            for (int r = 0; r < catchAllIdx; r++) {
                if (r == cameraRoom || m_roomStates[r] != roommath::ROOM_FORCED) continue;
                if (!isRoomPotentiallyVisible(rooms[r], camX, camY, camZ, camRot)) continue;
                if (r < 32) visited |= (1u << r);
                renderRoom(r, full);
            }
        }
    } else {
        // Camera room unknown - render ALL rooms as safety fallback.
        // This guarantees no geometry disappears, at the cost of no culling.
        for (int r = 0; r < catchAllIdx; r++) {
            if (r < 32) visited |= (1u << r);
            renderRoom(r, full);
        }
    }

#ifdef PSXSPLASH_ROOM_DEBUG
    // ================================================================
    // Debug overlay: render ALL room triangles as flat-color wireframe
    // on top of the scene. Each room gets a unique color. Brightness
    // modulates with distance so you can see depth. Triangles from
    // rooms that were NOT visited by the portal DFS are drawn dimmer.
    // Portal outlines and room AABB boxes are drawn as well.
    // ================================================================
    {
        static const psyqo::Color roomColors[] = {
            {.r = 255, .g = 50,  .b = 50},   // R0: red
            {.r = 50,  .g = 255, .b = 50},   // R1: green
            {.r = 50,  .g = 50,  .b = 255},  // R2: blue
            {.r = 255, .g = 255, .b = 50},   // R3: yellow
            {.r = 255, .g = 50,  .b = 255},  // R4: magenta
            {.r = 50,  .g = 255, .b = 255},  // R5: cyan
            {.r = 255, .g = 128, .b = 50},   // R6: orange
            {.r = 128, .g = 128, .b = 255},  // R7: lavender
        };
        constexpr int NUM_COLORS = sizeof(roomColors) / sizeof(roomColors[0]);

        // Room status bars at top of screen
        for (int r = 0; r < roomCount && r < 8; r++) {
            bool rendered = (visited & (1u << r)) != 0;
            bool isCamRoom = (r == cameraRoom);
            auto& tile = balloc.allocateFragment<psyqo::Prim::FastFill>();
            int16_t x = r * 18 + 2;
            tile.primitive.setColor(rendered ?
                roomColors[r % NUM_COLORS] : psyqo::Color{.r = 40, .g = 40, .b = 40});
            tile.primitive.rect = psyqo::Rect{
                .a = {.x = x, .y = (int16_t)2},
                .b = {.w = 14, .h = (int16_t)(isCamRoom ? 12 : 6)}
            };
            ot.insert(tile, 0);
        }

        // Render ALL room triangles as flat-colored tris on top.
        // Render triangles from visited rooms only, in per-room color.
        for (int ri = 0; ri < roomCount; ri++) {
            const RoomData& rm = rooms[ri];
            bool wasVisited = (ri < 32) ? ((visited & (1u << ri)) != 0) : false;
            bool isCatchAll = (ri == catchAllIdx);
            // Only draw rooms that were actually rendered (visited by portal DFS or catch-all)
            if (!wasVisited && !isCatchAll) continue;
            psyqo::Color baseColor = isCatchAll
                ? psyqo::Color{.r = 128, .g = 128, .b = 128}  // catch-all: gray
                : roomColors[ri % NUM_COLORS];

            for (int ti = 0; ti < rm.triRefCount; ti++) {
                const TriangleRef& ref = roomTriRefs[rm.firstTriRef + ti];
                if (ref.objectIndex >= objects.size()) continue;
                GameObject* obj = objects[ref.objectIndex];
                if (ref.triangleIndex >= obj->polyCount) continue;

                CompactReader scratch;
                const Tri& tri = obj->triangle(ref.triangleIndex, scratch);
                setupObjectTransform(obj, cameraPosition);

                // GTE transform
                writeSafe<PseudoRegister::V0>(tri.v0);
                writeSafe<PseudoRegister::V1>(tri.v1);
                writeSafe<PseudoRegister::V2>(tri.v2);
                Kernels::rtpt();

                uint32_t u0, u1, u2;
                read<Register::SZ1>(&u0);
                read<Register::SZ2>(&u1);
                read<Register::SZ3>(&u2);
                int32_t sz0 = (int32_t)u0, sz1 = (int32_t)u1, sz2 = (int32_t)u2;
                if (sz0 < 1 && sz1 < 1 && sz2 < 1) continue;
                int32_t zMax = eastl::max(eastl::max(sz0, sz1), sz2);
                if (zMax < 0 || zMax >= (int32_t)m_otSize) continue;

                psyqo::Vertex projected[3];
                read<Register::SXY0>(&projected[0].packed);
                read<Register::SXY1>(&projected[1].packed);
                read<Register::SXY2>(&projected[2].packed);
                if (isCompletelyOutside(projected[0], projected[1], projected[2])) continue;
                clampForRasterizer(projected[0]);
                clampForRasterizer(projected[1]);
                clampForRasterizer(projected[2]);

                // Depth-modulate brightness: near = full color, far = dimmer.
                // Also dim triangles from rooms that were NOT visited (culled).
                int32_t avgSZ = (sz0 + sz1 + sz2) / 3;
                int32_t bright = 4096 - (avgSZ * 4096 / (int32_t)m_otSize);
                if (bright < 512) bright = 512;
                if (bright > 4096) bright = 4096;

                psyqo::Color c = {
                    .r = (uint8_t)((baseColor.r * bright) >> 12),
                    .g = (uint8_t)((baseColor.g * bright) >> 12),
                    .b = (uint8_t)((baseColor.b * bright) >> 12),
                };

                auto& p = balloc.allocateFragment<psyqo::Prim::GouraudTriangle>();
                p.primitive.pointA = projected[0];
                p.primitive.pointB = projected[1];
                p.primitive.pointC = projected[2];
                p.primitive.setColorA(c);
                p.primitive.setColorB(c);
                p.primitive.setColorC(c);
                p.primitive.setSemiTrans();
                ot.insert(p, 0);
            }
        }

        // Portal outlines: project portal quad and draw edges as thin lines.
        for (int p = 0; p < portalCount; p++) {
            const PortalData& portal = portals[p];

            int32_t rwx = ((int32_t)portal.rightX * portal.halfW) >> 12;
            int32_t rwy = ((int32_t)portal.rightY * portal.halfW) >> 12;
            int32_t rwz = ((int32_t)portal.rightZ * portal.halfW) >> 12;
            int32_t uhx = ((int32_t)portal.upX * portal.halfH) >> 12;
            int32_t uhy = ((int32_t)portal.upY * portal.halfH) >> 12;
            int32_t uhz = ((int32_t)portal.upZ * portal.halfH) >> 12;

            int32_t cx = portal.centerX, cy = portal.centerY, cz = portal.centerZ;
            struct { int32_t wx, wy, wz; } corners[4] = {
                {cx + rwx + uhx, cy + rwy + uhy, cz + rwz + uhz},
                {cx - rwx + uhx, cy - rwy + uhy, cz - rwz + uhz},
                {cx - rwx - uhx, cy - rwy - uhy, cz - rwz - uhz},
                {cx + rwx - uhx, cy + rwy - uhy, cz + rwz - uhz},
            };

            int16_t sx[4], sy[4];
            bool vis[4];
            int visCount = 0;
            for (int i = 0; i < 4; i++) {
                int32_t vx, vy, vz;
                worldToCamera(corners[i].wx, corners[i].wy, corners[i].wz,
                              camX, camY, camZ, camRot, vx, vy, vz);
                vis[i] = projectToScreen(vx, vy, vz, projH, sx[i], sy[i]);
                if (vis[i]) visCount++;
            }
            if (visCount < 2) continue;

            bool portalActive = (visited & (1u << portal.roomA)) || (visited & (1u << portal.roomB));
            psyqo::Color lineColor = portalActive ?
                psyqo::Color{.r = 255, .g = 255, .b = 255} :
                psyqo::Color{.r = 100, .g = 80, .b = 0};

            for (int i = 0; i < 4; i++) {
                int j = (i + 1) % 4;
                if (!vis[i] || !vis[j]) continue;
                drawDebugLine(sx[i], sy[i], sx[j], sy[j], lineColor, ot, balloc);
            }
        }

        // Room AABB outlines
        for (int r = 0; r < roomCount - 1 && r < 8; r++) {
            bool rendered = (visited & (1u << r)) != 0;
            psyqo::Color boxColor = rendered ?
                roomColors[r % NUM_COLORS] : psyqo::Color{.r = 60, .g = 60, .b = 60};

            const RoomData& rm = rooms[r];
            int32_t bmin[3] = {rm.aabbMinX, rm.aabbMinY, rm.aabbMinZ};
            int32_t bmax[3] = {rm.aabbMaxX, rm.aabbMaxY, rm.aabbMaxZ};

            int16_t csx[8], csy[8];
            bool cvis[8];
            int cvisCount = 0;
            for (int i = 0; i < 8; i++) {
                int32_t wx = (i & 1) ? bmax[0] : bmin[0];
                int32_t wy = (i & 2) ? bmax[1] : bmin[1];
                int32_t wz = (i & 4) ? bmax[2] : bmin[2];
                int32_t vx, vy, vz;
                worldToCamera(wx, wy, wz, camX, camY, camZ, camRot, vx, vy, vz);
                cvis[i] = projectToScreen(vx, vy, vz, projH, csx[i], csy[i]);
                if (cvis[i]) cvisCount++;
            }
            if (cvisCount < 2) continue;

            static const int edges[12][2] = {
                {0,1},{2,3},{4,5},{6,7},
                {0,2},{1,3},{4,6},{5,7},
                {0,4},{1,5},{2,6},{3,7},
            };
            for (int e = 0; e < 12; e++) {
                int a = edges[e][0], b = edges[e][1];
                if (!cvis[a] || !cvis[b]) continue;
                drawDebugLine(csx[a], csy[a], csx[b], csy[b], boxColor, ot, balloc);
            }
        }
    }
#endif

    // Render dynamically-moved objects that bypass room/portal culling
    renderMovedObjects(objects, frustum, cameraPosition, fogFarSZ, ot, balloc);
#if PSXSPLASH_FEATURE_TERRAIN
    if (m_terrainCount) renderTerrains(objects, frustum, fogFarSZ, ot, balloc);
#endif

#if PSXSPLASH_FEATURE_SKIN
    if (features::used(Feature::Skin)) renderSkinnedObjects(objects, cameraPosition, fogFarSZ, ot, balloc, &frustum);
#endif
#if PSXSPLASH_FEATURE_SHADOWS
    if (features::used(Feature::Shadows)) renderShadows(ot, balloc);
#endif
    m_hideRooms = nullptr;  // only the room render filters by room
#if PSXSPLASH_FEATURE_PARTICLES
    if (m_particleSystem)
        m_particleSystem->renderOT(m_currentCamera->GetRotation(), cameraPosition, screenProjH(),
                                   m_nearSZ, (int32_t)m_otSize, fogFarSZ, ot, balloc);
#endif

    // After the world: in a shared bucket the last insert draws first, so a
    // triangle at a layer's own depth stays in front of it.
#if PSXSPLASH_FEATURE_BACKGROUNDS
    if (m_backgroundSystem) m_backgroundSystem->renderOT(ot, balloc, m_otSize);
#endif
    endFrame(parity);
}
