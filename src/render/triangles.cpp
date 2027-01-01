#include "emittriangle.hh"

namespace {

// Whether an edge between screen points (ax, ay) and (bx, by) at depths az
// and bz (> 0) warps by more than q quarter pixels: the texel of
// the 3D midpoint lands L*|bz - az| / (2*(az + bz)) pixels from the screen
// midpoint. L is approximated by max + min/2 of |dx| and |dy|, within 12% of
// the length (never under it). Symmetric in a and b. Unsigned products: the
// ends lie on the safe box, so L < 1300, and |dz| < 2^16: 2*L*|dz| < 2^28.
// Only edges with an end nearer than zs.
__attribute__((always_inline)) inline unsigned warpEdge(int32_t ax, int32_t ay, int32_t az, int32_t bx, int32_t by,
                                                       int32_t bz, int32_t q, int32_t zs) {
    uint32_t dx = (uint32_t)(ax > bx ? ax - bx : bx - ax);
    uint32_t dy = (uint32_t)(ay > by ? ay - by : by - ay);
    uint32_t dz = (uint32_t)(az > bz ? az - bz : bz - az);
    uint32_t l = dx > dy ? dx + (dy >> 1) : dy + (dx >> 1);
    return (az < zs || bz < zs) && 2 * l * dz > (uint32_t)(q * (az + bz)) ? 1u : 0u;
}

inline int32_t clampTo(int32_t v, int32_t m) { return v < -m ? -m : v > m ? m : v; }

}  // namespace

TRIANGLE_PATH void psxsplash::Renderer::drawObject(GameObject* obj, int32_t fogFarSZ, OT& ot, Balloc& balloc) {
    const uint32_t count = obj->polyCount;
    const psyqo::PrimPieces::UVCoords uvOffset = obj->uvOffset;
    if (!obj->isCompact()) {
        for (Tri *tri = obj->polygons, *end = tri + count; tri != end; tri++)
            processTriangle(*tri, fogFarSZ, ot, balloc, uvOffset);
        return;
    }
    CompactReader reader;
    reader.open(obj->compactMesh);
    const bool tagOn = m_tagOn;
    for (uint32_t i = 0; i < count; i++) drawCompact(reader, i, fogFarSZ, ot, balloc, uvOffset, tagOn);
}

TRIANGLE_PATH void psxsplash::Renderer::drawRefs(eastl::vector<GameObject*>& objects, const TriangleRef* refs, const RefRange* ranges,
                                   int rangeCount, RefObject& last, const Frustum& frustum, const psyqo::Vec3& cameraPosition,
                                   int32_t fogFarSZ, OT& ot, Balloc& balloc) {
    // What the loop needs of the object it is in, read from RAM once.
    CompactReader reader;
    Tri* polygons = nullptr;
    uint32_t polyCount = 0;
    psyqo::PrimPieces::UVCoords uvOffset = {0, 0};
    bool compact = false;
    const bool tagOn = m_tagOn;
    auto enter = [&](const GameObject* obj) {
        polyCount = obj->polyCount;
        uvOffset = obj->uvOffset;
        compact = obj->isCompact();
        if (compact) reader.open(obj->compactMesh);
        else polygons = obj->polygons;
    };
    if (last.drawn) enter(objects[last.index]);

    RENDER_LOST(uint32_t submitted = 0);
    for (const RefRange* const end = ranges + rangeCount; ranges != end; ranges++)
    for (const TriangleRef *next = refs + ranges->first, *const stop = next + ranges->count; next != stop; next++) {
        const TriangleRef ref = *next;
        if (UNLIKELY(ref.objectIndex != last.index)) {
            last = {ref.objectIndex, false};
            if (ref.objectIndex >= objects.size()) continue;
            GameObject* obj = objects[ref.objectIndex];
            // Moved objects and ones with levels of detail are drawn by renderMovedObjects, skinned ones in their
            // own pass. polyCount is 0 while a streamed object is not resident.
            if (!obj->isDrawn() || obj->inOwnPass() || obj->isSkinned() || obj->polyCount == 0) continue;
            if (!inView(frustum, *obj)) continue;
            setupObjectTransform(obj, cameraPosition);
            tagObject(ref.objectIndex, obj);
            enter(obj);
            last.drawn = true;
        }
        if (!last.drawn || ref.triangleIndex >= polyCount) continue;
        RENDER_LOST(submitted++);
        if (compact) drawCompact(reader, ref.triangleIndex, fogFarSZ, ot, balloc, uvOffset, tagOn);
        else processTriangle(polygons[ref.triangleIndex], fogFarSZ, ot, balloc, uvOffset);
    }
    RENDER_LOST(m_lost.tris += submitted);
}

