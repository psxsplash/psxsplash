#include "terrain.hh"

namespace psxsplash {

namespace {
inline int32_t absOf(int32_t v) { return v < 0 ? -v : v; }
}  // namespace

bool terrain::heightAt(const Terrain& t, int32_t x, int32_t z, int32_t& y) {
    if (x < 0 || z < 0) return false;
    if (x >= t.lineX(t.cellsX()) || z >= t.lineZ(t.cellsZ())) return false;
    // The cell, within one of it (there is no 64-bit divide to link), then
    // settled against the rounded grid lines, which are where the triangles'
    // corners are.
    auto cellOf = [](int32_t at, int32_t cell) {
        while (at >= 1 << 23) at >>= 1, cell >>= 1;
        return (int)(((uint32_t)at << 8) / (uint32_t)(cell >> 8));
    };
    int cx = cellOf(x, t.rec->cellX), cz = cellOf(z, t.rec->cellZ);
    if (x < t.lineX(cx)) cx--;
    else if (x >= t.lineX(cx + 1)) cx++;
    if (z < t.lineZ(cz)) cz--;
    else if (z >= t.lineZ(cz + 1)) cz++;
    if (t.cell(cx, cz, 0) & kTerrainCellHole) return false;
    const int32_t x0 = t.lineX(cx), z0 = t.lineZ(cz);
    const int32_t w = t.lineX(cx + 1) - x0, d = t.lineZ(cz + 1) - z0;
    const int32_t fx = ((x - x0) << 12) / w, fz = ((z - z0) << 12) / d;  // 0..4095
    const int32_t ha = t.height(cx, cz), hb = t.height(cx + 1, cz);
    const int32_t hc = t.height(cx, cz + 1), hd = t.height(cx + 1, cz + 1);
    int64_t h;
    if (splitsAD(ha, hb, hc, hd, cx, cz)) {
        h = fx >= fz ? (int64_t)(hb - ha) * fx + (int64_t)(hd - hb) * fz : (int64_t)(hd - hc) * fx + (int64_t)(hc - ha) * fz;
        y = ha + (int32_t)(h >> 12);
    } else if (fx + fz <= 4096) {
        h = (int64_t)(hb - ha) * fx + (int64_t)(hc - ha) * fz;
        y = ha + (int32_t)(h >> 12);
    } else {
        h = (int64_t)(hc - hd) * (4096 - fx) + (int64_t)(hb - hd) * (4096 - fz);
        y = hd + (int32_t)(h >> 12);
    }
    return true;
}

const char* terrain::validateTable(const uint8_t* data, uint32_t offset, uint32_t packSize, uint16_t objectCount) {
    auto inside = [&](uint32_t at, uint32_t bytes) { return (at & 3) == 0 && at <= packSize && bytes <= packSize - at; };
    if (!inside(offset, sizeof(TerrainTable))) return "Terrain table is outside the pack";
    const auto* table = reinterpret_cast<const TerrainTable*>(data + offset);
    if (table->count > MAX_SCENE_TERRAINS) return "Too many terrains";
    if (!inside(offset + sizeof(TerrainTable), table->count * sizeof(TerrainRecord))) return "Terrain records are outside the pack";
    const auto* recs = reinterpret_cast<const TerrainRecord*>(table + 1);
    for (int i = 0; i < table->count; i++) {
        const TerrainRecord& r = recs[i];
        if (r.objectIndex >= objectCount) return "Terrain names an object the scene does not have";
        if (r.chunksX == 0 || r.chunksZ == 0 || r.chunksX > kTerrainMaxChunks || r.chunksZ > kTerrainMaxChunks)
            return "Terrain has a bad size";
        const int32_t small = r.cellX < r.cellZ ? r.cellX : r.cellZ, large = r.cellX < r.cellZ ? r.cellZ : r.cellX;
        if (small < 65536 || large / kTerrainMaxAspect > small) return "Terrain has a bad cell size";
        // Its corners are 16 bits from a point near the camera.
        if (((int64_t)r.cellX * r.chunksX * kTerrainChunkCells >> 16) > 32767 ||
            ((int64_t)r.cellZ * r.chunksZ * kTerrainChunkCells >> 16) > 32767)
            return "Terrain is too large";
        const int s = r.rootStep;
        if (s < 4 || s > 16 || (s & (s - 1)) || (r.chunksX * kTerrainChunkCells) % (s * kTerrainPatchQuads) ||
            (r.chunksZ * kTerrainChunkCells) % (s * kTerrainPatchQuads))
            return "Terrain has a bad root step";
        if (r.lodCells < kTerrainMinLodCells) return "Terrain has a bad detail radius";
        if (r.layerCount == 0 || r.layerCount > kTerrainMaxLayers) return "Terrain has a bad layer count";
        if (!inside(r.layersOffset, r.layerCount * sizeof(TerrainLayer))) return "Terrain layers are outside the pack";
        const auto* layers = reinterpret_cast<const TerrainLayer*>(data + r.layersOffset);
        for (int k = 0; k < r.layerCount; k++)
            if (!inside(layers[k].coloursOffset, 256 * 4)) return "Terrain colours are outside the pack";
        const uint32_t n = r.chunksX * r.chunksZ;
        if (!inside(r.chunksOffset, n * 4)) return "Terrain chunk table is outside the pack";
        const auto* chunks = reinterpret_cast<const uint32_t*>(data + r.chunksOffset);
        for (uint32_t k = 0; k < n; k++)
            if (!inside(chunks[k], sizeof(TerrainChunk))) return "Terrain chunk is outside the pack";
    }
    return nullptr;
}

int terrain::load(const uint8_t* data, uint32_t offset, Terrain* out) {
    const auto* table = reinterpret_cast<const TerrainTable*>(data + offset);
    const auto* recs = reinterpret_cast<const TerrainRecord*>(table + 1);
    for (int i = 0; i < table->count; i++) {
        out[i].rec = &recs[i];
        out[i].data = data;
        out[i].chunks = reinterpret_cast<const uint32_t*>(data + recs[i].chunksOffset);
        out[i].layers = reinterpret_cast<const TerrainLayer*>(data + recs[i].layersOffset);
    }
    return table->count;
}

void TerrainLod::begin(const Terrain& t, int32_t camX, int32_t camY, int32_t camZ) {
    m_t = &t;
    m_cellsX = t.cellsX();
    m_cellsZ = t.cellsZ();
    m_root = 0;
    while ((1 << m_root) < t.rec->rootStep) m_root++;
    m_x = camX;
    m_z = camZ;
    // Y points down: above the terrain is less than its minimum.
    m_above = camY < t.rec->minY ? t.rec->minY - camY : camY > t.rec->maxY ? camY - t.rec->maxY : 0;
    m_lodCells = t.rec->lodCells;
    m_noFinest = false;
    const int32_t cx = t.rec->cellX, cz = t.rec->cellZ;
    m_stretchX = cx < cz ? (int32_t)(((uint32_t)cz >> 4) / ((uint32_t)cx >> 12)) : 0;
    m_stretchZ = cz < cx ? (int32_t)(((uint32_t)cx >> 4) / ((uint32_t)cz >> 12)) : 0;
    setRadii();
}

void TerrainLod::setRadii() {
    const int32_t cell = (m_t->rec->cellX > m_t->rec->cellZ ? m_t->rec->cellX : m_t->rec->cellZ);
    const int32_t r = (int32_t)(((int64_t)cell * m_lodCells + 0xffff) >> 16);
    for (int k = 1; k < kTerrainLevels; k++) m_radius[k] = r << (k - 1);
    m_radius[0] = 0;
    if (m_noFinest) m_radius[1] = 0;
}

bool TerrainLod::coarsen() {
    if (m_lodCells > kTerrainMinLodCells) {
        m_lodCells -= (m_lodCells >> 2);
        if (m_lodCells < kTerrainMinLodCells) m_lodCells = kTerrainMinLodCells;
    } else if (!m_noFinest) {
        m_noFinest = true;
    } else {
        return false;
    }
    setRadii();
    return true;
}

int32_t TerrainLod::distance(int x, int z, int cells) const {
    const int32_t x0 = m_t->lineX(x), x1 = m_t->lineX(x + cells);
    const int32_t z0 = m_t->lineZ(z), z1 = m_t->lineZ(z + cells);
    const int32_t dx = m_x < x0 ? x0 - m_x : m_x > x1 ? m_x - x1 : 0;
    const int32_t dz = m_z < z0 ? z0 - m_z : m_z > z1 ? m_z - z1 : 0;
    const int32_t d = dx > dz ? dx + (dz >> 1) : dz + (dx >> 1);
    return d > m_above ? d : m_above;
}

int32_t TerrainLod::stretchedDistance(int x, int z, int cells) const {
    const int32_t x0 = m_t->lineX(x), x1 = m_t->lineX(x + cells);
    const int32_t z0 = m_t->lineZ(z), z1 = m_t->lineZ(z + cells);
    int32_t dx = m_x < x0 ? x0 - m_x : m_x > x1 ? m_x - x1 : 0;
    int32_t dz = m_z < z0 ? z0 - m_z : m_z > z1 ? m_z - z1 : 0;
    // Farther than any split, and small enough to stretch by up to 16.
    if (dx > 0x3ffff) dx = 0x3ffff;
    if (dz > 0x3ffff) dz = 0x3ffff;
    if (m_stretchX) dx = (dx * m_stretchX) >> 8;
    if (m_stretchZ) dz = (dz * m_stretchZ) >> 8;
    const int32_t d = dx > dz ? dx + (dz >> 1) : dz + (dx >> 1);
    return d > m_above ? d : m_above;
}

uint8_t TerrainLod::coarseSides(int x, int z, int level) const {
    if (level == m_root) return 0;
    // The neighbour across a side is as fine as this patch when its parent
    // splits. Inside the patch's own parent it is; so two sides are left.
    const int size = kTerrainPatchQuads << level, parent = size * 2;
    const int px = x & ~(parent - 1), pz = z & ~(parent - 1);
    uint8_t sides = 0;
    const bool highX = x & size, highZ = z & size;
    const int nx = highX ? px + parent : px - parent, nz = highZ ? pz + parent : pz - parent;
    if (nx >= 0 && nx < m_cellsX && !splits(nx, pz, level + 1)) sides |= highX ? kTerrainSideX1 : kTerrainSideX0;
    if (nz >= 0 && nz < m_cellsZ && !splits(px, nz, level + 1)) sides |= highZ ? kTerrainSideZ1 : kTerrainSideZ0;
    return sides;
}

void terrainAliases(uint8_t coarse, uint8_t alias[25]) {
    for (int i = 0; i < 25; i++) alias[i] = (uint8_t)i;
    for (int k = 1; k < 5; k += 2) {
        if (coarse & kTerrainSideZ0) alias[k] = (uint8_t)(k - 1);
        if (coarse & kTerrainSideZ1) alias[20 + k] = (uint8_t)(20 + k - 1);
        if (coarse & kTerrainSideX0) alias[k * 5] = (uint8_t)((k - 1) * 5);
        if (coarse & kTerrainSideX1) alias[k * 5 + 4] = (uint8_t)((k - 1) * 5 + 4);
    }
}

}  // namespace psxsplash
