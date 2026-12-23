#pragma once

#include <stdint.h>

#include "mesh.hh"

// A mesh whose triangles share their corners, in place of an array of Tri
// (GameObject::isCompact). The exporter writes it for a mesh that is not
// skinned, streamed, shiny or lit by point lights, when it is the smaller of
// the two: 8 bytes a triangle, a corner, a face or a material, 4 a colour.
//
// In the splashpack: the header, then the triangles, corners, faces, materials
// and colours, with nothing between them. Triangle i is the one Tri i would
// have been, so BVH and room references mean the same in both.

namespace psxsplash {

struct CompactTri {
    uint16_t corner[3];
    uint16_t face;
};
static_assert(sizeof(CompactTri) == 8, "CompactTri is not 8 bytes");

/// A position and its colour.
struct CompactCorner {
    psyqo::GTE::PackedVec3 position;
    uint16_t colour;
};
static_assert(sizeof(CompactCorner) == 8, "CompactCorner is not 8 bytes");

/// What the triangles of one look share: their corners' UVs and the material.
struct CompactFace {
    psyqo::PrimPieces::UVCoords uv[3];
    uint16_t material;
};
static_assert(sizeof(CompactFace) == 8, "CompactFace is not 8 bytes");

/// The last four fields of a Tri.
struct CompactMaterial {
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
    uint16_t pad;

    CompactTri* tris() { return reinterpret_cast<CompactTri*>(this + 1); }
    CompactCorner* corners() { return reinterpret_cast<CompactCorner*>(tris() + triCount); }
    CompactFace* faces() { return reinterpret_cast<CompactFace*>(corners() + cornerCount); }
    CompactMaterial* materials() { return reinterpret_cast<CompactMaterial*>(faces() + faceCount); }
    psyqo::Color* colours() { return reinterpret_cast<psyqo::Color*>(materials() + materialCount); }
};
static_assert(sizeof(CompactMesh) == 12, "CompactMesh is not 12 bytes");

/// Tri flag of a triangle CompactReader::corners() made: only its corner
/// positions are there, until complete(). Never in a splashpack.
static constexpr uint16_t COMPACT_FLAG = 0x4000;

/// Turns the triangles of a compact mesh into Tri, one at a time and in two
/// steps, so that a triangle that is culled never reads its colours and UVs.
class CompactReader {
  public:
    void open(CompactMesh* mesh) {
        m_tris = mesh->tris();
        m_corners = mesh->corners();
        m_faces = mesh->faces();
        m_materials = mesh->materials();
        m_colours = mesh->colours();
        __builtin_memset(&m_tri.normal, 0, sizeof(m_tri.normal));
        m_tri.uvC.user = 0;
    }

    /// Triangle i with its corners' positions, and COMPACT_FLAG for its flags.
    [[gnu::always_inline]] Tri& corners(uint32_t i) {
        const CompactTri t = m_tris[i];
        const CompactCorner& a = m_corners[t.corner[0]];
        const CompactCorner& b = m_corners[t.corner[1]];
        const CompactCorner& c = m_corners[t.corner[2]];
        m_tri.v0 = a.position;
        m_tri.v1 = b.position;
        m_tri.v2 = c.position;
        m_colour[0] = a.colour;
        m_colour[1] = b.colour;
        m_colour[2] = c.colour;
        m_face = t.face;
        m_tri.flags = COMPACT_FLAG;
        return m_tri;
    }

    /// The rest of the triangle corners() returned.
    static void complete(Tri& tri) {
        // m_tri is the first member of a standard-layout class.
        CompactReader& r = reinterpret_cast<CompactReader&>(tri);
        const CompactFace f = r.m_faces[r.m_face];
        const CompactMaterial m = r.m_materials[f.material];
        tri.uvA = f.uv[0];
        tri.uvB = f.uv[1];
        tri.uvC.u = f.uv[2].u;
        tri.uvC.v = f.uv[2].v;
        tri.tpage = m.tpage;
        tri.clutX = m.clutX;
        tri.clutY = m.clutY;
        tri.flags = m.flags;
        tri.colorA = r.m_colours[r.m_colour[0]];
        tri.colorB = r.m_colours[r.m_colour[1]];
        tri.colorC = r.m_colours[r.m_colour[2]];
    }

    /// The whole of triangle i.
    Tri& triangle(uint32_t i) {
        Tri& tri = corners(i);
        complete(tri);
        return tri;
    }

  private:
    Tri m_tri;
    const CompactTri* m_tris;
    const CompactCorner* m_corners;
    const CompactFace* m_faces;
    const CompactMaterial* m_materials;
    const psyqo::Color* m_colours;
    uint16_t m_colour[3];
    uint16_t m_face;
};

}  // namespace psxsplash