TRIANGLE_PATH void psxsplash::Renderer::processProjected(
    Tri& tri, int32_t fogFarSZ,
    OT& ot,
    Balloc& balloc,
    psyqo::PrimPieces::UVCoords uvOffset, int depth, const EnvUV* env) {

    Kernels::rtpt();

    uint32_t u0, u1, u2;
    read<Register::SZ1>(&u0);
    read<Register::SZ2>(&u1);
    read<Register::SZ3>(&u2);
    int32_t sz0 = (int32_t)u0, sz1 = (int32_t)u1, sz2 = (int32_t)u2;

    // Entirely behind camera -> invisible.
    if (sz0 <= 0 && sz1 <= 0 && sz2 <= 0) return;
    // Entirely beyond fog wall -> invisible.
    if (fogFarSZ > 0 && sz0 > fogFarSZ && sz1 > fogFarSZ && sz2 > fogFarSZ) return;

    int32_t zIndex = eastl::max(eastl::max(sz0, sz1), sz2);
    if (zIndex > m_peakZ) m_peakZ = zIndex;
    const int32_t maxZ = zIndex, minZ = eastl::min(eastl::min(sz0, sz1), sz2);
    // Past the table entirely -> dropped; straddling it -> the insert clamps it to the last bucket.
    if (minZ >= (int32_t)m_otSize) {
        RENDER_LOST(m_lost.ot++);
        return;
    }
#if PSXSPLASH_FEATURE_SHADOWS
    if (zIndex > m_casterCap) zIndex = m_casterCap;
#endif
    // Clamp above the reserved 2D bands, never to 0: geometry this close to the
    // camera must not land in the slots the sprites and UI draw from.
    if (zIndex < WORLD_DEPTH_MIN) zIndex = WORLD_DEPTH_MIN;

    psyqo::Vertex projected[3];
    read<Register::SXY0>(&projected[0].packed);
    read<Register::SXY1>(&projected[1].packed);
    read<Register::SXY2>(&projected[2].packed);

    // The GTE projects a vertex exactly only when SZ > H/2 (m_nearSZ and up):
    // below that its H/SZ division overflows and SXY comes out as if H/SZ were
    // 2. And the GPU drops a triangle spanning more than 1023x511 pixels. A
    // triangle reaching either goes through clipTriangle instead, which cuts
    // it exactly and projects the pieces itself.
    const int32_t nearSZ = m_nearSZ;
    bool nearPlane = (sz0 < nearSZ) | (sz1 < nearSZ) | (sz2 < nearSZ);
    bool offBox = outsideRasterizerRange(projected[0]) | outsideRasterizerRange(projected[1]) |
                  outsideRasterizerRange(projected[2]);

    if (!nearPlane) {
        // Off-screen reject: exact, the GTE saturates SXY but keeps its side.
        if (isCompletelyOutside(projected[0], projected[1], projected[2])) return;
        // Backface cull, unless SXY was saturated, which can flip the winding:
        // then the pieces are culled instead.
        if (!offBox || !gteSaturated(projected[0], projected[1], projected[2])) {
            Kernels::nclip();
            int32_t mac0 = 0;
            read<Register::MAC0>(reinterpret_cast<uint32_t*>(&mac0));
            if (mac0 <= 0) return;
        }
    }

    if (UNLIKELY(nearPlane | offBox)) {
        RENDER_LOST(m_lost.clip++);
        // The clipper's trivial reject, decided from the GTE's own output when
        // it can be: wholly behind its near plane (SZ is z clamped at 0), or
        // wholly beyond one side of the screen by 3 pixels as the GTE projects
        // it, for corners with 0 < SZ < 0xffff. Where the GTE's divide overflowed (0 < SZ <= H/2) its SXY sits
        // about 2*x from the centre while the true one sits x*H/z >= 2*x
        // away, on the same side; elsewhere it is within a pixel. Either way
        // the corner is beyond that side by more than a pixel, as the
        // clipper's own test would find.
        const int32_t farX = currentScreen().width + 3, farY = currentScreen().height + 3;
        auto outcode = [farX, farY](const psyqo::Vertex& p, int32_t sz) {
            unsigned c = sz < CLIP_NEAR_Z ? 1u : 0u;
            if (sz > 0 && sz < 0xffff)  // at 0xffff SZ may have saturated, below the true z
                c |= (p.x < -3 ? 2u : 0u) | (p.x > farX ? 4u : 0u) | (p.y < -3 ? 8u : 0u) | (p.y > farY ? 16u : 0u);
            return c;
        };
        if (outcode(projected[0], sz0) & outcode(projected[1], sz1) & outcode(projected[2], sz2)) return;
    }

    // It is drawn: until here only the corners of a compact mesh's triangle are read.
    if (tri.flags & COMPACT_FLAG) CompactReader::complete(tri);
    if (!(tri.flags & ANIM_FLAG)) uvOffset = {0, 0};

#if PSXSPLASH_FEATURE_SHINE
    // A shiny triangle that survived the rejects: its reflection UVs, at its
    // own corners, ride along through the split and the clipper.
    EnvUV envOwn;
    if (UNLIKELY(m_objShine != nullptr) && depth == 0 && (tri.flags & SHINE_FLAG) && computeEnvUV(tri, envOwn)) {
        env = &envOwn;
        // Both the split's software projection and clipTriangle read the
        // third corner's view position back from MAC1-3, as RTPT left it.
        if (nearPlane | offBox) Kernels::mvmva<Kernels::MX::RT, Kernels::MV::V2, Kernels::TV::TR>();
    }
#endif

    // Affine-warp split. The edge test takes each corner at depth
    // max(SZ, CLIP_NEAR_Z) and on screen where the GTE put it, or, nearer than
    // H/2 where the GTE's SXY is wrong, projected in software from its view
    // position; either clamped onto the rasterizer's safe box. That is a
    // function of the corner alone, so the two triangles sharing an edge
    // decide it alike; the clamp measures roughly the part of the edge that
    // can be drawn. Only edges with an end nearer than m_splitZ qualify, so a
    // triangle wholly beyond it pays one compare. With the box 1023 pixels
    // wide, no edge can be split unless 3*1023*(maxZ - minZ) > 2*Q*minZ (the
    // test's L is at most 1.5 times the box side, |z1 - z0| at most
    // maxZ - minZ and z0 + z1 at least 2*minZ): level triangles pay that one
    // more. Inside the box, the larger side of the triangle's bounding box
    // replaces 1023.
    const int32_t zSplit = m_splitZ;
    const int32_t q = m_splitQ;
    if (depth < SPLIT_DEPTH && minZ < zSplit) {
        const int32_t zLo = nearPlane ? eastl::max(minZ, CLIP_NEAR_Z) : minZ;
        const int32_t zHi = nearPlane ? eastl::max(maxZ, CLIP_NEAR_Z) : maxZ;
        if (3 * kSafeSpanX * (zHi - zLo) > 2 * q * zLo) {
            const int32_t szs[3] = {sz0, sz1, sz2};
            int32_t px[3], py[3], pz[3];
            bool test = true;
            if (!UNLIKELY(nearPlane | offBox)) {
                for (int i = 0; i < 3; i++) {
                    px[i] = projected[i].x;
                    py[i] = projected[i].y;
                    pz[i] = szs[i];
                }
                const int32_t bw = eastl::max(eastl::max(px[0], px[1]), px[2]) - eastl::min(eastl::min(px[0], px[1]), px[2]);
                const int32_t bh = eastl::max(eastl::max(py[0], py[1]), py[2]) - eastl::min(eastl::min(py[0], py[1]), py[2]);
                test = 3 * eastl::max(bw, bh) * (zHi - zLo) > 2 * q * zLo;
            } else {
                int32_t vx[3], vy[3];
                if (nearPlane) {
                    // RTPT left the third corner's view position in MAC1-2.
                    vx[2] = (int32_t)readRaw<Register::MAC1, Safe>();
                    vy[2] = (int32_t)readRaw<Register::MAC2, Safe>();
                    if (sz0 < nearSZ) {
                        Kernels::mvmva<Kernels::MX::RT, Kernels::MV::V0, Kernels::TV::TR>();
                        vx[0] = (int32_t)readRaw<Register::MAC1, Safe>();
                        vy[0] = (int32_t)readRaw<Register::MAC2, Safe>();
                    }
                    if (sz1 < nearSZ) {
                        Kernels::mvmva<Kernels::MX::RT, Kernels::MV::V1, Kernels::TV::TR>();
                        vx[1] = (int32_t)readRaw<Register::MAC1, Safe>();
                        vy[1] = (int32_t)readRaw<Register::MAC2, Safe>();
                    }
                    // clipTriangle reads V2's view position back from there.
                    if ((sz0 < nearSZ) | (sz1 < nearSZ))
                        Kernels::mvmva<Kernels::MX::RT, Kernels::MV::V2, Kernels::TV::TR>();
                }
                const int32_t h = m_projH;
                const int32_t ofx = (int32_t)readRaw<Register::OFX, Safe>() >> 16;  // 16.16
                const int32_t ofy = (int32_t)readRaw<Register::OFY, Safe>() >> 16;
                for (int i = 0; i < 3; i++) {
                    int32_t x, y;
                    if (szs[i] >= nearSZ) {
                        x = projected[i].x;
                        y = projected[i].y;
                        pz[i] = szs[i];
                    } else {
                        // |x| clamped under 2^21 keeps x*H (H < 1024) inside
                        // 32 bits; at z < H/2 that is still far off the box.
                        const int32_t z = eastl::max(szs[i], CLIP_NEAR_Z);
                        x = ofx + clampTo(clampTo(vx[i], (1 << 21) - 1) * h / z, 4096);
                        y = ofy + clampTo(clampTo(vy[i], (1 << 21) - 1) * h / z, 4096);
                        pz[i] = z;
                    }
                    const SafeBox& box = safeBox();
                    px[i] = x < box.minX ? box.minX : x > box.maxX ? box.maxX : x;
                    py[i] = y < box.minY ? box.minY : y > box.maxY ? box.maxY : y;
                }
            }
            if (test) {
                unsigned edges = warpEdge(px[0], py[0], pz[0], px[1], py[1], pz[1], q, zSplit) |
                                 warpEdge(px[1], py[1], pz[1], px[2], py[2], pz[2], q, zSplit) << 1 |
                                 warpEdge(px[2], py[2], pz[2], px[0], py[0], pz[0], q, zSplit) << 2;
                if (edges) {
                    bool done = false;
                    if (tri.flags & COMPACT_NO_POSITIONS_FLAG) CompactReader::positions(tri);
                    offScratchpad([&] { done = splitTriangle(tri, edges, fogFarSZ, ot, balloc, uvOffset, depth, env); });
                    if (done) return;
                }
            }
        }
    }

    if (UNLIKELY(nearPlane | offBox)) {
        offScratchpad([&] { clipTriangle(tri, projected, fogFarSZ, ot, balloc, uvOffset, env); });
        return;
    }

    const int32_t sz[3] = {sz0, sz1, sz2};
    emitTriangle(tri, projected[0], projected[1], projected[2], sz, zIndex, fogFarSZ, ot, balloc, uvOffset, env);
}

