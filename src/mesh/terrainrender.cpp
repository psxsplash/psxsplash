// Heightmap terrain in the renderer: picks the patches around the camera
// (TerrainLod), projects each patch's 25 corners once and draws its 16 quads.

// The per-quad loop is what terrain costs: speed over size here.
#pragma GCC optimize("O2")

#include "../render/renderer.hh"

#if PSXSPLASH_FEATURE_TERRAIN

#include <psyqo/gte-kernels.hh>
#include <psyqo/gte-registers.hh>
#include <psyqo/primitives/quads.hh>

#include "../render/scratchstack.hh"
#include "../render/triclip.hh"

using namespace psyqo::GTE;

namespace psxsplash {

namespace {

// A projected corner. The top byte of rgb, which the GPU ignores in all but a
// primitive's first word, says which side of the screen it is past; kSlow,
// that the GTE could not project it exactly; and kWide, that a polygon with
// it may be larger than the GPU draws.
struct Corner {
    uint32_t rgb;
    psyqo::Vertex sxy;
    uint16_t sz;
    int16_t height;
};
constexpr uint32_t kPastLeft = 1u << 24, kPastRight = 2u << 24, kPastTop = 4u << 24, kPastBottom = 8u << 24;
constexpr uint32_t kPastAny = 15u << 24;
constexpr uint32_t kSlow = 0x80u << 24, kWide = 0x40u << 24;
constexpr uint32_t kFades = 0x10u << 24;  // in the fog or the edge fade

// A colour times k / 256.
inline uint32_t scaled(uint32_t rgb, uint32_t k) {
    return (((rgb & 0xff00ff) * k >> 8) & 0xff00ff) | (((rgb & 0xff00) * k >> 8) & 0xff00);
}

// Whether the GPU draws a polygon with these corners: it drops one that spans
// more than 1023 x 511 pixels.
inline bool fitsGpu(const Corner& a, const Corner& b, const Corner& c, const Corner& d) {
    int32_t x0 = a.sxy.x, x1 = x0, y0 = a.sxy.y, y1 = y0;
    for (const Corner* k : {&b, &c, &d}) {
        if (k->sxy.x < x0) x0 = k->sxy.x;
        if (k->sxy.x > x1) x1 = k->sxy.x;
        if (k->sxy.y < y0) y0 = k->sxy.y;
        if (k->sxy.y > y1) y1 = k->sxy.y;
    }
    return x1 - x0 < 1024 && y1 - y0 < 512;
}

struct QuadWords {
    QuadWords() {}
    uint32_t w[12];
};
// Fog over a textured quad: added to it, in the blend its page word leaves.
struct FogQuadWords {
    FogQuadWords() {}
    uint32_t w[8];
};
struct FlatQuadWords {
    FlatQuadWords() {}
    uint32_t w[8];
};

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
            // At the least detail the whole view is still drawn: a hole costs
            // more than the frame time.
            if (lod.coarsen()) continue;
            if (limit == kMaxTerrainPatches) break;
            limit = kMaxTerrainPatches;
        }
        if (count == 0) continue;

        const int32_t baseX = camX & ~1023, baseZ = camZ & ~1023;
        psyqo::Vec3 at;
        at.x.value = ox + baseX - cam.x.value;
        // The vertical distance in two parts: it can be past a GTE vector's 16 bits.
        const int32_t down = oy - cam.y.value;
        at.y.value = down >> 1;
        at.z.value = oz + baseZ - cam.z.value;
        ::clear<Register::TRX, Safe>();
        ::clear<Register::TRY, Safe>();
        ::clear<Register::TRZ, Safe>();
        writeSafe<PseudoRegister::Rotation>(m_currentCamera->GetRotation());
        writeSafe<PseudoRegister::V0>(at);
        Kernels::mvmva<Kernels::MX::RT, Kernels::MV::V0, Kernels::TV::TR>();
        psyqo::Vec3 translation = readSafe<PseudoRegister::SV>();
        at.x.value = 0;
        at.y.value = down - (down >> 1);
        at.z.value = 0;
        writeSafe<PseudoRegister::V0>(at);
        Kernels::mvmva<Kernels::MX::RT, Kernels::MV::V0, Kernels::TV::TR>();
        const psyqo::Vec3 rest = readSafe<PseudoRegister::SV>();
        translation.x += rest.x;
        translation.y += rest.y;
        translation.z += rest.z;
        writeSafe<PseudoRegister::Translation>(translation);
#if PSXSPLASH_FEATURE_SHADOWS
        m_casterCap = kNoCasterCap;
#endif
#if PSXSPLASH_FEATURE_LIGHTS
        m_objLit = false;
#endif
#if PSXSPLASH_FEATURE_SHINE
        m_objShine = nullptr;
#endif
        tagObject(t.rec->objectIndex, nullptr, 0);
        m_lost.tris += count * kTerrainPatchQuads * kTerrainPatchQuads * 2;
        onScratchpadStack([&] {
            for (int k = 0; k < count; k++) renderTerrainPatch(t, m_terrainPatches[k], baseX, baseZ, obj->uvOffset, fogFarSZ, ot, balloc);
        });
    }
}

