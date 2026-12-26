#pragma once

#include <stdint.h>

// Heightmap terrain: the pack stores heights, colours and layers on a grid of
// cells, and the renderer builds polygons around the camera every frame.
// Free of psyqo, so tests/host/test_terrain.cpp compiles this code natively.
//
// The grid. Cell (cx, cz) lies between the grid lines cx, cx + 1 and cz,
// cz + 1. Heights, colours and positions are the pack's: raw 20.12 units (the
// same integers as a mesh vertex's 4.12), Y pointing down. The grid is stored
// in chunks of 16x16 cells, each with its own copy of the 17th row and column,
// so a chunk can be loaded without its neighbours.
//
// Drawing. The unit is a patch of 4x4 quads. A patch at step s (1, 2, 4, 8 or
// 16) has quads of s x s cells. Patches form a quadtree: the map is covered by
// patches at the root step, and a patch near the camera is replaced by its
// four children at half the step.
//
// The table (v36, header word terrainTableOffset, 0 = none; 4-byte aligned):
// a TerrainTable, then its records. Offsets are from the start of the pack.

namespace psxsplash {

static constexpr int kTerrainChunkCells = 16;
static constexpr int kTerrainChunkSide = kTerrainChunkCells + 1;
static constexpr int kTerrainMaxChunks = 16;  // per side
static constexpr int kTerrainLevels = 5;      // steps 1, 2, 4, 8, 16
static constexpr int kTerrainPatchQuads = 4;  // per side
static constexpr int kTerrainMaxLayers = 8;
static constexpr int MAX_SCENE_TERRAINS = 4;
static constexpr int kTerrainMaxAspect = 16;  // the longer side of a cell over the shorter
// The nearest radius a patch may split at, in cells. Below it, patches two
// levels apart could touch (see TerrainLod::splits).
static constexpr int kTerrainMinLodCells = 12;

static constexpr uint8_t kTerrainCellLayer = 0x7;  // the layer of a cell nibble
static constexpr uint8_t kTerrainCellHole = 0x8;   // no ground and not drawn

// One 16x16 chunk. layers holds a nibble per cell, two to a byte, the even
// column in the low half: the 16x16 cells, then the most common layer of each
// 2x2, 4x4, 8x8 and 16x16 block.
struct TerrainChunk {
    int16_t minY, maxY;
    int16_t height[kTerrainChunkSide * kTerrainChunkSide];
    uint8_t colour[kTerrainChunkSide * kTerrainChunkSide];
    uint8_t layers[128 + 32 + 8 + 2 + 1];
    uint8_t pad[2];
};
static_assert(sizeof(TerrainChunk) == 1044, "TerrainChunk is not 1044 bytes");

// Where a quad of one level finds its texture: the corner texel at the low x
// and low z side of a copy of the texture, and the texels from there to the
// other side (negative where the texture runs against the axis).
struct TerrainUv {
    uint8_t u, v;
    int16_t du, dv;
};
static_assert(sizeof(TerrainUv) == 6, "TerrainUv is not 6 bytes");

constexpr uint8_t kTerrainLayerTextured = 1;
constexpr uint8_t kTerrainLayerCutout = 2;   // with transparent texels, which fog leaves alone
constexpr uint8_t kTerrainLayerScrolls = 4;  // the object's UV offset moves it
struct TerrainLayer {
    uint16_t tpage;         // GP0 texture page word
    uint16_t clut;          // GP0 CLUT word
    uint32_t coloursOffset; // 256 GP0 colour words, by a sample's colour byte
    uint8_t flags;          // kTerrainLayer*
    uint8_t pad;
    TerrainUv uv[kTerrainLevels];
};
static_assert(sizeof(TerrainLayer) == 40, "TerrainLayer is not 40 bytes");

struct TerrainRecord {
    uint16_t objectIndex;        // the terrain is where it is, hidden and shown with it
    uint8_t chunksX, chunksZ;
    int32_t originX, originZ;    // the grid's corner from the object's position
    int32_t cellX, cellZ;        // cell size, 1/65536 raw units
    int16_t minY, maxY;          // of every sample
    uint8_t rootStep;            // of the patches the quadtree starts with
    uint8_t tileShift;           // a texture copy spans 1 << tileShift cells
    uint8_t layerCount;
    uint8_t lodCells;            // patches split to step 1 within this many cells
    uint16_t quadBudget;         // most quads a frame may draw
    uint16_t pad;
    uint32_t chunksOffset;       // chunksX * chunksZ offsets of TerrainChunk, row by row
    uint32_t layersOffset;
};
static_assert(sizeof(TerrainRecord) == 40, "TerrainRecord is not 40 bytes");

struct TerrainTable {
    uint16_t count;
    uint16_t pad;
};

// A terrain with its offsets resolved.
struct Terrain {
    const TerrainRecord* rec = nullptr;
    const uint8_t* data = nullptr;  // the pack
    const uint32_t* chunks = nullptr;
    const TerrainLayer* layers = nullptr;

