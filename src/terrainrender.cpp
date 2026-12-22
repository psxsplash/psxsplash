// Heightmap terrain in the renderer: picks the patches around the camera
// (TerrainLod), projects each patch's 25 corners once and draws its 16 quads.

#include "renderer.hh"

#if PSXSPLASH_FEATURE_TERRAIN

#include <psyqo/gte-kernels.hh>
#include <psyqo/gte-registers.hh>
#include <psyqo/primitives/quads.hh>

#include "scratchstack.hh"
#include "triclip.hh"

using namespace psyqo::GTE;

namespace psxsplash {

namespace {

// A projected corner. slow: too near, or too far off the screen, for the GPU
// to be given it as it is.
struct Corner {
    psyqo::Vertex sxy;
    uint16_t sz;
    uint8_t slow;
    uint8_t pad;
};

struct QuadWords {
    uint32_t w[12];
};
struct FlatQuadWords {
    uint32_t w[8];
};

inline uint32_t uvWord(int u, int v) { return (uint32_t)((u & 0xff) | (v & 0xff) << 8); }

}  // namespace

// The terrain's corners all go through one translation: a corner two patches
// share then lands on the same pixel from both. Vertices are 16 bits, so they
// are taken from a point near the camera.
void Renderer::renderTerrains(eastl::vector<GameObject*>& objects, const Frustum& frustum, int32_t fogFarSZ, OT& ot,
                              Balloc& balloc) {
    const int32_t otFar = (int32_t)m_otSize;
    const int32_t farSZ = fogFarSZ > 0 && fogFarSZ < otFar ? fogFarSZ : otFar;
    // TerrainLod::distance is up to an eighth more than the distance.
    const int32_t farDistance = farSZ + (farSZ >> 3);
    const psyqo::Vec3 cam = m_currentCamera->GetPosition();
    for (int i = 0; i < m_terrainCount; i++) {
        const Terrain& t = m_terrains[i];
        GameObject* obj = objects[t.rec->objectIndex];
        if (!obj->isDrawn()) continue;
        const int32_t ox = obj->position.x.value + t.rec->originX, oy = obj->position.y.value;
        const int32_t oz = obj->position.z.value + t.rec->originZ;
        const int32_t camX = cam.x.value - ox, camZ = cam.z.value - oz;

        TerrainLod lod;
        lod.begin(t, camX, cam.y.value - oy, camZ);
        auto visible = [&](int x, int z, int cells) {
            if (lod.distance(x, z, cells) > farDistance) return false;
            BVHNode box;
            box.minX = ox + t.lineX(x);
            box.maxX = ox + t.lineX(x + cells);
            box.minZ = oz + t.lineZ(z);
            box.maxZ = oz + t.lineZ(z + cells);
            int32_t minY = t.rec->minY, maxY = t.rec->maxY;
            if (cells <= kTerrainChunkCells) {
                const TerrainChunk& c = t.chunk(x >> 4, z >> 4);
                minY = c.minY;
                maxY = c.maxY;
            }
            box.minY = oy + minY;
            box.maxY = oy + maxY;
            return frustum.testAABB(box);
        };
        int count, limit = t.rec->quadBudget / (kTerrainPatchQuads * kTerrainPatchQuads);
        if (limit > kMaxTerrainPatches) limit = kMaxTerrainPatches;
        for (;;) {
            count = 0;
            if (lod.walk(visible, [&](const TerrainPatch& p) {
                    if (count == limit) return false;
                    m_terrainPatches[count++] = p;
                    return true;
                }))
                break;
            if (!lod.coarsen()) break;  // the nearest patches stay out: a budget too small for the map
        }
        if (count == 0) continue;

        const int32_t baseX = camX & ~1023, baseZ = camZ & ~1023;
        psyqo::Vec3 at;
        at.x.value = ox + baseX - cam.x.value;
        at.y.value = oy - cam.y.value;
        at.z.value = oz + baseZ - cam.z.value;
        ::clear<Register::TRX, Safe>();
        ::clear<Register::TRY, Safe>();
        ::clear<Register::TRZ, Safe>();
        writeSafe<PseudoRegister::Rotation>(m_currentCamera->GetRotation());
        writeSafe<PseudoRegister::V0>(at);
        Kernels::mvmva<Kernels::MX::RT, Kernels::MV::V0, Kernels::TV::TR>();
        const psyqo::Vec3 translation = readSafe<PseudoRegister::SV>();
        writeSafe<PseudoRegister::Translation>(translation);
#if PSXSPLASH_FEATURE_SHADOWS
        m_casterCap = kNoCasterCap;
#endif
#if PSXSPLASH_FEATURE_LIGHTS
        m_objLights.count = 0;
#endif
#if PSXSPLASH_FEATURE_SHINE
        m_objShine = nullptr;
#endif
        tagObject(t.rec->objectIndex, nullptr, 0);
        m_lost.tris += count * kTerrainPatchQuads * kTerrainPatchQuads * 2;
        onScratchpadStack([&] {
            for (int k = 0; k < count; k++) renderTerrainPatch(t, m_terrainPatches[k], baseX, baseZ, fogFarSZ, ot, balloc);
        });
    }
}

void Renderer::renderTerrainPatch(const Terrain& t, const TerrainPatch& patch, int32_t baseX, int32_t baseZ,
                                  int32_t fogFarSZ, OT& ot, Balloc& balloc) {
    const int level = patch.level, s = 1 << level;
    int32_t vx[5], vz[5];
    for (int k = 0; k < 5; k++) {
        vx[k] = t.lineX(patch.x + (k << level)) - baseX;
        vz[k] = t.lineZ(patch.z + (k << level)) - baseZ;
    }
    // Out of a vertex's 16 bits: farther than any scene draws.
    if (vx[0] < -32768 || vx[4] > 32767 || vz[0] < -32768 || vz[4] > 32767) return;

    int16_t height[25];
    uint8_t colour[25];
    Corner corner[27];
    if (s <= 4) {
        // Inside one chunk, its 17th row and column included.
        const TerrainChunk& c = t.chunk(patch.x >> 4, patch.z >> 4);
        int at = (patch.z & 15) * kTerrainChunkSide + (patch.x & 15);
        for (int z = 0, i = 0; z < 5; z++, at += s * kTerrainChunkSide) {
            for (int x = 0, k = at; x < 5; x++, i++, k += s) {
                height[i] = c.height[k];
                colour[i] = c.colour[k];
            }
        }
    } else {
        for (int z = 0, i = 0; z < 5; z++) {
            for (int x = 0; x < 5; x++, i++) {
                int k;
                const TerrainChunk& c = t.sampleChunk(patch.x + (x << level), patch.z + (z << level), k);
                height[i] = c.height[k];
                colour[i] = c.colour[k];
            }
        }
    }

    const int32_t nearSZ = m_nearSZ;
    {
        int x = 0, z = 0, i = 0;
        auto next = [&](uint32_t& xy, uint32_t& zz) {
            xy = (uint32_t)(uint16_t)vx[x] | (uint32_t)(uint16_t)height[i < 25 ? i : 24] << 16;
            zz = (uint32_t)vz[z];
            i++;
            if (++x == 5 && z < 4) x = 0, z++;
            else if (x == 5) x = 4;
        };
        for (int at = 0; at < 25; at += 3) {
            uint32_t xy0, z0, xy1, z1, xy2, z2;
            next(xy0, z0);
            next(xy1, z1);
            next(xy2, z2);
            write<Register::VXY0, Unsafe>(xy0);
            write<Register::VZ0, Unsafe>(z0);
            write<Register::VXY1, Unsafe>(xy1);
            write<Register::VZ1, Unsafe>(z1);
            write<Register::VXY2, Unsafe>(xy2);
            write<Register::VZ2, Safe>(z2);
            Kernels::rtpt();
            uint32_t sz[3];
            read<Register::SXY0>(&corner[at].sxy.packed);
            read<Register::SXY1>(&corner[at + 1].sxy.packed);
            read<Register::SXY2>(&corner[at + 2].sxy.packed);
            read<Register::SZ1>(&sz[0]);
            read<Register::SZ2>(&sz[1]);
            read<Register::SZ3>(&sz[2]);
            for (int k = 0; k < 3; k++) {
                Corner& c = corner[at + k];
                c.sz = (uint16_t)sz[k];
                c.slow = ((int32_t)sz[k] < nearSZ) | outsideRasterizerRange(c.sxy);
            }
        }
    }

    uint8_t alias[25];
    terrainAliases(patch.coarse, alias);
    const SafeBox& screen = safeBox();
    const int col0 = patch.x >> level, row0 = patch.z >> level;
    const int tileShift = t.rec->tileShift;
    for (int qz = 0; qz < kTerrainPatchQuads; qz++) {
        for (int qx = 0; qx < kTerrainPatchQuads; qx++) {
            const int a = qz * 5 + qx;
            const uint8_t cell = t.cell(patch.x + (qx << level), patch.z + (qz << level), level);
            if (cell & kTerrainCellHole) continue;
            // Corners 0-1-2 and 2-1-3 are the quad's two triangles, wound to
            // face up.
            int g[4];
            const int ia = alias[a], ib = alias[a + 1], ic = alias[a + 5], id = alias[a + 6];
            const bool ad = terrainFoldedCorner(alias, a) ||
                            terrain::splitsAD(height[ia], height[ib], height[ic], height[id], col0 + qx, row0 + qz);
            if (ad) g[0] = 5, g[1] = 6, g[2] = 0, g[3] = 1;
            else g[0] = 0, g[1] = 5, g[2] = 1, g[3] = 6;
            const int i0 = alias[a + g[0]], i1 = alias[a + g[1]], i2 = alias[a + g[2]], i3 = alias[a + g[3]];
            const Corner &c0 = corner[i0], &c1 = corner[i1], &c2 = corner[i2], &c3 = corner[i3];

            int32_t maxZ = c0.sz, minZ = c0.sz;
            for (const Corner* c : {&c1, &c2, &c3}) {
                if (c->sz > maxZ) maxZ = c->sz;
                if (c->sz < minZ) minZ = c->sz;
            }
            if (maxZ == 0 || minZ >= (int32_t)m_otSize) continue;
            if (fogFarSZ > 0 && minZ > fogFarSZ) continue;

            const TerrainLayer& layer = t.layers[(cell & kTerrainCellLayer) < t.rec->layerCount ? cell & kTerrainCellLayer : 0];
            const uint32_t* colours = reinterpret_cast<const uint32_t*>(t.data + layer.coloursOffset);
            const uint32_t rgb0 = colours[colour[i0]], rgb1 = colours[colour[i1]], rgb2 = colours[colour[i2]], rgb3 = colours[colour[i3]];
            uint32_t uv[4] = {0, 0, 0, 0};
            if (layer.textured) {
                const TerrainUv& tu = layer.uv[level];
                const TerrainSpan u = terrainSpan(tu.u, tu.du, col0 + qx, level, tileShift);
                const TerrainSpan v = terrainSpan(tu.v, tu.dv, row0 + qz, level, tileShift);
                // By the quad's own corner, not where a coarse side moved it:
                // that may lie on another copy of the texture.
                for (int k = 0; k < 4; k++) uv[k] = uvWord(g[k] & 1 ? (g[k] == 5 ? u.lo : u.hi) : (g[k] == 6 ? u.hi : u.lo), g[k] >= 5 ? v.hi : v.lo);
            }

            const bool slow = c0.slow | c1.slow | c2.slow | c3.slow;
            if (!slow) {
                if ((c0.sxy.x < screen.minX) & (c1.sxy.x < screen.minX) & (c2.sxy.x < screen.minX) & (c3.sxy.x < screen.minX)) continue;
                write<Register::SXY0, Unsafe>(c0.sxy.packed);
                write<Register::SXY1, Unsafe>(c1.sxy.packed);
                write<Register::SXY2, Safe>(c2.sxy.packed);
                Kernels::nclip();
                int32_t front0, front1;
                read<Register::MAC0>(reinterpret_cast<uint32_t*>(&front0));
                write<Register::SXY0, Unsafe>(c2.sxy.packed);
                write<Register::SXY2, Safe>(c3.sxy.packed);
                Kernels::nclip();
                read<Register::MAC0>(reinterpret_cast<uint32_t*>(&front1));
                if (front0 <= 0 && front1 <= 0) continue;
                // A side folded onto a coarse edge has no area and may stay.
                if (front0 >= 0 && front1 >= 0 && maxZ <= m_fadeStartSZ) {
                    if (balloc.remaining() < sizeof(psyqo::Fragments::SimpleFragment<QuadWords>) + sizeof(CaptureTagWords) + (m_bumpSize >> 3)) {
                        m_lost.full += 2;
                        continue;
                    }
                    if (maxZ > m_peakZ) m_peakZ = maxZ;
                    const int32_t zIndex = maxZ < WORLD_DEPTH_MIN ? WORLD_DEPTH_MIN : maxZ;
                    if (layer.textured) {
                        auto& p = balloc.allocateFragment<QuadWords>();
                        uint32_t* w = p.primitive.w;
                        w[0] = 0x3c000000 | rgb0; w[1] = c0.sxy.packed; w[2] = uv[0] | (uint32_t)layer.clut << 16;
                        w[3] = rgb1; w[4] = c1.sxy.packed; w[5] = uv[1] | (uint32_t)layer.tpage << 16;
                        w[6] = rgb2; w[7] = c2.sxy.packed; w[8] = uv[2];
                        w[9] = rgb3; w[10] = c3.sxy.packed; w[11] = uv[3];
                        ot.insert(p, zIndex);
                    } else {
                        auto& p = balloc.allocateFragment<FlatQuadWords>();
                        uint32_t* w = p.primitive.w;
                        w[0] = 0x38000000 | rgb0; w[1] = c0.sxy.packed; w[2] = rgb1; w[3] = c1.sxy.packed;
                        w[4] = rgb2; w[5] = c2.sxy.packed; w[6] = rgb3; w[7] = c3.sxy.packed;
                        ot.insert(p, zIndex);
                    }
                    continue;
                }
            }

            // Near the camera, across the edge of what the GPU takes, or in
            // the fog: as two triangles, which clip, split and fade.
            offScratchpad([&] {
                const int ids[4] = {i0, i1, i2, i3};
                const uint32_t rgb[4] = {rgb0, rgb1, rgb2, rgb3};
                Tri tri;
                __builtin_memset(&tri, 0, sizeof(tri));
                const uint16_t tpage = layer.textured ? layer.tpage : UNTEXTURED_TPAGE;
                __builtin_memcpy(&tri.tpage, &tpage, 2);
                tri.clutX = layer.clut & 0x3f;
                tri.clutY = layer.clut >> 6;
                auto set = [&](psyqo::GTE::PackedVec3& v, psyqo::Color& c, uint8_t& u, uint8_t& w, int k) {
                    v.x.value = (int16_t)vx[ids[k] % 5];
                    v.y.value = height[ids[k]];
                    v.z.value = (int16_t)vz[ids[k] / 5];
                    c.packed = rgb[k];
                    u = (uint8_t)uv[k];
                    w = (uint8_t)(uv[k] >> 8);
                };
                for (int half = 0; half < 2; half++) {
                    const int k0 = half ? 2 : 0, k1 = 1, k2 = half ? 3 : 2;
                    if (ids[k0] == ids[k1] || ids[k1] == ids[k2] || ids[k0] == ids[k2]) continue;
                    set(tri.v0, tri.colorA, tri.uvA.u, tri.uvA.v, k0);
                    set(tri.v1, tri.colorB, tri.uvB.u, tri.uvB.v, k1);
                    set(tri.v2, tri.colorC, tri.uvC.u, tri.uvC.v, k2);
                    processTriangle(tri, fogFarSZ, ot, balloc);
                }
            });
        }
    }
}

}  // namespace psxsplash

#endif
