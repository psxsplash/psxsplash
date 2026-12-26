#pragma once

#include <stdint.h>

#include "mesh.hh"

// A mesh whose triangles share their corners, in place of an array of Tri
// (GameObject::isCompact). The exporter writes it for a mesh that is not
// skinned, streamed or shiny, when it is the smaller of the two: 8 bytes a
// triangle, a corner, a face or a material, 4 a colour, and 6 a triangle for
// the normals point lights need.
//
// In the splashpack: the header, then the triangles, corners, faces, materials,
// colours and normals, with nothing between them. A reference from one to
// another is its distance from the header in words, so what comes
// before the normals is at most 256 KB. Triangle i is the one Tri i would have been, so BVH and room
// references mean the same in both.

namespace psxsplash {

struct CompactTri {
    uint32_t corners01;    // the first corner in the low half
    uint32_t corner2face;  // ... the third
};
static_assert(sizeof(CompactTri) == 8, "CompactTri is not 8 bytes");

struct CompactCorner {
    uint32_t xy;       // as the GTE takes them
    uint32_t zColour;  // the colour in the high half
};
static_assert(sizeof(CompactCorner) == 8, "CompactCorner is not 8 bytes");

/// What the triangles of one look share: their corners' UVs and the material.
struct alignas(4) CompactFace {
    psyqo::PrimPieces::UVCoords uv[3];
    uint16_t material;
};
static_assert(sizeof(CompactFace) == 8, "CompactFace is not 8 bytes");

/// The last four fields of a Tri.
struct alignas(4) CompactMaterial {
    psyqo::PrimPieces::TPageAttr tpage;
    uint16_t clutX;
    uint16_t clutY;
    uint16_t flags;
};
static_assert(sizeof(CompactMaterial) == 8, "CompactMaterial is not 8 bytes");

struct CompactMesh {
    uint16_t triCount;
    uint16_t cornerCount;
    uint16_t faceCount;
    uint16_t materialCount;
    uint16_t colourCount;
    uint16_t normalCount;  // triCount in a mesh lit by point lights, else 0

    CompactTri* tris() { return reinterpret_cast<CompactTri*>(this + 1); }
    CompactCorner* corners() { return reinterpret_cast<CompactCorner*>(tris() + triCount); }
    CompactFace* faces() { return reinterpret_cast<CompactFace*>(corners() + cornerCount); }
    CompactMaterial* materials() { return reinterpret_cast<CompactMaterial*>(faces() + faceCount); }
    psyqo::Color* colours() { return reinterpret_cast<psyqo::Color*>(materials() + materialCount); }
    psyqo::GTE::PackedVec3* normals() { return reinterpret_cast<psyqo::GTE::PackedVec3*>(colours() + colourCount); }
};
static_assert(sizeof(CompactMesh) == 12, "CompactMesh is not 12 bytes");

/// Tri flags of a triangle CompactReader made, never in a splashpack. It is
/// empty until complete(), and has no positions until positions().
static constexpr uint16_t COMPACT_FLAG = 0x4000;
static constexpr uint16_t COMPACT_NO_POSITIONS_FLAG = 0x2000;

/// Turns the triangles of a compact mesh into Tri, one at a time and in three
/// steps: one that is culled never reads its colours and UVs, and one that is
/// drawn whole and without point lights has its corners in the GTE only.
class CompactReader {
  public:
    void open(CompactMesh* mesh) {
        m_mesh = reinterpret_cast<uintptr_t>(mesh);
        m_normals = mesh->normalCount ? mesh->normals() : nullptr;
        __builtin_memset(&m_tri.normal, 0, sizeof(m_tri.normal));
    }