    int cellsX() const { return rec->chunksX * kTerrainChunkCells; }
    int cellsZ() const { return rec->chunksZ * kTerrainChunkCells; }
    const TerrainChunk& chunk(int x, int z) const {
        return *reinterpret_cast<const TerrainChunk*>(data + chunks[z * rec->chunksX + x]);
    }
    // The raw coordinate of a grid line, from the grid's corner.
    int32_t lineX(int x) const { return (int32_t)(((int64_t)x * rec->cellX + 0x8000) >> 16); }
    int32_t lineZ(int z) const { return (int32_t)(((int64_t)z * rec->cellZ + 0x8000) >> 16); }

    // Sample index in a chunk, and the chunk, of grid point (x, z). The last
    // row and column of the map are the last chunk's 17th.
    const TerrainChunk& sampleChunk(int x, int z, int& index) const {
        int kx = x >> 4, kz = z >> 4;
        if (kx == rec->chunksX) kx--;
        if (kz == rec->chunksZ) kz--;
        index = (z - (kz << 4)) * kTerrainChunkSide + (x - (kx << 4));
        return chunk(kx, kz);
    }
    int32_t height(int x, int z) const {
        int i;
        const TerrainChunk& c = sampleChunk(x, z, i);
        return c.height[i];
    }
    // The cell nibble of the quad at step 1 << level whose low corner is (x, z).
    uint8_t cell(int x, int z, int level) const {
        static constexpr uint8_t kLevelStart[kTerrainLevels] = {0, 128, 160, 168, 170};
        const TerrainChunk& c = chunk(x >> 4, z >> 4);
        const int side = kTerrainChunkCells >> level;
        const int i = ((z & 15) >> level) * side + ((x & 15) >> level);
        const uint8_t b = c.layers[kLevelStart[level] + (i >> 1)];
        return i & 1 ? b >> 4 : b & 0xf;
    }
};

namespace terrain {

// Whether a quad splits along a-d (its corners a = (x, z), b = (x + s, z),
// c = (x, z + s), d = (x + s, z + s)) and not along b-c: along the shorter of
// the two, and in a checkerboard where they are equal. qx, qz: the quad's
// column and row at its own step.
inline bool splitsAD(int32_t a, int32_t b, int32_t c, int32_t d, int qx, int qz) {
    const int32_t ad = a > d ? a - d : d - a, bc = b > c ? b - c : c - b;
    return ad != bc ? ad < bc : ((qx + qz) & 1) == 0;
}

// The height under (x, z), raw units from the grid's corner, on the triangles
// drawn at step 1. False outside the grid and over a hole.
bool heightAt(const Terrain& t, int32_t x, int32_t z, int32_t& y);

// Checks a table against the pack; nullptr when it is sound, else what is
// wrong with it.
const char* validateTable(const uint8_t* data, uint32_t offset, uint32_t packSize, uint16_t objectCount);

// Reads a table validateTable accepted into out; returns how many.
int load(const uint8_t* data, uint32_t offset, Terrain* out);

}  // namespace terrain

// A patch to draw: its low corner in cells, its step's level, and the sides
// whose neighbour is coarser.
struct TerrainPatch {
    uint16_t x, z;
    uint8_t level;
    uint8_t coarse;
};
static constexpr uint8_t kTerrainSideX0 = 1, kTerrainSideX1 = 2, kTerrainSideZ0 = 4, kTerrainSideZ1 = 8;

// Which patches a frame draws, seen from a camera position in raw units from
// the grid's corner.
class TerrainLod {
  public:
    void begin(const Terrain& t, int32_t camX, int32_t camY, int32_t camZ);
    // Takes one step down in detail: a smaller radius first, then no quads at
    // step 1. False at the bottom.
    bool coarsen();
    // The distance from the camera to a patch, never more than it is by much
    // and never less: max + min / 2 over X and Z, or the height above the
    // terrain when that is more.
    int32_t distance(int x, int z, int cells) const;
    // The same as splits and the radii see it: with the axis of the smaller
    // cells stretched to the larger ones, where the grid is square.
    int32_t squareDistance(int x, int z, int cells) const {
        return m_stretchX | m_stretchZ ? stretchedDistance(x, z, cells) : distance(x, z, cells);
    }
    // Whether the patch at (x, z) of step 1 << level is replaced by its
    // children. The radius of level k is half that of k + 1. For a patch of
    // step s to touch one two levels finer, the camera would have to be nearer
    // than R*s/4 to the finer one's parent and farther than R*s/2 from the
    // patch, with the parent 2s cells across: 3s in this distance. So with R
    // at least 12 cells the two sides of an edge are at most one level apart.
    bool splits(int x, int z, int level) const {
        return level > 0 && squareDistance(x, z, kTerrainPatchQuads << level) < m_radius[level];
    }
    // The coarse sides of a patch that is drawn.
    uint8_t coarseSides(int x, int z, int level) const;

