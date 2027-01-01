#include "../math/gtemath.hh"
#include "internal.hh"

#include <psyqo/primitives/triangles.hh>

// Out of line: only shiny triangles come here. Each vertex normal is turned
// into view space by RT alone (the object's and the camera's rotation),
// through IR1-3 so V0-V2 keep the triangle.
__attribute__((noinline)) bool psxsplash::Renderer::computeEnvUV(const Tri& tri, EnvUV& out) {
    const ShineRecord* r = m_objShine;
    const uint32_t t = uint32_t(&tri - m_objPolys);
    if (t >= r->triCount) return false;
    const int16_t* n = shinemath::normals(r, uint16_t(t));
    for (int k = 0; k < 3; k++, n += 3) {
        write<Register::IR1, Unsafe>(uint32_t(int32_t(n[0])));
        write<Register::IR2, Unsafe>(uint32_t(int32_t(n[1])));
        write<Register::IR3, Safe>(uint32_t(int32_t(n[2])));
        Kernels::mvmva<Kernels::MX::RT, Kernels::MV::IR, Kernels::TV::Zero>();
        const int32_t nx = (int32_t)readRaw<Register::MAC1, Safe>();
        const int32_t ny = (int32_t)readRaw<Register::MAC2, Safe>();
        out.u[k] = shinemath::envCoord(nx, r->u0, r->wMinus1);
        out.v[k] = shinemath::envCoord(ny, r->v0, r->hMinus1);
    }
    return true;
}

// Inserted before the triangle itself, so drawn just after it: the overlay
// through the reflection texture. A half-blend overlay leaves the GPU's
// blend at 50/50, and the untextured fog pass drawn right after it expects
// the additive one: with fogPass, a texture page putting it back goes
// between them. (Every textured primitive sets its own blend, shadows set
// theirs, and beginShineFrame puts it back once after the world.) The
// primitive's constant words were made once per object by setupObjectTransform.
__attribute__((noinline)) void psxsplash::Renderer::insertShinePass(const psyqo::Vertex& a, const psyqo::Vertex& b,
                                                                    const psyqo::Vertex& c, const EnvUV& env,
                                                                    const int32_t fogIR[3], bool fogPass, OT& ot,
                                                                    Balloc& balloc, int32_t zIndex) {
    if (fogPass && m_shineHalf) insertBlend(psyqo::Prim::TPageAttr::FullBackAndFullFront, ot, balloc, zIndex);
    auto& p = balloc.allocateFragment<psyqo::Prim::GouraudTexturedTriangle>();
    p.primitive.pointA = a; p.primitive.pointB = b; p.primitive.pointC = c;
    p.primitive.uvA.u = env.u[0]; p.primitive.uvA.v = env.v[0];
    p.primitive.uvB.u = env.u[1]; p.primitive.uvB.v = env.v[1];
    p.primitive.uvC.u = env.u[2]; p.primitive.uvC.v = env.v[2];
    p.primitive.tpage = m_shineTPage;
    p.primitive.clutIndex = m_shineClut;
    if ((fogIR[0] | fogIR[1] | fogIR[2]) == 0) {
        p.primitive.setColorAPacked(0x36000000 | m_shineGrey);
        p.primitive.colorB.packed = m_shineGrey;
        p.primitive.colorC.packed = m_shineGrey;
    } else {
        const uint8_t s = m_objShine->strength;
        const uint32_t g0 = shinemath::overlayGrey(s, fogIR[0]) * 0x010101u;
        p.primitive.setColorAPacked(0x36000000 | g0);
        p.primitive.colorB.packed = shinemath::overlayGrey(s, fogIR[1]) * 0x010101u;
        p.primitive.colorC.packed = shinemath::overlayGrey(s, fogIR[2]) * 0x010101u;
    }
    ot.insert(p, zIndex);
}

// Once a frame, in a scene where something shines: the additive blend back
// after the last world bucket, for whatever 2D draws after a half overlay.
void psxsplash::Renderer::beginShineFrame(OT& ot, Balloc& balloc) {
    if (m_shineByObject) insertBlend(psyqo::Prim::TPageAttr::FullBackAndFullFront, ot, balloc, WORLD_DEPTH_MIN - 1);
}