void psxsplash::Renderer::beginSplitFrame() {
    const int32_t kids = m_splitKids;
    m_splitKids = 0;
    if (kids > SPLIT_BUDGET) {
        m_splitQ = eastl::min(m_splitQ + (m_splitQ >> 2), SPLIT_ERR_Q_MAX);
    } else if (kids < (SPLIT_BUDGET >> 1) && m_splitQ > SPLIT_ERR_Q) {
        m_splitQ = eastl::max(m_splitQ - (m_splitQ >> 3), SPLIT_ERR_Q);
    }
    RENDER_LOST(if ((uint32_t)m_splitQ < m_lost.eqLo) m_lost.eqLo = (uint32_t)m_splitQ;
                if ((uint32_t)m_splitQ > m_lost.eqHi) m_lost.eqHi = (uint32_t)m_splitQ);
}

// The children of a split, by the edges split (bit i: corner i to i + 1),
// as corners: 0-2 the triangle's own, 3 + i the midpoint of edge i; winding
// kept. Two edges split leave a corner triangle and a quad, cut from the
// unsplit edge's first corner.
namespace {
struct SplitCorner {
    psyqo::GTE::PackedVec3 p;
    uint8_t u, v;
    psyqo::Color c;
    uint8_t eu, ev;  // reflection UVs, when the triangle shines
};
constexpr uint8_t SPLIT_KIDS[8][4][3] = {
    {},
    {{0, 3, 2}, {3, 1, 2}},
    {{1, 4, 0}, {4, 2, 0}},
    {{3, 1, 4}, {2, 0, 3}, {2, 3, 4}},
    {{2, 5, 1}, {5, 0, 1}},
    {{5, 0, 3}, {1, 2, 5}, {1, 5, 3}},
    {{4, 2, 5}, {0, 1, 4}, {0, 4, 5}},
    {{0, 3, 5}, {3, 1, 4}, {5, 4, 2}, {3, 4, 5}},
};
constexpr uint8_t SPLIT_COUNT[8] = {1, 2, 2, 3, 2, 3, 3, 4};
}  // namespace

