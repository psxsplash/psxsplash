// Renderer::renderShadows (blob shadows), in its own file so that the
// shadows feature leaves renderer.cpp's code, and what follows it in the
// link, where it is without the feature.
#include "renderer.hh"

#include <psyqo/gte-kernels.hh>
#include <psyqo/gte-math.hh>
#include <psyqo/gte-registers.hh>
#include <psyqo/primitives/control.hh>
#include <psyqo/primitives/rectangles.hh>
#include <psyqo/primitives/triangles.hh>

#include "navregion.hh"
#include "otdepth.hh"
#include "screenfx.hh"
#include "skinmesh.hh"
#include "triclip.hh"

using namespace psyqo::GTE;

#if PSXSPLASH_FEATURE_SHADOWS
// Blob shadows (shadowmath.hh has the model). Each blob is a fan of eight
// untextured triangles drawn with the subtract blend. An untextured primitive
// takes its blend mode from the GPU's current texpage (E1), which every
// textured triangle rewrites to additive for the fog pass, so the whole blob
// goes in ONE ordering-table bucket bracketed by two TPage commands: subtract
// before the fan, additive (what the fog pass expects) after it.
//
// The bucket is the centre's depth less kShadowDepthBias: in front of the
// floor under it, so the floor is drawn first, and level with the caster's
// feet. The caster's own triangles are capped one bucket in front of it
// (setCasterCap), so the whole caster draws after its blob.
using psxsplash::otdepth::kShadowDepthBias;  // otdepth.hh, next to the decal bias

// A blob on the bounds-bottom fallback stands on the top face of whatever
// object is there: its top within this of the caster's bottom.
static constexpr int32_t kSupportTolerance = 2;

// Silhouettes: the caster's own triangles flattened onto the floor plane
// under it along the main light, flat and untextured, drawn with the GPU
// mask bit so that where its triangles overlap a pixel is darkened once.
// Measured on an SCPH-5501 (2026-12-10, mask test in the PR): with GP0(E6h)
// set+check two overlapping subtract triangles darken the overlap once; set
// alone darkens it twice. A pixel that already has the bit (every pixel
// while the trail is on, and texels with the STP bit) would block the shadow,
// so a semi-transparent additive rectangle of colour 0 over the shadow's
// screen box first rewrites those pixels unchanged with the bit clear.
// Under the trail a second such rectangle with the bit forced puts it back
// (the trail blends only pixels that carry it). The frame clear (a fill)
// leaves every bit clear for the next frame.

#if PSXSPLASH_FEATURE_LIGHTS
// The main light for a caster: of the enabled point lights above it that
// reach it, the strongest there (intensity times 1 - d^2/r^2). Returns
// false with none.
static bool mainLight(const psxsplash::PointLight* lights, int count, int32_t x, int32_t y, int32_t z,
                      int32_t& dx, int32_t& dy, int32_t& dz) {
    int64_t best = 0;
    bool found = false;
    for (int i = 0; i < count; i++) {
        const psxsplash::PointLight& l = lights[i];
        if (!l.enabled || l.radius <= 0 || l.y >= y) continue;
        const int64_t ex = x - l.x, ey = y - l.y, ez = z - l.z;
        const int64_t d2 = ex * ex + ey * ey + ez * ez;
        const int64_t r2 = (int64_t)l.radius * l.radius;
        if (d2 >= r2) continue;
        // intensity * (1 - d2 / r2) in 4.12, with a 32-bit divide (the
        // engine links no 64-bit one): both brought under 2^19 first.
        uint64_t ur2 = (uint64_t)r2, ud2 = (uint64_t)d2;
        while (ur2 >= (1u << 19)) { ur2 >>= 1; ud2 >>= 1; }
        if (ur2 == 0) continue;
        const int32_t keep = (int32_t)(((uint32_t)(ur2 - ud2) << 12) / (uint32_t)ur2);
        const int64_t w = (int64_t)l.intensity * keep;
        if (!found || w > best) {
            best = w; found = true;
            dx = (int32_t)ex; dy = (int32_t)ey; dz = (int32_t)ez;
        }
    }
    return found;
}
#endif