void Renderer::renderTerrainPatch(const Terrain& t, const TerrainPatch& patch, int32_t baseX, int32_t baseZ,
                                  psyqo::PrimPieces::UVCoords scroll, int32_t fogFarSZ, OT& ot, Balloc& balloc) {
    const int level = patch.level;
    int32_t vx[5], vz[5];
    for (int k = 0; k < 5; k++) {
        vx[k] = t.lineX(patch.x + (k << level)) - baseX;
        vz[k] = t.lineZ(patch.z + (k << level)) - baseZ;
    }
    // Out of a vertex's 16 bits: farther than any scene draws.
    if (vx[0] < -32768 || vx[4] > 32767 || vz[0] < -32768 || vz[4] > 32767) return;

    Corner corner[26];
    // Every textured layer draws the samples' own colours.
    const uint32_t* const colours = reinterpret_cast<const uint32_t*>(t.data + t.layers[0].coloursOffset);
    uint8_t shade[25];
    if (level <= 2) {
        // Inside one chunk, its 17th row and column included.
        const TerrainChunk& c = t.chunk(patch.x >> 4, patch.z >> 4);
        const int step = 1 << level;
        int at = (patch.z & 15) * kTerrainChunkSide + (patch.x & 15);
        for (int z = 0, i = 0; z < 5; z++, at += (kTerrainChunkSide << level) - 5 * step) {
            for (int x = 0; x < 5; x++, i++, at += step) {
                corner[i].height = c.height[at];
                shade[i] = c.colour[at];
            }
        }
    } else {
        for (int z = 0, i = 0; z < 5; z++) {
            for (int x = 0; x < 5; x++, i++) {
                int k;
                const TerrainChunk& c = t.sampleChunk(patch.x + (x << level), patch.z + (z << level), k);
                corner[i].height = c.height[k];
                shade[i] = c.colour[k];
            }
        }
    }

    // Project the rows, and note for each corner which side of the screen it
    // is past and whether the GPU could not take it.
    const int32_t nearSZ = m_nearSZ;
    const ScreenMode& mode = currentScreen();
    const int32_t width = mode.width, height = mode.height;
    uint32_t farthest = 0;
    auto finish = [&](Corner& c, uint32_t sz, uint32_t rgb) {
        c.sz = (uint16_t)sz;
        const int32_t x = c.sxy.x, y = c.sxy.y;
        if (x < 0) rgb |= kPastLeft;
        else if (x > width) rgb |= kPastRight;
        if (y < 0) rgb |= kPastTop;
        else if (y > height) rgb |= kPastBottom;
        if (outsideRasterizerRange(c.sxy)) rgb |= gteSaturated(c.sxy) ? kSlow | kWide : kWide;
        if ((int32_t)sz < nearSZ) rgb |= kSlow;
        if (sz > farthest) farthest = sz;
        c.rgb = rgb;
    };
    Corner* c = corner;
    const uint8_t* sh = shade;
    for (int z = 0; z < 5; z++, c += 5, sh += 5) {
        const uint32_t zz = (uint32_t)vz[z];
        uint32_t sz0, sz1, sz2;
        write<Register::VXY0, Unsafe>((uint32_t)(uint16_t)vx[0] | (uint32_t)(uint16_t)c[0].height << 16);
        write<Register::VXY1, Unsafe>((uint32_t)(uint16_t)vx[1] | (uint32_t)(uint16_t)c[1].height << 16);
        write<Register::VXY2, Unsafe>((uint32_t)(uint16_t)vx[2] | (uint32_t)(uint16_t)c[2].height << 16);
        write<Register::VZ0, Unsafe>(zz);
        write<Register::VZ1, Unsafe>(zz);
        write<Register::VZ2, Safe>(zz);
        Kernels::rtpt();
        read<Register::SXY0>(&c[0].sxy.packed);
        read<Register::SXY1>(&c[1].sxy.packed);
        read<Register::SXY2>(&c[2].sxy.packed);
        read<Register::SZ1>(&sz0);
        read<Register::SZ2>(&sz1);
        read<Register::SZ3>(&sz2);
        write<Register::VXY0, Unsafe>((uint32_t)(uint16_t)vx[3] | (uint32_t)(uint16_t)c[3].height << 16);
        write<Register::VXY1, Safe>((uint32_t)(uint16_t)vx[4] | (uint32_t)(uint16_t)c[4].height << 16);
        Kernels::rtpt();
        finish(c[0], sz0, colours[sh[0]]);
        finish(c[1], sz1, colours[sh[1]]);
        finish(c[2], sz2, colours[sh[2]]);
        read<Register::SXY0>(&c[3].sxy.packed);
        read<Register::SXY1>(&c[4].sxy.packed);
        read<Register::SZ1>(&sz0);
        read<Register::SZ2>(&sz1);
        finish(c[3], sz0, colours[sh[3]]);
        finish(c[4], sz1, colours[sh[4]]);
    }

    // The fog each corner has over it; its own colour is darkened by as much.
    uint32_t fog[25];
    const int32_t fadeStart = m_fadeStartSZ;
    if ((int32_t)farthest > fadeStart) {
        const int32_t edgeSZ = m_edgeSZ;
        const uint32_t fogColour = m_fog.color.packed & 0xffffff;
        for (int k = 0; k < 25; k++) {
            const int32_t sz = corner[k].sz;
            fog[k] = 0;
            if (sz <= fadeStart) continue;
            const uint32_t ir = (uint32_t)fade::vertexIR(sz, fogFarSZ, edgeSZ) >> 4;
            fog[k] = scaled(fogColour, ir);
            corner[k].rgb = (corner[k].rgb & 0xff000000) | kFades | scaled(corner[k].rgb, 256 - ir);
        }
    }

    // On a coarse side the odd corners are the even ones before them.
    const uint8_t coarse = patch.coarse;
    if (coarse) {
        uint8_t alias[25];
        terrainAliases(coarse, alias);
        for (int k = 0; k < 25; k++) {
            if (alias[k] != k) corner[k] = corner[alias[k]], shade[k] = shade[alias[k]], fog[k] = fog[alias[k]];
        }
    }
    const int folded = terrainFoldedQuad(coarse);

    // The layers of the patch's quads, a nibble each: four rows of four.
    const int side = kTerrainChunkCells >> level;
    const int col0 = patch.x >> level, row0 = patch.z >> level;
    const int tileShift = t.rec->tileShift;
    // More than the rest of the frame needs, and all the patch can take.
    const bool room = balloc.remaining() > 16 * (sizeof(psyqo::Fragments::SimpleFragment<QuadWords>) + sizeof(psyqo::Fragments::SimpleFragment<FogQuadWords>) + 2 * sizeof(CaptureTagWords)) + (m_bumpSize >> 3);
    if (!room) {
        m_lost.full += 32;
        return;
    }
    int lastLayer = -1;
    const TerrainLayer* layer = nullptr;
    int16_t us[8], vs[8];  // each column's and row's low and high side
    const int32_t otSize = (int32_t)m_otSize;
    const int32_t farSZ = fogFarSZ > 0 ? fogFarSZ : 0x7fffffff;
    int quad = 0;
    for (int qz = 0; qz < kTerrainPatchQuads; qz++) {
        const Corner* a = &corner[qz * 5];
        const uint8_t* cells = nullptr;
        int nibble = 0;
        if (level <= 2) {
            static constexpr uint8_t kLevelStart[3] = {0, 128, 160};
            const TerrainChunk& ch = t.chunk(patch.x >> 4, patch.z >> 4);
            nibble = (((patch.z & 15) >> level) + qz) * side + ((patch.x & 15) >> level);
            cells = &ch.layers[kLevelStart[level]];
        }
        for (int qx = 0; qx < kTerrainPatchQuads; qx++, a++, quad++) {
            uint8_t cell;
            if (cells) {
                const uint8_t both = cells[nibble >> 1];
                cell = nibble & 1 ? both >> 4 : both & 0xf;
                nibble++;
            } else {
                cell = t.cell(patch.x + (qx << level), patch.z + (qz << level), level);
            }
            const Corner &b = a[1], &d = a[6];
            const Corner& c2 = a[5];
            const uint32_t past = a->rgb & b.rgb & c2.rgb & d.rgb;
            if (past & kPastAny) continue;
            int32_t maxZ = a->sz, minZ = maxZ;
            if (b.sz > maxZ) maxZ = b.sz;
            else if (b.sz < minZ) minZ = b.sz;
            if (c2.sz > maxZ) maxZ = c2.sz;
            else if (c2.sz < minZ) minZ = c2.sz;
            if (d.sz > maxZ) maxZ = d.sz;
            else if (d.sz < minZ) minZ = d.sz;
            if (maxZ == 0 || minZ >= otSize || minZ > farSZ) continue;
            if (cell != lastLayer) {
                if (cell & kTerrainCellHole) continue;
                lastLayer = cell;
                layer = &t.layers[cell < t.rec->layerCount ? cell : 0];
                if (layer->flags & kTerrainLayerTextured) {
                    const TerrainUv& tu = layer->uv[level];
                    const bool moves = layer->flags & kTerrainLayerScrolls;
                    const int du = moves ? scroll.u : 0, dv = moves ? scroll.v : 0;
                    for (int k = 0; k < 4; k++) {
                        const TerrainSpan u = terrainSpan(tu.u, tu.du, col0 + k, level, tileShift);
                        const TerrainSpan v = terrainSpan(tu.v, tu.dv, row0 + k, level, tileShift);
                        us[2 * k] = (u.lo + du) & 0xff, us[2 * k + 1] = (u.hi + du) & 0xff;
                        vs[2 * k] = (v.lo + dv) << 8, vs[2 * k + 1] = (v.hi + dv) << 8;
                    }
                }
            }
            // Corners 0-1-2 and 2-1-3 are the quad's two triangles, wound to
            // face up: c, d, a, b when it splits along a-d, else a, c, b, d.
            const bool ad = quad == folded || terrain::splitsAD(a->height, b.height, c2.height, d.height, col0 + qx, row0 + qz);
            const Corner &p0 = ad ? c2 : *a, &p1 = ad ? d : c2, &p2 = ad ? *a : b, &p3 = ad ? b : d;
            const uint32_t any = a->rgb | b.rgb | c2.rgb | d.rgb;
            // Fog is a quad over the quad on a texture without holes.
            const bool faded = maxZ > fadeStart;
            const bool simple = !faded || (layer->flags & (kTerrainLayerTextured | kTerrainLayerCutout)) == kTerrainLayerTextured;
            if (!(any & kSlow) && simple && (!(any & kWide) || fitsGpu(*a, b, c2, d))) {
                write<Register::SXY0, Unsafe>(p0.sxy.packed);
                write<Register::SXY1, Unsafe>(p1.sxy.packed);
                write<Register::SXY2, Safe>(p2.sxy.packed);
                Kernels::nclip();
                int32_t front0, front1;
                read<Register::MAC0>(reinterpret_cast<uint32_t*>(&front0));
                write<Register::SXY0, Unsafe>(p2.sxy.packed);
                write<Register::SXY2, Safe>(p3.sxy.packed);
                Kernels::nclip();
                read<Register::MAC0>(reinterpret_cast<uint32_t*>(&front1));
                if (front0 <= 0 && front1 <= 0) continue;
                // A side folded onto a coarse edge has no area and may stay.
                if (front0 >= 0 && front1 >= 0) {
                    if (maxZ > m_peakZ) m_peakZ = maxZ;
                    const int32_t zIndex = maxZ < WORLD_DEPTH_MIN ? WORLD_DEPTH_MIN : maxZ;
                    if (layer->flags & kTerrainLayerTextured) {
                        const uint32_t uLo = us[2 * qx], uHi = us[2 * qx + 1];
                        const uint32_t vLo = (uint16_t)vs[2 * qz], vHi = (uint16_t)vs[2 * qz + 1];
                        if (any & kFades) {
                            auto& f = balloc.allocateFragment<FogQuadWords>();
                            uint32_t* w = f.primitive.w;
                            w[0] = 0x3a000000 | fog[&p0 - corner];
                            w[1] = p0.sxy.packed;
                            w[2] = fog[&p1 - corner];
                            w[3] = p1.sxy.packed;
                            w[4] = fog[&p2 - corner];
                            w[5] = p2.sxy.packed;
                            w[6] = fog[&p3 - corner];
                            w[7] = p3.sxy.packed;
                            ot.insert(f, zIndex);
                            if (m_tagOn) tagTerrainQuad(f, sizeof(f), quad, zIndex, balloc, kCaptureTagFog);
                        }
                        auto& p = balloc.allocateFragment<QuadWords>();
                        uint32_t* w = p.primitive.w;
                        w[0] = 0x3c000000 | (p0.rgb & 0xffffff);
                        w[1] = p0.sxy.packed;
                        w[2] = (ad ? uLo | vHi : uLo | vLo) | (uint32_t)layer->clut << 16;
                        w[3] = p1.rgb;
                        w[4] = p1.sxy.packed;
                        w[5] = (ad ? uHi | vHi : uLo | vHi) | (uint32_t)layer->tpage << 16;
                        w[6] = p2.rgb;
                        w[7] = p2.sxy.packed;
                        w[8] = ad ? uLo | vLo : uHi | vLo;
                        w[9] = p3.rgb;
                        w[10] = p3.sxy.packed;
                        w[11] = ad ? uHi | vLo : uHi | vHi;
                        ot.insert(p, zIndex);
                        if (m_tagOn) tagTerrainQuad(p, sizeof(p), quad, zIndex, balloc);
                    } else {
                        const uint32_t* own = reinterpret_cast<const uint32_t*>(t.data + layer->coloursOffset);
                        auto& p = balloc.allocateFragment<FlatQuadWords>();
                        uint32_t* w = p.primitive.w;
                        w[0] = 0x38000000 | own[shade[&p0 - corner]];
                        w[1] = p0.sxy.packed;
                        w[2] = own[shade[&p1 - corner]];
                        w[3] = p1.sxy.packed;
                        w[4] = own[shade[&p2 - corner]];
                        w[5] = p2.sxy.packed;
                        w[6] = own[shade[&p3 - corner]];
                        w[7] = p3.sxy.packed;
                        ot.insert(p, zIndex);
                        if (m_tagOn) tagTerrainQuad(p, sizeof(p), quad, zIndex, balloc);
                    }
                    continue;
                }
            }
            offScratchpad([&] {
                SlowQuad q;
                q.layer = layer;
                const Corner* const p[4] = {&p0, &p1, &p2, &p3};
                uint8_t alias[25];
                terrainAliases(coarse, alias);
                const uint32_t* own = reinterpret_cast<const uint32_t*>(t.data + layer->coloursOffset);
                for (int k = 0; k < 4; k++) {
                    const int at = (int)(p[k] - corner), from = alias[at];
                    q.id[k] = (uint8_t)from;
                    q.x[k] = (int16_t)vx[from % 5];
                    q.y[k] = p[k]->height;
                    q.z[k] = (int16_t)vz[from / 5];
                    q.rgb[k] = own[shade[at]];
                    q.u[k] = (uint8_t)us[2 * qx + (at - quad - qz) % 5];
                    q.v[k] = (uint8_t)((uint16_t)vs[2 * qz + (at - quad - qz) / 5] >> 8);
                }
                m_tagRoot = (uint16_t)quad;
                drawSlowTerrainQuad(q, fogFarSZ, ot, balloc);
            });
        }
    }
}