TRIANGLE_PATH bool psxsplash::Renderer::splitTriangle(const Tri& tri, unsigned edges, int32_t fogFarSZ, OT& ot, Balloc& balloc,
                                        psyqo::PrimPieces::UVCoords uvOffset, int depth, const EnvUV* env) {
    const int n = SPLIT_COUNT[edges];
    // Only to keep the frame's primitives inside the bump allocator, which
    // asserts when full: a child that is clipped can draw up to six pieces,
    // each with a fog pass. Not reached in the measured scenes; counted.
    if (balloc.remaining() < (m_bumpSize >> 3)) {
        RENDER_LOST(m_lost.refused++);
        return false;
    }
    m_splitKids += n;
    RENDER_LOST(m_lost.split++);
    if (UNLIKELY(m_tagOn)) tagPiecesOf(tri);
    SplitCorner c[6];
    c[0] = {tri.v0, tri.uvA.u, tri.uvA.v, tri.colorA};
    c[1] = {tri.v1, tri.uvB.u, tri.uvB.v, tri.colorB};
    c[2] = {tri.v2, tri.uvC.u, tri.uvC.v, tri.colorC};
    if (UNLIKELY(env != nullptr)) {
        for (int i = 0; i < 3; i++) { c[i].eu = env->u[i]; c[i].ev = env->v[i]; }
    }
    Tri child = tri;
#if PSXSPLASH_FEATURE_LIGHTS
    // Lit once, at the corners: the children carry the lit colours, halved
    // at the midpoints as the GPU's Gouraud shading would have, instead of
    // each lighting its own corners again.
    if (UNLIKELY(m_objLit) && !(tri.flags & SPLIT_LIT_FLAG)) {
        psyqo::Color lit[3] = {tri.colorA, tri.colorB, tri.colorC};
        lightTriangle(tri, lit);
        for (int i = 0; i < 3; i++) c[i].c = lit[i];
        child.flags |= SPLIT_LIT_FLAG;
    }
#endif
    for (int i = 0; i < 3; i++) {
        if (!(edges & (1u << i))) continue;
        // Halved as in the old near-plane subdivision: symmetric in the two
        // ends, so the neighbour across the edge makes the same midpoint.
        const SplitCorner& a = c[i];
        const SplitCorner& b = c[i == 2 ? 0 : i + 1];
        SplitCorner& m = c[3 + i];
        m.p.x.value = (int16_t)(((int32_t)a.p.x.value + b.p.x.value) >> 1);
        m.p.y.value = (int16_t)(((int32_t)a.p.y.value + b.p.y.value) >> 1);
        m.p.z.value = (int16_t)(((int32_t)a.p.z.value + b.p.z.value) >> 1);
        m.u = (uint8_t)((a.u + b.u) >> 1);
        m.v = (uint8_t)((a.v + b.v) >> 1);
        m.c = a.c;
        m.c.r = (uint8_t)((a.c.r + b.c.r) >> 1);
        m.c.g = (uint8_t)((a.c.g + b.c.g) >> 1);
        m.c.b = (uint8_t)((a.c.b + b.c.b) >> 1);
        m.eu = (uint8_t)((a.eu + b.eu) >> 1);
        m.ev = (uint8_t)((a.ev + b.ev) >> 1);
    }
    for (int k = 0; k < n; k++) {
        const SplitCorner& a = c[SPLIT_KIDS[edges][k][0]];
        const SplitCorner& b = c[SPLIT_KIDS[edges][k][1]];
        const SplitCorner& d = c[SPLIT_KIDS[edges][k][2]];
        child.v0 = a.p; child.uvA.u = a.u; child.uvA.v = a.v; child.colorA = a.c;
        child.v1 = b.p; child.uvB.u = b.u; child.uvB.v = b.v; child.colorB = b.c;
        child.v2 = d.p; child.uvC.u = d.u; child.uvC.v = d.v; child.colorC = d.c;
        EnvUV childEnv = {{a.eu, b.eu, d.eu}, {a.ev, b.ev, d.ev}};
        processTriangle(child, fogFarSZ, ot, balloc, uvOffset, depth + 1, env ? &childEnv : nullptr);
    }
    return true;
}