void psxsplash::Renderer::prepareSilhouette(const ShadowRecord& rec, GameObject* obj, int32_t cx, int32_t middle,
                                            int32_t cz, int32_t floorY, uint16_t region, int32_t fade,
                                            const psyqo::Vec3& cameraPosition, int32_t fogFarSZ) {
    // Floor plane slopes from the nav region under the caster; flat without.
    int32_t a = 0, b = 0;
    if (region != NAV_NO_REGION) {
        static constexpr int32_t kStep = 256;
        a = (m_shadowNav->getFloorY(cx + kStep, cz, region) - floorY) * (4096 / kStep);
        b = (m_shadowNav->getFloorY(cx, cz + kStep, region) - floorY) * (4096 / kStep);
    }
    int32_t sx = 0, sz = 0;
#if PSXSPLASH_FEATURE_LIGHTS
    int32_t ldx, ldy, ldz;
    if (mainLight(m_lights, m_lightCount, cx, middle, cz, ldx, ldy, ldz)) shadowmath::lightSlopes(ldx, ldy, ldz, sx, sz);
#endif
    ShadowDraw& d = m_shadowDraws[m_shadowDrawCount];
    if (!shadowmath::flattenMatrix(sx, sz, a, b, d.flat)) return;
    int32_t edge = 4096;
    if (region != NAV_NO_REGION && rec.size > 0)
        edge = shadowmath::edgeFade(m_shadowNav->distanceToWalkoffEdge(cx, cz, region), rec.size);

    // The floor point's depth: bucket, fog and culling, as a blob's centre.
    ::clear<Register::TRX, Safe>();
    ::clear<Register::TRY, Safe>();
    ::clear<Register::TRZ, Safe>();
    writeSafe<PseudoRegister::Rotation>(m_currentCamera->GetRotation());
    psyqo::Vec3 centre;
    centre.x.value = cx; centre.y.value = floorY; centre.z.value = cz;
    writeSafe<PseudoRegister::V0>(centre);
    Kernels::mvmva<Kernels::MX::RT, Kernels::MV::V0, Kernels::TV::TR>();
    psyqo::Vec3 t = readSafe<PseudoRegister::SV>();
    const int32_t centreZ = t.z.value + cameraPosition.z.value;
    static constexpr int32_t NEAR_SZ_THRESHOLD = 4;
    if (centreZ < NEAR_SZ_THRESHOLD) return;
    if (fogFarSZ > 0 && centreZ >= fogFarSZ) return;
    if (centreZ >= (int32_t)m_otSize) return;
    int32_t fogKeep = 4096;
    if (m_fog.enabled) fogKeep = 4096 - shadowmath::fogAmount(centreZ, fogFarSZ);
    const uint8_t dark = shadowmath::blobDarkness(rec.darkness, fade, edge, fogKeep);
    if (dark == 0) return;
    int32_t zIndex = centreZ - kShadowDepthBias;
    if (zIndex < WORLD_DEPTH_MIN) zIndex = WORLD_DEPTH_MIN;
    d.obj = obj; d.bucket = zIndex; d.dark = dark; d.mode = SHADOW_SILHOUETTE;
    d.objectIndex = rec.gameObjectIndex;
    d.floorX = cx; d.floorY = floorY; d.floorZ = cz;
    m_shadowDrawCount++;
}

