// Renderer::renderShadows (blob and silhouette shadows), in its own file so that the
// shadows feature leaves renderer.cpp's code, and what follows it in the
// link, where it is without the feature.
#include "../render/renderer.hh"

#include <psyqo/gte-kernels.hh>
#include <psyqo/gte-math.hh>
#include <psyqo/gte-registers.hh>
#include <psyqo/primitives/control.hh>
#include <psyqo/primitives/rectangles.hh>
#include <psyqo/primitives/triangles.hh>

#include "../render/facing.hh"
#include "flatclip.hh"
#include "../world/navregion.hh"
#include "../render/otdepth.hh"
#include "screenfx.hh"
#include "../mesh/skinmesh.hh"
#include "../render/triclip.hh"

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

// Loads the camera's rotation and gives the point in camera space.
psyqo::Vec3 psxsplash::Renderer::loadCameraRotation(int32_t x, int32_t y, int32_t z, const psyqo::Vec3& cameraPosition) {
    ::clear<Register::TRX, Safe>();
    ::clear<Register::TRY, Safe>();
    ::clear<Register::TRZ, Safe>();
    writeSafe<PseudoRegister::Rotation>(m_currentCamera->GetRotation());
    psyqo::Vec3 p;
    p.x.value = x; p.y.value = y; p.z.value = z;
    writeSafe<PseudoRegister::V0>(p);
    Kernels::mvmva<Kernels::MX::RT, Kernels::MV::V0, Kernels::TV::TR>();
    psyqo::Vec3 t = readSafe<PseudoRegister::SV>();
    t.x += cameraPosition.x; t.y += cameraPosition.y; t.z += cameraPosition.z;
    return t;
}

// Silhouettes: the caster's own triangles flattened onto the floor plane
// under it along the light (shadowmath::LightMix), in one colour, drawn
// with the GPU mask bit so that where triangles overlap a pixel is darkened
// once. A triangle with a cutout texture is drawn with it, through the fog mask
// CLUT (Renderer::insertFogPass), so that light falls through its holes. Measured on an SCPH-5501: with GP0(E6h) set+check two overlapping
// subtract triangles darken the overlap once; set alone darkens it twice.
//
// The triangles go in several buckets (shadowmath::depthBucket), each bucket's
// bracketed by mask and blend commands. The world drawn in between has the
// mask off, so it covers the shadow and leaves its pixels free to be darkened
// again, which is right: they show something else now. The frame clear (a
// fill) leaves every bit clear. Texels with the STP bit leave it set, so a
// shiny or semi-transparent floor takes no silhouette.
//
// While the trail is on every pixel has the bit, and would block the shadow.
// Then the shadow is one bucket, and a semi-transparent additive rectangle of
// colour 0 over its screen box first rewrites those pixels unchanged with the
// bit clear; another with the bit forced puts it back (the trail blends only
// pixels that carry it).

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
    int32_t sx = m_sunSlopeX, sz = m_sunSlopeZ;
#if PSXSPLASH_FEATURE_LIGHTS
    shadowmath::LightMix mix;
    for (int i = 0; i < m_lightCount; i++) {
        const PointLight& l = m_lights[i];
        if (l.enabled) mix.add(cx - l.x, middle - l.y, cz - l.z, l.radius, l.intensity);
    }
    mix.finish(sx, sz);
