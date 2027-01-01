#include "../math/gtemath.hh"
#include "../mesh/skinmesh.hh"
#include "emittriangle.hh"

#include <psyqo/gte-math.hh>
#include <psyqo/soft-math.hh>

// ============================================================================
// Skinned mesh rendering - per-vertex bone transforms via rtps()
// ============================================================================

psyqo::Matrix33 psxsplash::Renderer::s_composedRots[SKINMESH_MAX_BONES];
psyqo::Vec3 psxsplash::Renderer::s_composedTrans[SKINMESH_MAX_BONES];
psxsplash::BakedBoneMatrix psxsplash::Renderer::s_lerpedBones[SKINMESH_MAX_BONES];

void psxsplash::Renderer::renderSkinnedObjects(
    eastl::vector<GameObject*>& objects,
    const psyqo::Vec3& cameraPosition,
    int32_t fogFarSZ,
    OT& ot,
    Balloc& balloc,
    const Frustum* frustum) {

    if (!m_skinSets || !m_skinStates || m_skinCount == 0) return;

#if PSXSPLASH_FEATURE_LIGHTS
    // Skinned meshes take no point lights; the shared leaf would apply the
    // last static object's.
    m_objLit = false;
#endif
#if PSXSPLASH_FEATURE_SHINE
    // Nor shine (out of scope for skinned meshes): no stale record either.
    m_objShine = nullptr;
#endif
    // A triangle with a corner nearer than this goes to processTriangle: the
    // GTE's divide overflow bound, or the affine-warp split's reach.
    const int32_t nearOrSplitZ = eastl::max(m_nearSZ, m_splitZ);
    psyqo::Matrix33 identity = {};
    identity.vs[0].x.value = identity.vs[1].y.value = identity.vs[2].z.value = 4096;

    psyqo::Matrix33* composedRots = s_composedRots;
    psyqo::Vec3* composedTrans = s_composedTrans;
    BakedBoneMatrix* lerpedBones = s_lerpedBones;

    for (int si = 0; si < m_skinCount; si++) {
        const SkinAnimSet& animSet = m_skinSets[si];
        const SkinAnimState& animState = m_skinStates[si];

        if (animSet.gameObjectIndex >= objects.size()) continue;
        GameObject* obj = objects[animSet.gameObjectIndex];
        if (!obj->isDrawn()) continue;
        if (animSet.clipCount == 0) continue;
        if (inHiddenRoom(obj)) continue;
#if PSXSPLASH_FEATURE_SHADOWS
        setCasterCap(obj);
#endif

        // Frustum cull using object AABB
        if (frustum) {
            BVHNode objBox;
            objBox.minX = obj->aabbMinX; objBox.minY = obj->aabbMinY; objBox.minZ = obj->aabbMinZ;
            objBox.maxX = obj->aabbMaxX; objBox.maxY = obj->aabbMaxY; objBox.maxZ = obj->aabbMaxZ;
            if (!frustum->testAABB(objBox)) continue;
        }
        // The skin owns the object's triangle list (taken at init, same order).
        tagObject(animSet.gameObjectIndex, animSet.polygons, animSet.polyCount);

        const BakedBoneMatrix* boneMatricesA;
        const BakedBoneMatrix* boneMatricesB;
        uint16_t sf;
        if (!SkinMesh_CurrentFrames(animSet, animState, &boneMatricesA, &boneMatricesB, &sf)) continue;
        const BakedBoneMatrix* boneMatrices = boneMatricesA;

        // Interpolate between frames and/or crossfade from the previous clip.
        // A single baked frame with no fade is drawn in place (zero copy).
        if (boneMatricesB || SkinPose_Fading(animState)) {
            SkinPose_Compute(animSet, animState, lerpedBones);
            boneMatrices = lerpedBones;
        }

        // Compose camera x object rotation. Reversed arguments, see setupObjectTransform.
        psyqo::Matrix33 camObjRot;
        psyqo::GteMath::multiplyMatrix33(obj->rotation, m_currentCamera->GetRotation(), &camObjRot);

        // Compute camera-space object position
        ::clear<Register::TRX, Safe>();
        ::clear<Register::TRY, Safe>();
        ::clear<Register::TRZ, Safe>();
        writeSafe<PseudoRegister::Rotation>(m_currentCamera->GetRotation());
        writeSafe<PseudoRegister::V0>(obj->position);
        Kernels::mvmva<Kernels::MX::RT, Kernels::MV::V0, Kernels::TV::TR>();
        psyqo::Vec3 objCamPos = readSafe<PseudoRegister::SV>();
        objCamPos.x += cameraPosition.x;
        objCamPos.y += cameraPosition.y;
        objCamPos.z += cameraPosition.z;

        // Pre-compose per-bone rotation matrices and translations
        for (int bi = 0; bi < animSet.boneCount && bi < SKINMESH_MAX_BONES; bi++) {
            const BakedBoneMatrix& bm = boneMatrices[bi];

            psyqo::Matrix33 boneRot;
            boneRot.vs[0].x.value = bm.r[0]; boneRot.vs[0].y.value = bm.r[1]; boneRot.vs[0].z.value = bm.r[2];
            boneRot.vs[1].x.value = bm.r[3]; boneRot.vs[1].y.value = bm.r[4]; boneRot.vs[1].z.value = bm.r[5];
            boneRot.vs[2].x.value = bm.r[6]; boneRot.vs[2].y.value = bm.r[7]; boneRot.vs[2].z.value = bm.r[8];

            // composedRots[bi] = camObjRot x boneRot. Reversed arguments, see above.
            psyqo::GteMath::multiplyMatrix33(boneRot, camObjRot, &composedRots[bi]);

            // composedTrans[bi] = objCamPos + camObjRot x boneTrans
            psyqo::Vec3 boneTrans;
            boneTrans.x.value = bm.t[0]; boneTrans.y.value = bm.t[1]; boneTrans.z.value = bm.t[2];

            writeSafe<PseudoRegister::Rotation>(camObjRot);
            ::clear<Register::TRX, Safe>();
            ::clear<Register::TRY, Safe>();
            ::clear<Register::TRZ, Safe>();
            writeSafe<PseudoRegister::V0>(boneTrans);
            Kernels::mvmva<Kernels::MX::RT, Kernels::MV::V0, Kernels::TV::TR>();
            psyqo::Vec3 rotatedTrans = readSafe<PseudoRegister::SV>();

            composedTrans[bi].x.value = objCamPos.x.value + rotatedTrans.x.value;
            composedTrans[bi].y.value = objCamPos.y.value + rotatedTrans.y.value;
            composedTrans[bi].z.value = objCamPos.z.value + rotatedTrans.z.value;
        }

        const uint8_t* boneIdx = animSet.boneIndices;
        RENDER_LOST(m_lost.tris += animSet.polyCount);
        for (int ti = 0; ti < animSet.polyCount; ti++) {
            Tri& tri = animSet.polygons[ti];

            uint8_t bA = boneIdx ? boneIdx[ti * 3 + 0] : 0;
            uint8_t bB = boneIdx ? boneIdx[ti * 3 + 1] : 0;
            uint8_t bC = boneIdx ? boneIdx[ti * 3 + 2] : 0;
            if (bA >= animSet.boneCount) bA = 0;
            if (bB >= animSet.boneCount) bB = 0;
            if (bC >= animSet.boneCount) bC = 0;

            // Per-vertex rtps (3 calls instead of rtpt) due to different bone matrices
            psyqo::Vertex projected[3];
            uint32_t szRaw[3];
            const uint8_t bones[3] = {bA, bB, bC};
            const psyqo::GTE::PackedVec3* corners[3] = {&tri.v0, &tri.v1, &tri.v2};
            for (int k = 0; k < 3; k++) {
                writeSafe<PseudoRegister::Rotation>(composedRots[bones[k]]);
                writeSafe<PseudoRegister::Translation>(composedTrans[bones[k]]);
                writeSafe<PseudoRegister::V0>(*corners[k]);
                Kernels::rtps();
                read<Register::SZ3>(&szRaw[k]);
                read<Register::SXY2>(&projected[k].packed);
            }

            int32_t sz0 = (int32_t)szRaw[0], sz1 = (int32_t)szRaw[1], sz2 = (int32_t)szRaw[2];

            // All behind camera -> invisible
            if (sz0 <= 0 && sz1 <= 0 && sz2 <= 0) continue;
            // Beyond fog wall -> invisible
            if (fogFarSZ > 0 && sz0 > fogFarSZ && sz1 > fogFarSZ && sz2 > fogFarSZ) continue;

            const int32_t minZ = eastl::min(eastl::min(sz0, sz1), sz2);
            // A corner nearer than H/2 (where the GTE's SXY is wrong), an edge
            // the affine-warp split may take, or a corner off the rasterizer's
            // safe box: the static path's clipper and splitter handle it. They
            // take a triangle under one matrix, so this one is restated in view
            // space: RT the identity, TR the first corner's view position, the
            // corners their offsets from it. RTPT then gives each corner the
            // same MAC1-3, SZ and SXY its own bone's RTPS did.
            if ((minZ < nearOrSplitZ) | outsideRasterizerRange(projected[0]) | outsideRasterizerRange(projected[1]) |
                outsideRasterizerRange(projected[2])) {
                // Each corner's view position, RT*V + TR of its own bone,
                // unsaturated: the MAC1-3 its RTPS computed, again (read here
                // and not after each RTPS, so the other triangles pay nothing).
                int32_t view[3][3];
                for (int k = 0; k < 3; k++) {
                    writeSafe<PseudoRegister::Rotation>(composedRots[bones[k]]);
                    writeSafe<PseudoRegister::Translation>(composedTrans[bones[k]]);
                    writeSafe<PseudoRegister::V0>(*corners[k]);
                    Kernels::mvmva<Kernels::MX::RT, Kernels::MV::V0, Kernels::TV::TR>();
                    view[k][0] = (int32_t)readRaw<Register::MAC1, Safe>();
                    view[k][1] = (int32_t)readRaw<Register::MAC2, Safe>();
                    view[k][2] = (int32_t)readRaw<Register::MAC3, Safe>();
                }
                int16_t d[3][3];
                bool fits = true;
                for (int k = 0; k < 3; k++) {
                    for (int a = 0; a < 3; a++) {
                        const int32_t v = view[k][a] - view[0][a];
                        fits &= v >= -0x8000 && v < 0x8000;
                        d[k][a] = (int16_t)v;
                    }
                }
                // An edge longer than 16 bits in view space, which a skinned
                // triangle never has unless its bones tear it apart: dropped.
                if (!fits) {
                    RENDER_LOST(m_lost.skinNear++);
                    continue;
                }
                // Restated in place and put back after, not copied: a fourth
                // Tri copy made GCC outline Tri's copy constructor, a call per
                // piece in clipTriangle and per child in splitTriangle (the
                // courtyard, with no skinned mesh, 280 us a frame slower).
                const psyqo::GTE::PackedVec3 m0 = tri.v0, m1 = tri.v1, m2 = tri.v2;
                const uint16_t flags = tri.flags;
                psyqo::GTE::PackedVec3* out[3] = {&tri.v0, &tri.v1, &tri.v2};
                for (int k = 0; k < 3; k++) {
                    out[k]->x.value = d[k][0];
                    out[k]->y.value = d[k][1];
                    out[k]->z.value = d[k][2];
                }
                // Skinned triangles always took the object's UV offset.
                tri.flags = flags | ANIM_FLAG;
                writeSafe<PseudoRegister::Rotation>(identity);
                psyqo::Vec3 tr;
                tr.x.value = view[0][0]; tr.y.value = view[0][1]; tr.z.value = view[0][2];
                writeSafe<PseudoRegister::Translation>(tr);
                processTriangle(tri, fogFarSZ, ot, balloc, obj->uvOffset);
                tri.v0 = m0; tri.v1 = m1; tri.v2 = m2;
                tri.flags = flags;
                continue;
            }

            // Wholly past H/2 and inside the safe box: what processTriangle
            // does with such a triangle, on the RTPS output already here.
            int32_t zIndex = eastl::max(eastl::max(sz0, sz1), sz2);
            if (zIndex > m_peakZ) m_peakZ = zIndex;
            // Past the table entirely -> dropped; straddling it -> the insert clamps it to the last bucket.
            if (minZ >= (int32_t)m_otSize) {
                RENDER_LOST(m_lost.ot++);
                continue;
            }
#if PSXSPLASH_FEATURE_SHADOWS
            if (zIndex > m_casterCap) zIndex = m_casterCap;
#endif
            if (zIndex < WORLD_DEPTH_MIN) zIndex = WORLD_DEPTH_MIN;

            // Off-screen reject
            if (isCompletelyOutside(projected[0], projected[1], projected[2])) continue;

            // Backface cull (SXY FIFO holds A,B,C after 3 sequential rtps calls)
            Kernels::nclip();
            int32_t mac0 = 0;
            read<Register::MAC0>(reinterpret_cast<uint32_t*>(&mac0));
            if (mac0 <= 0) continue;

            const int32_t sz[3] = {sz0, sz1, sz2};
            emitTriangle(tri, projected[0], projected[1], projected[2], sz, zIndex, fogFarSZ, ot, balloc, obj->uvOffset);
        }
    }
}