void psxsplash::Renderer::prepareShadows(eastl::vector<GameObject*>& objects, const psyqo::Vec3& cameraPosition,
                                         int32_t fogFarSZ) {
    m_shadowDrawCount = 0;
    if (m_shadowCount == 0) return;
    m_shadowCameraPosition = cameraPosition;
    const bool nav = m_shadowNav != nullptr && m_shadowNav->isLoaded();
    for (int si = 0; si < m_shadowCount; si++) {
        const ShadowRecord& rec = m_shadows[si];
        if ((rec.mode != SHADOW_BLOB && rec.mode != SHADOW_SILHOUETTE) || rec.gameObjectIndex >= objects.size())
            continue;
        GameObject* obj = objects[rec.gameObjectIndex];
        if (obj == nullptr || !obj->isActive()) continue;
        // Its room is hidden (Room.SetVisible): no shadow, moving or static.
        if (inHiddenRoom(obj)) continue;

        // The floor: the nav region under the object, else its bounds' bottom
        // (Y points down, so the bottom is aabbMaxY).
        const int32_t cx = obj->position.x.value, cz = obj->position.z.value;
        const int32_t bottom = obj->aabbMaxY;
        const int32_t middle = (obj->aabbMinY + obj->aabbMaxY) / 2;
        int32_t floorY = bottom;
        uint16_t region = NAV_NO_REGION;
        if (nav) {
            region = m_shadowNav->findFloorUnder(cx, cz, middle, bottom, rec.fadeHeight, floorY);
            // Off the nav floor, an object that never moved is a prop standing
            // in the hole it cuts, on the ground; one that moved is in the air
            // or falling, and its blob would float at its feet.
            if (region == NAV_NO_REGION && obj->isDynamicMoved()) continue;
        }
        const int32_t fade = shadowmath::heightFade(floorY - bottom, rec.fadeHeight);
        if (fade == 0) continue;
        if (rec.mode == SHADOW_SILHOUETTE) {
            prepareSilhouette(rec, obj, cx, middle, cz, floorY, region, fade, cameraPosition, fogFarSZ);
            continue;
        }
        int32_t radius = shadowmath::blobRadius(rec.size, fade);
        if (radius < 1) continue;
        if (radius > 0x7FFF) radius = 0x7FFF;
        int32_t edge = 4096;
        if (region != NAV_NO_REGION)
            edge = shadowmath::edgeFade(m_shadowNav->distanceToWalkoffEdge(cx, cz, region), radius);

        // Off the nav floor, the rim stays inside the footprint of the object
        // the caster stands on, so it does not hang over that object's edge.
        // A linear scan: casters are few, and only these take it.
        int32_t rimMinX = -0x7FFF, rimMaxX = 0x7FFF, rimMinZ = -0x7FFF, rimMaxZ = 0x7FFF;
        if (region == NAV_NO_REGION) {
            for (size_t oi = 0; oi < objects.size(); oi++) {
                const GameObject* o = objects[oi];
                if (o == obj || !o->isActive()) continue;
                const int32_t dy = o->aabbMinY - floorY;
                if (dy < -kSupportTolerance || dy > kSupportTolerance) continue;
                if (cx < o->aabbMinX || cx > o->aabbMaxX || cz < o->aabbMinZ || cz > o->aabbMaxZ) continue;
                rimMinX = o->aabbMinX - cx; rimMaxX = o->aabbMaxX - cx;
                rimMinZ = o->aabbMinZ - cz; rimMaxZ = o->aabbMaxZ - cz;
                break;
            }
        }

        // Camera transform with the blob's centre as the object origin, as
        // setupObjectTransform does for a mesh.
        ::clear<Register::TRX, Safe>();
        ::clear<Register::TRY, Safe>();
        ::clear<Register::TRZ, Safe>();
        writeSafe<PseudoRegister::Rotation>(m_currentCamera->GetRotation());
        psyqo::Vec3 centre;
        centre.x.value = cx; centre.y.value = floorY; centre.z.value = cz;
        writeSafe<PseudoRegister::V0>(centre);
        Kernels::mvmva<Kernels::MX::RT, Kernels::MV::V0, Kernels::TV::TR>();
        psyqo::Vec3 t = readSafe<PseudoRegister::SV>();
        t.x += cameraPosition.x; t.y += cameraPosition.y; t.z += cameraPosition.z;
        writeSafe<PseudoRegister::Translation>(t);

        // Centre plus eight rim vertices, each rim Y on the centre's floor
        // plane at its own XZ so the blob tilts with a ramp.
        psyqo::GTE::PackedVec3 local[1 + shadowmath::kRimVerts];
        local[0].x.value = 0; local[0].y.value = 0; local[0].z.value = 0;
        for (int i = 0; i < shadowmath::kRimVerts; i++) {
            int32_t dx = (radius * shadowmath::kRimCos[i]) >> 12;
            int32_t dz = (radius * shadowmath::kRimSin[i]) >> 12;
            dx = eastl::clamp(dx, rimMinX, rimMaxX);
            dz = eastl::clamp(dz, rimMinZ, rimMaxZ);
            int32_t dy = 0;
            if (region != NAV_NO_REGION) dy = m_shadowNav->getFloorY(cx + dx, cz + dz, region) - floorY;
            if (dy > 0x7FFF) dy = 0x7FFF;
            if (dy < -0x7FFF) dy = -0x7FFF;
            local[1 + i].x.value = (int16_t)dx; local[1 + i].y.value = (int16_t)dy; local[1 + i].z.value = (int16_t)dz;
        }
        psyqo::Vertex sxy[1 + shadowmath::kRimVerts];
        int32_t sz[1 + shadowmath::kRimVerts];
        for (int b = 0; b < 1 + shadowmath::kRimVerts; b += 3) {
            writeSafe<PseudoRegister::V0>(local[b]);
            writeSafe<PseudoRegister::V1>(local[b + 1]);
            writeSafe<PseudoRegister::V2>(local[b + 2]);
            Kernels::rtpt();
            uint32_t u0, u1, u2;
            read<Register::SZ1>(&u0);
            read<Register::SZ2>(&u1);
            read<Register::SZ3>(&u2);
            sz[b] = (int32_t)u0; sz[b + 1] = (int32_t)u1; sz[b + 2] = (int32_t)u2;
            read<Register::SXY0>(&sxy[b].packed);
            read<Register::SXY1>(&sxy[b + 1].packed);
            read<Register::SXY2>(&sxy[b + 2].packed);
        }

        // Cull: any vertex at the near plane (its projection is garbage), the
        // centre past the fog wall or the table, or all of it off one screen edge.
        static constexpr int32_t NEAR_SZ_THRESHOLD = 4;
        bool nearPlane = false;
        int16_t minX = 0x7FFF, maxX = -0x7FFF, minY = 0x7FFF, maxY = -0x7FFF;
        for (int i = 0; i < 1 + shadowmath::kRimVerts; i++) {
            if (sz[i] < NEAR_SZ_THRESHOLD) nearPlane = true;
            if (sxy[i].x < minX) minX = sxy[i].x;
            if (sxy[i].x > maxX) maxX = sxy[i].x;
            if (sxy[i].y < minY) minY = sxy[i].y;
            if (sxy[i].y > maxY) maxY = sxy[i].y;
        }
        if (nearPlane) continue;
        if (fogFarSZ > 0 && sz[0] >= fogFarSZ) continue;
        if (sz[0] >= (int32_t)m_otSize) continue;
        if (maxX < 0 || minX >= currentScreen().width || maxY < 0 || minY >= currentScreen().height) continue;

        int32_t fogKeep = 4096;
        if (m_fog.enabled) fogKeep = 4096 - shadowmath::fogAmount(sz[0], fogFarSZ);
        const uint8_t dark = shadowmath::blobDarkness(rec.darkness, fade, edge, fogKeep);
        if (dark == 0) continue;

        int32_t zIndex = sz[0] - kShadowDepthBias;
        if (zIndex < WORLD_DEPTH_MIN) zIndex = WORLD_DEPTH_MIN;
        ShadowDraw& d = m_shadowDraws[m_shadowDrawCount++];
        d.obj = obj; d.bucket = zIndex; d.dark = dark; d.mode = SHADOW_BLOB;
        for (int i = 0; i < 1 + shadowmath::kRimVerts; i++) {
            clampForRasterizer(sxy[i]);
            d.sxy[i] = sxy[i];
        }
    }
}