#endif
    ShadowDraw& d = m_shadowDraws[m_shadowDrawCount];
    shadowmath::flattenMatrix(sx, sz, a, b, d.flat);
    int32_t edge = 4096;
    if (region != NAV_NO_REGION && rec.size > 0)
        edge = shadowmath::edgeFade(m_shadowNav->distanceToWalkoffEdge(cx, cz, region), rec.size);

    // The floor point's depth: bucket, fog and culling, as a blob's centre.
    const psyqo::Vec3 centre = loadCameraRotation(cx, floorY, cz, cameraPosition);
    const int32_t centreZ = centre.z.value;
    // So far behind the camera that no shadow of its height reaches it: twice
    // the height along each axis, and twice that again down a slope.
    const int32_t height = obj->aabbMaxY - obj->aabbMinY;
    if (centreZ < -6 * height - (obj->aabbMaxX - obj->aabbMinX) - (obj->aabbMaxZ - obj->aabbMinZ)) return;
    if (fogFarSZ > 0 && centreZ >= fogFarSZ) return;
    if (centreZ >= (int32_t)m_otSize) return;
    int32_t fogKeep = 4096;
    if (m_fog.enabled) fogKeep = 4096 - shadowmath::fogAmount(eastl::max(centreZ, int32_t(0)), fogFarSZ);
    const uint8_t dark = shadowmath::blobDarkness(rec.darkness, fade, edge, fogKeep);
    if (dark == 0) return;
    int32_t zIndex = centreZ - kShadowDepthBias;
    if (zIndex < WORLD_DEPTH_MIN) zIndex = WORLD_DEPTH_MIN;
    d.obj = obj; d.bucket = zIndex; d.dark = dark; d.mode = rec.mode;
    d.objectIndex = rec.gameObjectIndex;
    d.floorX = cx; d.floorY = floorY; d.floorZ = cz;
    // The caster's footprint in view space: how far it comes nearer than the
    // floor point, and from where to where across. Under 2^18, so the products
    // fit.
    const int32_t halfX = eastl::min(eastl::max(cx - obj->aabbMinX, obj->aabbMaxX - cx), int32_t(0x3FFFF));
    const int32_t halfZ = eastl::min(eastl::max(cz - obj->aabbMinZ, obj->aabbMaxZ - cz), int32_t(0x3FFFF));
    auto along = [halfX, halfZ](const psyqo::Vec3& axis) {
        const int32_t x = axis.x.value, z = axis.z.value;
        return ((x < 0 ? -x : x) * halfX + (z < 0 ? -z : z) * halfZ) >> 12;
    };
    const psyqo::Matrix33& view = m_currentCamera->GetRotation();
    d.cut = shadowmath::depthCut(zIndex, along(view.vs[2]));
    const int32_t centreX = centre.x.value, across = along(view.vs[0]);
    d.minX = centreX - across;
    d.maxX = centreX + across;
    m_shadowDrawCount++;
}

// The version of an object that is drawn this frame.
static const psxsplash::GameObject* drawnVersion(const eastl::vector<psxsplash::GameObject*>& objects, uint16_t index,
                                                 const psxsplash::LodRecord* lods, int lodCount) {
    const psxsplash::GameObject* first = objects[index];
    if (!first->isOtherLod()) return first;
    for (int i = 0; i < lodCount; i++) {
        const psxsplash::LodRecord& r = lods[i];
        if (r.objects[0] == index && r.current < r.count) return objects[r.objects[r.current]];
    }
    return first;
}