    /// Triangle i, with nothing in it but COMPACT_FLAG. Its corners are in V0-V2.
    [[gnu::always_inline]] Tri& corners(uint32_t i) {
        using namespace psyqo::GTE;
        const uintptr_t mesh = m_mesh;
        const CompactTri* t = reinterpret_cast<const CompactTri*>(mesh + sizeof(CompactMesh)) + i;
        const uint32_t corners01 = t->corners01, corner2face = t->corner2face;
        const CompactCorner* a = at<CompactCorner>(mesh, corners01 & 0xffff);
        write<Register::VXY0, Unsafe>(uint32_t(a->xy));
        const uint32_t az = a->zColour;
        write<Register::VZ0, Unsafe>(uint32_t(az));
        const CompactCorner* b = at<CompactCorner>(mesh, corners01 >> 16);
        write<Register::VXY1, Unsafe>(uint32_t(b->xy));
        const uint32_t bz = b->zColour;
        write<Register::VZ1, Unsafe>(uint32_t(bz));
        const CompactCorner* c = at<CompactCorner>(mesh, corner2face & 0xffff);
        write<Register::VXY2, Unsafe>(uint32_t(c->xy));
        const uint32_t cz = c->zColour;
        write<Register::VZ2, Safe>(uint32_t(cz));
        m_source = t;
        m_zColour[0] = az;
        m_zColour[1] = bz;
        m_zColour[2] = cz;
        m_face = corner2face >> 16;
        m_tri.flags = COMPACT_FLAG;
        return m_tri;
    }

    /// The rest of the triangle corners() returned, but its positions.
    [[gnu::always_inline]] static void complete(Tri& tri) {
        CompactReader& r = of(tri);
        const uintptr_t mesh = r.m_mesh;
        const Word* face = at<Word>(mesh, r.m_face);
        const uint32_t uvAB = face[0], uvCMaterial = face[1];
        const Word* material = at<Word>(mesh, uvCMaterial >> 16);
        // A Tri as words: the UVs from 9, tpage to flags from 11.
        Word* out = reinterpret_cast<Word*>(&tri);
        out[9] = uvAB;
        out[10] = uvCMaterial & 0xffff;
        out[11] = material[0];
        out[12] = material[1] | uint32_t(COMPACT_NO_POSITIONS_FLAG) << 16;
        tri.colorA.packed = *at<Word>(mesh, r.m_zColour[0] >> 16);
        tri.colorB.packed = *at<Word>(mesh, r.m_zColour[1] >> 16);
        tri.colorC.packed = *at<Word>(mesh, r.m_zColour[2] >> 16);
    }

    /// The positions and the normal of the triangle complete() filled in.
    [[gnu::noinline]] static void positions(Tri& tri) {
        CompactReader& r = of(tri);
        const CompactTri t = *r.m_source;
        const CompactCorner a = *at<CompactCorner>(r.m_mesh, t.corners01 & 0xffff);
        const CompactCorner b = *at<CompactCorner>(r.m_mesh, t.corners01 >> 16);
        const CompactCorner c = *at<CompactCorner>(r.m_mesh, t.corner2face & 0xffff);
        // Three PackedVec3 as words.
        Word* out = reinterpret_cast<Word*>(&tri);
        out[0] = a.xy;
        out[1] = (a.zColour & 0xffff) | b.xy << 16;
        out[2] = b.xy >> 16 | b.zColour << 16;
        out[3] = c.xy;
        tri.v2.z.value = int16_t(c.zColour);
        if (r.m_normals) tri.normal = r.m_normals[indexOf(tri)];
        tri.flags &= ~COMPACT_NO_POSITIONS_FLAG;
    }

    /// Which of the mesh's triangles this is, one that corners() returned.
    static uint32_t indexOf(const Tri& tri) {
        const CompactReader& r = of(const_cast<Tri&>(tri));
        return r.m_source - reinterpret_cast<CompactMesh*>(r.m_mesh)->tris();
    }

    /// The whole of triangle i. Changes V0-V2.
    Tri& triangle(uint32_t i) {
        Tri& tri = corners(i);
        complete(tri);
        positions(tri);
        return tri;
    }

  private:
    typedef uint32_t __attribute__((may_alias)) Word;

    template <typename T>
    [[gnu::always_inline]] static const T* at(uintptr_t mesh, uint32_t words) {
        return reinterpret_cast<const T*>(mesh + words * 4);
    }
    // m_tri is the first member of a standard-layout class.
    static CompactReader& of(Tri& tri) { return reinterpret_cast<CompactReader&>(tri); }

    Tri m_tri;
    uintptr_t m_mesh;
    const psyqo::GTE::PackedVec3* m_normals;
    const CompactTri* m_source;
    uint32_t m_zColour[3];
    uint32_t m_face;
};

}  // namespace psxsplash