void psxsplash::Renderer::renderShadows(OT& ot, Balloc& balloc) {
    m_casterCap = kNoCasterCap;
    for (int di = 0; di < m_shadowDrawCount; di++) {
        const ShadowDraw& d = m_shadowDraws[di];
        if (d.mode == SHADOW_SILHOUETTE) {
            renderSilhouette(d, ot, balloc);
            continue;
        }
        const int32_t zIndex = d.bucket;
        const psyqo::Vertex* sxy = d.sxy;
        const uint8_t dark = d.dark;

        // Last inserted is drawn first: restore, fan, subtract.
        auto& restore = balloc.allocateFragment<psyqo::Prim::TPage>();
        restore.primitive.attr.setDithering(true);
        restore.primitive.attr.set(psyqo::Prim::TPageAttr::FullBackAndFullFront);
        ot.insert(restore, zIndex);
        const psyqo::Color centreColour = {.r = dark, .g = dark, .b = dark};
        const psyqo::Color rimColour = {.r = 0, .g = 0, .b = 0};
        for (int i = 0; i < shadowmath::kRimVerts; i++) {
            auto& p = balloc.allocateFragment<psyqo::Prim::GouraudTriangle>();
            p.primitive.pointA = sxy[0];
            p.primitive.pointB = sxy[1 + i];
            p.primitive.pointC = sxy[1 + (i + 1) % shadowmath::kRimVerts];
            p.primitive.setColorA(centreColour);
            p.primitive.setColorB(rimColour);
            p.primitive.setColorC(rimColour);
            p.primitive.setSemiTrans();
            ot.insert(p, zIndex);
        }
        auto& sub = balloc.allocateFragment<psyqo::Prim::TPage>();
        sub.primitive.attr.setDithering(true);
        sub.primitive.attr.set(psyqo::Prim::TPageAttr::FullBackSubFullFront);
        ot.insert(sub, zIndex);
    }
}