// Near the camera, across the edge of what the GPU takes, or in the fog: as
// two triangles, which clip, split and fade.
void Renderer::drawSlowTerrainQuad(const SlowQuad& q, int32_t fogFarSZ, OT& ot, Balloc& balloc) {
    Tri tri;
    __builtin_memset(&tri, 0, sizeof(tri));
    const uint16_t tpage = (q.layer->flags & kTerrainLayerTextured) ? q.layer->tpage : UNTEXTURED_TPAGE;
    __builtin_memcpy(&tri.tpage, &tpage, 2);
    if (q.layer->flags & kTerrainLayerCutout) tri.flags = CUTOUT_FLAG;
    tri.clutX = q.layer->clut & 0x3f;
    tri.clutY = q.layer->clut >> 6;
    auto set = [&](PackedVec3& v, psyqo::Color& c, uint8_t& tu, uint8_t& tv, int k) {
        v.x.value = q.x[k];
        v.y.value = q.y[k];
        v.z.value = q.z[k];
        c.packed = q.rgb[k];
        tu = q.u[k];
        tv = q.v[k];
    };
    for (int half = 0; half < 2; half++) {
        const int k0 = half ? 2 : 0, k2 = half ? 3 : 2;
        if (q.id[k0] == q.id[1] || q.id[1] == q.id[k2] || q.id[k0] == q.id[k2]) continue;
        set(tri.v0, tri.colorA, tri.uvA.u, tri.uvA.v, k0);
        set(tri.v1, tri.colorB, tri.uvB.u, tri.uvB.v, 1);
        set(tri.v2, tri.colorC, tri.uvC.u, tri.uvC.v, k2);
        processTriangle(tri, fogFarSZ, ot, balloc, {0, 0});
    }
}

void Renderer::tagTerrainQuad(psyqo::Fragments::ChainEntry& frag, unsigned bytes, int quad, int32_t zIndex, Balloc& balloc,
                              int kind) {
    Tri none;
    m_tagRoot = (uint16_t)quad;
    appendCaptureTag(frag, bytes, none, zIndex, kind, balloc);
}

}  // namespace psxsplash

#endif