void psxsplash::Renderer::prepareShadows(eastl::vector<GameObject*>& objects, const psyqo::Vec3& cameraPosition,
                                         int32_t fogFarSZ) {
    m_shadowDrawCount = 0;
    if (m_shadowCount == 0) return;
    m_shadowCameraPosition = cameraPosition;
    const bool nav = m_shadowNav != nullptr && m_shadowNav->isLoaded();
    for (int si = 0; si < m_shadowCount; si++) {
        const ShadowRecord& rec = m_shadows[si];
        if (!isShadow(rec.mode) || rec.gameObjectIndex >= objects.size())
            continue;
        GameObject* obj = objects[rec.gameObjectIndex];
        if (obj == nullptr || !obj->castsShadow() || obj->isLodGone()) continue;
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
        if (rec.mode != SHADOW_BLOB) {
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
                if (o == obj || !o->castsShadow() || o->isLodVersion()) continue;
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
        const psyqo::Vec3 t = loadCameraRotation(cx, floorY, cz, cameraPosition);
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
        d.objectIndex = rec.gameObjectIndex;
        for (int i = 0; i < 1 + shadowmath::kRimVerts; i++) {
            clampForRasterizer(sxy[i]);
            d.sxy[i] = sxy[i];
        }
    }
    for (int i = 0; i < m_shadowDrawCount; i++) {
        ShadowDraw& d = m_shadowDraws[i];
        d.drawn = drawnVersion(objects, d.objectIndex, m_lods, m_lodCount);
    }
}

void psxsplash::Renderer::renderShadows(OT& ot, Balloc& balloc) {
    m_casterCap = kNoCasterCap;
    for (int di = 0; di < m_shadowDrawCount; di++) {
        const ShadowDraw& d = m_shadowDraws[di];
        if (d.mode != SHADOW_BLOB) {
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
    const BakedBoneMatrix* bones = nullptr;
    for (int si = 0; si < m_skinCount && m_skinSets && m_skinStates; si++) {
        if (m_skinSets[si].gameObjectIndex != d.objectIndex) continue;
        skin = &m_skinSets[si];
        tris = skin->polygons;
        count = skin->polyCount;
        const SkinAnimState& state = m_skinStates[si];
        const BakedBoneMatrix* bonesB;
        uint16_t sf;
        if (!SkinMesh_CurrentFrames(*skin, state, &bones, &bonesB, &sf)) return;
        if (bonesB || SkinPose_Fading(state)) {
            // renderSkinnedObjects's scratch: it is done with it by now.
            SkinPose_Compute(*skin, state, s_lerpedBones);
            bones = s_lerpedBones;
        }
        break;
    }
#endif
    if (tris == nullptr || count == 0) return;  // compactMesh too, polygons' other name
    // All of it or none: a caster that does not fit what is left of the
    // primitive buffer casts nothing this frame. As for the world's own
    // triangles, an eighth stays free for what draws after them.
    // Any triangle may have a cutout texture where a mesh has one.
    const bool masks = m_fog.maskClut4 || m_fog.maskClut8;
    const size_t kTriangleBytes = masks ? sizeof(psyqo::Fragments::SimpleFragment<TexturedTriangle>)
                                        : sizeof(psyqo::Fragments::SimpleFragment<Triangle>);
    static constexpr size_t kBracketBytes = 4 * sizeof(psyqo::Fragments::SimpleFragment<TPage>) +
                                            3 * sizeof(psyqo::Fragments::SimpleFragment<MaskControl>) +
                                            2 * sizeof(psyqo::Fragments::SimpleFragment<Rectangle>);
    const size_t reserve = m_bumpSize >> 3;
    if (balloc.remaining() < size_t(count) * kTriangleBytes + kBracketBytes + reserve) return;

    const bool trail = ScreenFx::get().maskForcedThisFrame();
    const int16_t screenW = currentScreen().width, screenH = currentScreen().height;
    auto tpage = [&](TPageAttr::SemiTrans mode, bool dither, int32_t z) {
        auto& tp = balloc.allocateFragment<TPage>();
        tp.primitive.attr.setDithering(dither);
        tp.primitive.attr.set(mode);
        ot.insert(tp, z);
    };
    auto maskCtl = [&](MaskControl m, int32_t z) {
        auto& f = balloc.allocateFragment<MaskControl>();
        f.primitive = m;
        ot.insert(f, z);
    };
    int16_t minX = 0x7FFF, maxX = -0x7FFF, minY = 0x7FFF, maxY = -0x7FFF;  // what is drawn, on screen
    auto boxRect = [&]() {
        auto& r = balloc.allocateFragment<Rectangle>();
        r.primitive.setColor(psyqo::Color{.r = 0, .g = 0, .b = 0});
        r.primitive.setSemiTrans();
        r.primitive.position = {{.x = minX, .y = minY}};
        r.primitive.size = {{.x = int16_t(maxX - minX + 1), .y = int16_t(maxY - minY + 1)}};
        ot.insert(r, d.bucket);
        return &r.primitive;
    };

    // Inserted in reverse: the last one in a bucket is drawn first. So what
    // ends a bucket's triangles goes in with its first one, what starts them
    // once all are in.
    uint32_t used = 0;
    int32_t bucketOf[2 * shadowmath::kDepthSteps - 1];
    Rectangle* restoreRect = nullptr;
    const psyqo::Color colour = {.r = d.dark, .g = d.dark, .b = d.dark};
    const psyqo::Color maskTint = fogMaskTint(colour);
    // The triangle being drawn: its mask CLUT, 0 when it has no holes, and texture.
    uint16_t mask = 0;
    psyqo::PrimPieces::TPageAttr texture;
    psyqo::PrimPieces::UVCoords uv[3];
    auto look = [&](const Tri& tri) {
        mask = 0;
        if (!(tri.flags & CUTOUT_FLAG)) return;
        const auto mode = tri.tpage.getColorMode();
        mask = mode == TPageAttr::Tex4Bits ? m_fog.maskClut4 : mode == TPageAttr::Tex8Bits ? m_fog.maskClut8 : 0;
        if (!mask) return;
        texture = tri.tpage;
        texture.set(TPageAttr::FullBackSubFullFront);
        uv[0] = tri.uvA; uv[1] = tri.uvB;
        uv[2].u = tri.uvC.u; uv[2].v = tri.uvC.v;
        if (!(tri.flags & ANIM_FLAG)) return;
        for (auto& c : uv) { c.u += obj->uvOffset.u; c.v += obj->uvOffset.v; }
    };
    struct Corner {
        psyqo::Vertex at;
        psyqo::PrimPieces::UVCoords uv;
    };
    auto emit = [&](const Corner& ca, const Corner& cb, const Corner& cc, int32_t minZ, int32_t cut) {
        const psyqo::Vertex &a = ca.at, &b = cb.at, &c = cc.at;
        if (balloc.remaining() < kTriangleBytes + kBracketBytes + reserve) return;
        int step = 0;
        const int32_t z = trail ? d.bucket : shadowmath::depthBucket(d.bucket, cut, minZ, WORLD_DEPTH_MIN, step);
        if (z >= (int32_t)m_otSize) return;
        if (!(used & (1u << step))) {
            used |= 1u << step;
            bucketOf[step] = z;
            tpage(TPageAttr::FullBackAndFullFront, true, z);  // what the fog pass expects, as after a blob
            if (trail) {
                minX = 0, maxX = -1, minY = 0, maxY = -1;
                restoreRect = boxRect();
                minX = 0x7FFF, maxX = -0x7FFF, minY = 0x7FFF, maxY = -0x7FFF;
                maskCtl(MaskControl(MaskControl::ForceSet, MaskControl::Test::No), z);
                tpage(TPageAttr::FullBackAndFullFront, false, z);
            } else {
                maskCtl(MaskControl(MaskControl::FromSource, MaskControl::Test::No), z);
            }
        }
        if (mask) {
            auto& f = balloc.allocateFragment<TexturedTriangle>();
            f.primitive.pointA = a; f.primitive.pointB = b; f.primitive.pointC = c;
            f.primitive.uvA = ca.uv; f.primitive.uvB = cb.uv;
            f.primitive.uvC.u = cc.uv.u; f.primitive.uvC.v = cc.uv.v;
            f.primitive.tpage = texture;
            f.primitive.clutIndex = psyqo::PrimPieces::ClutIndex(mask & 0x3f, mask >> 6);
            f.primitive.setColor(maskTint);
            f.primitive.setSemiTrans();
            ot.insert(f, z);
        } else {
            auto& f = balloc.allocateFragment<Triangle>();
            f.primitive.pointA = a; f.primitive.pointB = b; f.primitive.pointC = c;
            f.primitive.setColor(colour);
            f.primitive.setSemiTrans();
            ot.insert(f, z);
        }
        if (trail) {
            minX = eastl::min(minX, eastl::min(a.x, eastl::min(b.x, c.x)));
            maxX = eastl::max(maxX, eastl::max(a.x, eastl::max(b.x, c.x)));
            minY = eastl::min(minY, eastl::min(a.y, eastl::min(b.y, c.y)));
            maxY = eastl::max(maxY, eastl::max(a.y, eastl::max(b.y, c.y)));
        }
    };

    flatclip::Screen screen;
    screen.h = m_projH;
    screen.ofx = (int32_t)readRaw<Register::OFX, Safe>() >> 16;  // 16.16
    screen.ofy = (int32_t)readRaw<Register::OFY, Safe>() >> 16;
    screen.width = screenW;
    screen.height = screenH;
    // A triangle nearer than besideCut anywhere may be both under the caster and
    // in front of it or beside it.
    const int32_t besideCut = shadowmath::depthCut(d.bucket, 0);
    const bool closed = d.mode == SHADOW_SILHOUETTE_CLOSED;
    // A projected triangle: drawn as the GTE has it when that is exact and the
    // GPU takes it, else clipped from its view positions, which `view` gives.
    auto draw = [&](const psyqo::Vertex p[3], const int32_t sz[3], auto&& view) {
        const int32_t minZ = eastl::min(sz[0], eastl::min(sz[1], sz[2]));
        const int32_t maxZ = eastl::max(sz[0], eastl::max(sz[1], sz[2]));
        const bool cutUp = !trail && minZ < besideCut && maxZ > d.cut;
        bool clip = true;  // to the screen
        if (minZ >= m_nearSZ) {
            if ((p[0].x < 0 && p[1].x < 0 && p[2].x < 0) || (p[0].y < 0 && p[1].y < 0 && p[2].y < 0) ||
                (p[0].x >= screenW && p[1].x >= screenW && p[2].x >= screenW) ||
                (p[0].y >= screenH && p[1].y >= screenH && p[2].y >= screenH))
                return;
            clip = outsideRasterizerRange(p[0]) | outsideRasterizerRange(p[1]) | outsideRasterizerRange(p[2]);
            if (!clip) {
                // Seen edge on, or the back of a closed mesh.
                Kernels::nclip();
                const int32_t area = (int32_t)readRaw<Register::MAC0, Safe>();
                if (area == 0 || (area < 0 && closed)) return;
            }
            if (!cutUp && !clip) {
                emit({p[0], uv[0]}, {p[1], uv[1]}, {p[2], uv[2]}, minZ, besideCut);
                return;
            }
        } else if (maxZ <= 0) {
            return;
        }
        flatclip::Poly whole;
        whole.n = 3;
        view(whole.v);
        for (int k = 0; k < 3; k++) { whole.v[k].u = uv[k].u; whole.v[k].v = uv[k].v; }
        const int32_t nearest = eastl::max(minZ, CLIP_NEAR_Z);
        auto piece = [&](const flatclip::Poly& poly, int32_t from, int32_t cut) {
            int16_t sx[flatclip::kMaxCorners], sy[flatclip::kMaxCorners];
            uint8_t su[flatclip::kMaxCorners], sv[flatclip::kMaxCorners];
            const int n = poly.n < 3 ? 0 : flatclip::project(poly, screen, CLIP_NEAR_Z, clip, sx, sy, su, sv);
            auto corner = [&](int i) { return Corner{{{.x = sx[i], .y = sy[i]}}, {.u = su[i], .v = sv[i]}}; };
            for (int i = 1; i + 1 < n; i++) emit(corner(0), corner(i), corner(i + 1), from, cut);
        };
        if (!cutUp) {
            piece(whole, nearest, besideCut);
            return;
        }
        // Beyond besideCut, nearer than d.cut, and the band between, cut across
        // where the caster ends. Only the band is, so that an edge has the same
        // corners in both of its triangles. The parts overlap by about a pixel
        // instead of meeting: the mask bit keeps that from darkening twice, and
        // a corner on one side of a line would leave holes on the other.
        auto lap = [](int32_t z) { return z - (z >> 6) - 1; };
        flatclip::Poly unused, part, rest;
        flatclip::halves(whole, &flatclip::Point::z, lap(besideCut), unused, part);
        piece(part, eastl::max(nearest, besideCut), besideCut);
        flatclip::halves(whole, &flatclip::Point::z, besideCut, rest, unused);
        flatclip::halves(rest, &flatclip::Point::z, d.cut, part, unused);
        piece(part, nearest, d.cut);
        if (d.cut == besideCut) return;
        const int32_t from = eastl::max(nearest, d.cut);
        flatclip::Poly band, left, middle;
        flatclip::halves(rest, &flatclip::Point::z, lap(d.cut), unused, band);
        flatclip::halves(band, &flatclip::Point::x, d.minX, left, rest);
        flatclip::halves(rest, &flatclip::Point::x, d.maxX, middle, part);
        piece(left, from, besideCut);
        piece(middle, from, d.cut);
        piece(part, from, besideCut);
    };
    auto readView = [](flatclip::Point& v) {
        v.x = (int32_t)readRaw<Register::MAC1, Safe>();
        v.y = (int32_t)readRaw<Register::MAC2, Safe>();
        v.z = (int32_t)readRaw<Register::MAC3, Safe>();
    };

#if PSXSPLASH_FEATURE_SKIN
    if (skin) {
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
            silhouetteTransform(d, worldRot, worldPos, s_composedRots[bi], s_composedTrans[bi]);
        }
        const uint8_t* boneIdx = skin->boneIndices;
        for (int ti = 0; ti < count; ti++) {
            const Tri& tri = tris[ti];
            if (masks) look(tri);
            const psyqo::GTE::PackedVec3* corners[3] = {&tri.v0, &tri.v1, &tri.v2};
            psyqo::Vertex p[3];
            int32_t sz[3];
            auto transform = [&](int k) {
                uint8_t b = boneIdx ? boneIdx[ti * 3 + k] : 0;
                if (b >= boneCount) b = 0;
                writeSafe<PseudoRegister::Rotation>(s_composedRots[b]);
                writeSafe<PseudoRegister::Translation>(s_composedTrans[b]);
                writeSafe<PseudoRegister::V0>(*corners[k]);
            };
            for (int k = 0; k < 3; k++) {
                transform(k);
                Kernels::rtps();
                read<Register::SZ3>(reinterpret_cast<uint32_t*>(&sz[k]));
                read<Register::SXY2>(&p[k].packed);
            }
            draw(p, sz, [&](flatclip::Point v[3]) {
                for (int k = 0; k < 3; k++) {
                    transform(k);
                    Kernels::mvmva<Kernels::MX::RT, Kernels::MV::V0, Kernels::TV::TR>();
                    readView(v[k]);
                }
            });
        }
    } else
#endif
    {
        psyqo::Matrix33 rot;
        psyqo::Vec3 trans;
        const psyqo::Matrix33* drawn = &obj->rotation;
        psyqo::Matrix33 faced;
        if (obj->facing() != facing::OFF) {
            // Column Y of the flattening is the way the shadow falls, reversed.
            psyqo::Matrix33 turn = m_facingTurn[0];
            facing::lightTurn(-d.flat[1], -d.flat[7], &turn.vs[0].x.value);
            composeFacing(obj, turn, &faced);
            drawn = &faced;
        }
        silhouetteTransform(d, *drawn, obj->position, rot, trans);
        const bool compact = obj->isCompact();
        CompactReader reader;
        if (compact) reader.open(obj->compactMesh);
        for (int ti = 0; ti < count; ti++) {
            if (compact) {
                Tri& tri = reader.corners(ti);
                if (masks) {
                    CompactReader::complete(tri);
                    look(tri);
                }
            } else {
                const Tri& tri = tris[ti];
                if (masks) look(tri);
                writeSafe<PseudoRegister::V0>(tri.v0);
                writeSafe<PseudoRegister::V1>(tri.v1);
                writeSafe<PseudoRegister::V2>(tri.v2);
            }
            Kernels::rtpt();
            psyqo::Vertex p[3];
            int32_t sz[3];
            read<Register::SZ1>(reinterpret_cast<uint32_t*>(&sz[0]));
            read<Register::SZ2>(reinterpret_cast<uint32_t*>(&sz[1]));
            read<Register::SZ3>(reinterpret_cast<uint32_t*>(&sz[2]));
            read<Register::SXY0>(&p[0].packed);
            read<Register::SXY1>(&p[1].packed);
            read<Register::SXY2>(&p[2].packed);
            draw(p, sz, [&](flatclip::Point v[3]) {
                Kernels::mvmva<Kernels::MX::RT, Kernels::MV::V0, Kernels::TV::TR>();
                readView(v[0]);
                Kernels::mvmva<Kernels::MX::RT, Kernels::MV::V1, Kernels::TV::TR>();
                readView(v[1]);
                Kernels::mvmva<Kernels::MX::RT, Kernels::MV::V2, Kernels::TV::TR>();
                readView(v[2]);
            });
        }
    }

    for (int step = 0; used != 0; step++, used >>= 1) {
        if (!(used & 1)) continue;
        const int32_t z = bucketOf[step];
        maskCtl(MaskControl(MaskControl::ForceSet, MaskControl::Test::Yes), z);
        tpage(TPageAttr::FullBackSubFullFront, false, z);
    }
    if (restoreRect) {
        minX = eastl::max(minX, int16_t(0)), minY = eastl::max(minY, int16_t(0));
        maxX = eastl::max(eastl::min(maxX, int16_t(screenW - 1)), int16_t(minX - 1));
        maxY = eastl::max(eastl::min(maxY, int16_t(screenH - 1)), int16_t(minY - 1));
        const Rectangle* clear = boxRect();
        restoreRect->position = clear->position;
        restoreRect->size = clear->size;
        maskCtl(MaskControl(MaskControl::FromSource, MaskControl::Test::No), d.bucket);
        tpage(TPageAttr::FullBackAndFullFront, false, d.bucket);
    }
}
#endif