static psyqo::Matrix33 toMatrix(const int16_t m[9]) {
    psyqo::Matrix33 r;
    r.vs[0].x.value = m[0]; r.vs[0].y.value = m[1]; r.vs[0].z.value = m[2];
    r.vs[1].x.value = m[3]; r.vs[1].y.value = m[4]; r.vs[1].z.value = m[5];
    r.vs[2].x.value = m[6]; r.vs[2].y.value = m[7]; r.vs[2].z.value = m[8];
    return r;
}

// A vertex v of a frame (rotation rot, origin pos, world space) lands at
// rot v + pos; flattened about the floor point P0 it is F (rot v + pos - P0)
// + P0. So the GTE takes rotation Cam F rot and translation Cam (F (pos - P0)
// + P0) plus the camera's own translation.
void psxsplash::Renderer::silhouetteTransform(const ShadowDraw& d, const psyqo::Matrix33& rot,
                                              const psyqo::Vec3& pos, psyqo::Matrix33& full, psyqo::Vec3& t) {
    int32_t wx, wy, wz;
    shadowmath::apply(d.flat, pos.x.value - d.floorX, pos.y.value - d.floorY, pos.z.value - d.floorZ, wx, wy, wz);
    psyqo::Vec3 w;
    w.x.value = wx + d.floorX; w.y.value = wy + d.floorY; w.z.value = wz + d.floorZ;
    ::clear<Register::TRX, Safe>();
    ::clear<Register::TRY, Safe>();
    ::clear<Register::TRZ, Safe>();
    writeSafe<PseudoRegister::Rotation>(m_currentCamera->GetRotation());
    writeSafe<PseudoRegister::V0>(w);
    Kernels::mvmva<Kernels::MX::RT, Kernels::MV::V0, Kernels::TV::TR>();
    t = readSafe<PseudoRegister::SV>();
    t.x += m_shadowCameraPosition.x; t.y += m_shadowCameraPosition.y; t.z += m_shadowCameraPosition.z;
    // Reversed arguments, see setupObjectTransform: out = m2 * m1.
    psyqo::Matrix33 flatRot;
    psyqo::GteMath::multiplyMatrix33(rot, toMatrix(d.flat), &flatRot);
    psyqo::GteMath::multiplyMatrix33(flatRot, m_currentCamera->GetRotation(), &full);
    writeSafe<PseudoRegister::Translation>(t);
    writeSafe<PseudoRegister::Rotation>(full);
}