    // Calls emit(patch) for the patches of the map that visible(x, z, cells)
    // lets through; visible is asked about parents first. Stops and returns
    // false when emit does.
    template <typename Visible, typename Emit>
    bool walk(Visible&& visible, Emit&& emit) const {
        const int root = rootLevel();
        const int size = kTerrainPatchQuads << root;
        for (int z = 0; z < m_cellsZ; z += size) {
            for (int x = 0; x < m_cellsX; x += size) {
                if (!descend(x, z, root, visible, emit)) return false;
            }
        }
        return true;
    }
    int rootLevel() const { return m_root; }

  private:
    template <typename Visible, typename Emit>
    bool descend(int x, int z, int level, Visible& visible, Emit& emit) const {
        if (!visible(x, z, kTerrainPatchQuads << level)) return true;
        if (!splits(x, z, level)) return emit(TerrainPatch{(uint16_t)x, (uint16_t)z, (uint8_t)level, coarseSides(x, z, level)});
        const int half = kTerrainPatchQuads << (level - 1);
        return descend(x, z, level - 1, visible, emit) && descend(x + half, z, level - 1, visible, emit) &&
               descend(x, z + half, level - 1, visible, emit) && descend(x + half, z + half, level - 1, visible, emit);
    }
    void setRadii();
    int32_t stretchedDistance(int x, int z, int cells) const;

    const Terrain* m_t = nullptr;
    int m_cellsX = 0, m_cellsZ = 0, m_root = 0;
    int m_lodCells = kTerrainMinLodCells;
    bool m_noFinest = false;
    int32_t m_x = 0, m_z = 0, m_above = 0;
    int32_t m_stretchX = 0, m_stretchZ = 0;  // 8 fractional bits; 0 for one
    int32_t m_radius[kTerrainLevels] = {};
};

// For the 5x5 grid points of a patch with the given coarse sides, the point
// each is drawn at: on a coarse side the odd points move onto the even one
// before them, which leaves the coarser neighbour's edge.
void terrainAliases(uint8_t coarse, uint8_t alias[25]);
// Whether the quad with low corner a has both its b and c corners moved. It is
// drawn split along a-d: the b-c line would run through a corner of its
// neighbours.
inline bool terrainFoldedCorner(const uint8_t alias[25], int a) { return alias[a + 1] != a + 1 && alias[a + 5] != a + 5; }

// The quad of a patch drawn that way that has an area, or -1: the last one,
// where both of its sides are coarse.
inline int terrainFoldedQuad(uint8_t coarse) {
    return (coarse & (kTerrainSideX1 | kTerrainSideZ1)) == (kTerrainSideX1 | kTerrainSideZ1) ? 15 : -1;
}

// The texture coordinate, along one axis, of a quad's low and high side.
// q: the quad's column at its step. A copy of the texture spans
// 1 << tileShift cells; a quad larger than that shows one whole copy.
struct TerrainSpan {
    int16_t lo, hi;
};
inline TerrainSpan terrainSpan(uint8_t base, int16_t span, int q, int level, int tileShift) {
    if (level >= tileShift) return {(int16_t)base, (int16_t)(base + span)};
    const int bits = tileShift - level, k = q & ((1 << bits) - 1);
    return {(int16_t)(base + ((k * span) >> bits)), (int16_t)(base + (((k + 1) * span) >> bits))};
}

}  // namespace psxsplash