void psxsplash::Renderer::renderSilhouette(const ShadowDraw& d, OT& ot, Balloc& balloc) {
    using namespace psyqo::Prim;
    const GameObject* obj = d.obj;
    Tri* tris = obj->polygons;
    int count = obj->polyCount;
#if PSXSPLASH_FEATURE_SKIN
    const SkinAnimSet* skin = nullptr;
    const SkinAnimState* skinState = nullptr;
    for (int si = 0; si < m_skinCount && m_skinSets && m_skinStates; si++) {
        if (m_skinSets[si].gameObjectIndex != d.objectIndex) continue;
        skin = &m_skinSets[si];
        skinState = &m_skinStates[si];
        tris = skin->polygons;
        count = skin->polyCount;
        break;
    }
#endif
    if (tris == nullptr || count == 0) return;
    // All of it or none: a caster that does not fit what is left of the
    // primitive buffer casts nothing this frame.
    const size_t need = size_t(count) * sizeof(psyqo::Fragments::SimpleFragment<Triangle>) +
                        3 * sizeof(psyqo::Fragments::SimpleFragment<TPage>) +
                        3 * sizeof(psyqo::Fragments::SimpleFragment<MaskControl>) +
                        2 * sizeof(psyqo::Fragments::SimpleFragment<Rectangle>) + 64;
    if (balloc.remaining() < need) return;

    const int32_t z = d.bucket;
    const bool trail = ScreenFx::get().maskForcedThisFrame();
    const int16_t screenW = currentScreen().width, screenH = currentScreen().height;
    auto tpage = [&](TPageAttr::SemiTrans mode, bool dither) {
        auto& tp = balloc.allocateFragment<TPage>();
        tp.primitive.attr.setDithering(dither);
        tp.primitive.attr.set(mode);
        ot.insert(tp, z);
    };
    auto maskCtl = [&](MaskControl m) {
        auto& f = balloc.allocateFragment<MaskControl>();
        f.primitive = m;
        ot.insert(f, z);
    };
    auto clearRect = [&]() -> Rectangle& {
        auto& r = balloc.allocateFragment<Rectangle>();
        r.primitive.setColor(psyqo::Color{.r = 0, .g = 0, .b = 0});
        r.primitive.setSemiTrans();
        ot.insert(r, z);
        return r.primitive;
    };

    // Inserted in reverse: the last one in a bucket is drawn first.
    tpage(TPageAttr::FullBackAndFullFront, true);  // what the fog pass expects, as after a blob
    Rectangle* restoreRect = nullptr;
    if (trail) {
        restoreRect = &clearRect();
        maskCtl(MaskControl(MaskControl::ForceSet, MaskControl::Test::No));
        tpage(TPageAttr::FullBackAndFullFront, false);
    } else {
        maskCtl(MaskControl(MaskControl::FromSource, MaskControl::Test::No));
    }

    const psyqo::Color colour = {.r = d.dark, .g = d.dark, .b = d.dark};
    int16_t minX = 0x7FFF, maxX = -0x7FFF, minY = 0x7FFF, maxY = -0x7FFF;
    static constexpr int32_t NEAR_SZ_THRESHOLD = 4;
    auto emit = [&](psyqo::Vertex p[3], const uint32_t sz[3]) {
        for (int k = 0; k < 3; k++)
            if ((int32_t)sz[k] < NEAR_SZ_THRESHOLD) return;
        auto& f = balloc.allocateFragment<Triangle>();
        for (int k = 0; k < 3; k++) {
            clampForRasterizer(p[k]);
            if (p[k].x < minX) minX = p[k].x;
            if (p[k].x > maxX) maxX = p[k].x;
            if (p[k].y < minY) minY = p[k].y;
            if (p[k].y > maxY) maxY = p[k].y;
        }
        f.primitive.pointA = p[0]; f.primitive.pointB = p[1]; f.primitive.pointC = p[2];
        f.primitive.setColor(colour);
        f.primitive.setSemiTrans();
        ot.insert(f, z);
    };

#if PSXSPLASH_FEATURE_SKIN
    if (skin) {
        const BakedBoneMatrix* bonesA;
        const BakedBoneMatrix* bonesB;
        uint16_t sf;
        static BakedBoneMatrix posed[SKINMESH_MAX_BONES];
        static psyqo::Matrix33 boneRots[SKINMESH_MAX_BONES];
        static psyqo::Vec3 boneTrans[SKINMESH_MAX_BONES];
        if (!SkinMesh_CurrentFrames(*skin, *skinState, &bonesA, &bonesB, &sf)) return;
        const BakedBoneMatrix* bones = bonesA;
        if (bonesB || SkinPose_Fading(*skinState)) {
            SkinPose_Compute(*skin, *skinState, posed);
            bones = posed;
        }
        const int boneCount = skin->boneCount < SKINMESH_MAX_BONES ? skin->boneCount : SKINMESH_MAX_BONES;
        for (int bi = 0; bi < boneCount; bi++) {
            const BakedBoneMatrix& bm = bones[bi];
            psyqo::Matrix33 boneRot;
            boneRot.vs[0].x.value = bm.r[0]; boneRot.vs[0].y.value = bm.r[1]; boneRot.vs[0].z.value = bm.r[2];
            boneRot.vs[1].x.value = bm.r[3]; boneRot.vs[1].y.value = bm.r[4]; boneRot.vs[1].z.value = bm.r[5];
            boneRot.vs[2].x.value = bm.r[6]; boneRot.vs[2].y.value = bm.r[7]; boneRot.vs[2].z.value = bm.r[8];
            // World frame of the bone: rotation obj * bone, origin pos + obj * boneT.
            psyqo::Matrix33 worldRot;
            psyqo::GteMath::multiplyMatrix33(boneRot, obj->rotation, &worldRot);
            psyqo::Vec3 bt;
            bt.x.value = bm.t[0]; bt.y.value = bm.t[1]; bt.z.value = bm.t[2];
            ::clear<Register::TRX, Safe>();
            ::clear<Register::TRY, Safe>();
            ::clear<Register::TRZ, Safe>();
            writeSafe<PseudoRegister::Rotation>(obj->rotation);
            writeSafe<PseudoRegister::V0>(bt);
            Kernels::mvmva<Kernels::MX::RT, Kernels::MV::V0, Kernels::TV::TR>();
            psyqo::Vec3 rt = readSafe<PseudoRegister::SV>();
            psyqo::Vec3 worldPos;
            worldPos.x.value = obj->position.x.value + rt.x.value;
            worldPos.y.value = obj->position.y.value + rt.y.value;
            worldPos.z.value = obj->position.z.value + rt.z.value;
            silhouetteTransform(d, worldRot, worldPos, boneRots[bi], boneTrans[bi]);
        }
        const uint8_t* boneIdx = skin->boneIndices;
        for (int ti = 0; ti < count; ti++) {
            const Tri& tri = tris[ti];
            const psyqo::GTE::PackedVec3* corners[3] = {&tri.v0, &tri.v1, &tri.v2};
            psyqo::Vertex p[3];
            uint32_t sz[3];
            for (int k = 0; k < 3; k++) {
                uint8_t b = boneIdx ? boneIdx[ti * 3 + k] : 0;
                if (b >= boneCount) b = 0;
                writeSafe<PseudoRegister::Rotation>(boneRots[b]);
                writeSafe<PseudoRegister::Translation>(boneTrans[b]);
                writeSafe<PseudoRegister::V0>(*corners[k]);
                Kernels::rtps();
                read<Register::SZ3>(&sz[k]);
                read<Register::SXY2>(&p[k].packed);
            }
            emit(p, sz);
        }
    } else
#endif
    {
        psyqo::Matrix33 rot;
        psyqo::Vec3 trans;
        silhouetteTransform(d, obj->rotation, obj->position, rot, trans);
        for (int ti = 0; ti < count; ti++) {
            const Tri& tri = tris[ti];
            writeSafe<PseudoRegister::V0>(tri.v0);
            writeSafe<PseudoRegister::V1>(tri.v1);
            writeSafe<PseudoRegister::V2>(tri.v2);
            Kernels::rtpt();
            psyqo::Vertex p[3];
            uint32_t sz[3];
            read<Register::SZ1>(&sz[0]);
            read<Register::SZ2>(&sz[1]);
            read<Register::SZ3>(&sz[2]);
            read<Register::SXY0>(&p[0].packed);
            read<Register::SXY1>(&p[1].packed);
            read<Register::SXY2>(&p[2].packed);
            emit(p, sz);
        }
    }

    // The screen box the triangles cover, for the mask-clear rectangles.
    if (minX < 0) minX = 0;
    if (minY < 0) minY = 0;
    if (maxX > screenW - 1) maxX = screenW - 1;
    if (maxY > screenH - 1) maxY = screenH - 1;
    psyqo::Vertex boxPos = {{.x = minX, .y = minY}};
    psyqo::Vertex boxSize = {{.x = 0, .y = 0}};
    if (maxX >= minX && maxY >= minY) boxSize = {{.x = int16_t(maxX - minX + 1), .y = int16_t(maxY - minY + 1)}};
    if (restoreRect) { restoreRect->position = boxPos; restoreRect->size = boxSize; }

    maskCtl(MaskControl(MaskControl::ForceSet, MaskControl::Test::Yes));
    tpage(TPageAttr::FullBackSubFullFront, false);
    Rectangle& clear = clearRect();
    clear.position = boxPos; clear.size = boxSize;
    maskCtl(MaskControl(MaskControl::FromSource, MaskControl::Test::No));
    tpage(TPageAttr::FullBackAndFullFront, false);
}
#endif
