#include "emittriangle.hh"

#include <EASTL/array.h>

// ============================================================================
// Exact clipping
// ============================================================================

namespace {

// A polygon vertex while clipping: its view-space position (MAC1-3 of
// RT*V + TR, in SZ units, unsaturated) and the attributes interpolated along
// with it. gte: the vertex is
// one of the triangle's own and the GTE projected it exactly, into sxy.
struct ClipVert {
    int32_t x, y, z;
    uint8_t u, v, r, g, b;
    uint8_t eu, ev;  // reflection UVs, when the triangle shines
    bool gte;
    psyqo::Vertex sxy;
};

// View-space position of the model-space vertex in V0, V1 or V2: the same
// MAC1-3 RTPS computes before it projects.
template <Kernels::MV vreg>
inline void viewPosition(ClipVert& c) {
    Kernels::mvmva<Kernels::MX::RT, vreg, Kernels::TV::TR>();
    c.x = (int32_t)readRaw<Register::MAC1, Safe>();
    c.y = (int32_t)readRaw<Register::MAC2, Safe>();
    c.z = (int32_t)readRaw<Register::MAC3, Safe>();
}

inline ClipVert clipCorner(psyqo::PrimPieces::UVCoords uv, psyqo::Color c) {
    ClipVert v;
    v.u = uv.u; v.v = uv.v;
    v.r = c.r; v.g = c.g; v.b = c.b;
    return v;
}

// a + (b - a) * t, t in 12-bit fixed point (0..4096).
inline int32_t clipLerp(int32_t a, int32_t b, int32_t t) { return a + (((b - a) * t + 2048) >> 12); }
// The same for view coordinates, whose difference times t can pass 32 bits:
// a 32x32->64 multiply, shifted back down.
inline int32_t clipLerpWide(int32_t a, int32_t b, int32_t t) {
    return a + (int32_t)(((int64_t)(b - a) * t + 2048) >> 12);
}

// floor(n / d) for d > 0, rounding as the GTE's projection does.
inline int32_t floorDiv(int32_t n, int32_t d) {
    int32_t q = n / d;
    return (q * d > n) ? q - 1 : q;
}

inline void setCorner(uint8_t& u, uint8_t& v, psyqo::Color& c, const ClipVert& from) {
    u = from.u; v = from.v;
    c.r = from.r; c.g = from.g; c.b = from.b;
}

}  // namespace

// Sutherland-Hodgman against five planes, linear in view space (and so affine
// in model space): the near plane z >= CLIP_NEAR_Z, and the four sides of the
// rasterizer's safe box, inset by CLIP_BOX_MARGIN, written without the
// division:
//   sx >= X0  <=>  H*x + (OFX - X0)*z >= 0   (for z > 0, which the near plane
// already ensured), and likewise for the other three. A new vertex is
// interpolated from the edge's inside end, so the two triangles sharing an
// edge cut it at the same point. The corners are then projected in software,
// except the triangle's own corners the GTE projected exactly, so a clipped
// triangle meets its unclipped neighbours on the same pixels; the pieces are
// drawn as a fan through emitTriangle.
void psxsplash::Renderer::clipTriangle(const Tri& tri, const psyqo::Vertex projected[3], int32_t fogFarSZ,
                                       OT& ot, Balloc& balloc, psyqo::PrimPieces::UVCoords uvOffset,
                                       const EnvUV* env) {
    if (UNLIKELY(m_tagOn)) tagPiecesOf(tri);
    // RTPT left the third corner's view position in MAC1-3: RT*V2 + TR, the
    // same as viewPosition<V2> would compute (nclip only writes MAC0).
    const int32_t v2x = (int32_t)readRaw<Register::MAC1, Safe>();
    const int32_t v2y = (int32_t)readRaw<Register::MAC2, Safe>();
    const int32_t v2z = (int32_t)readRaw<Register::MAC3, Safe>();
    const int32_t h = (int32_t)(readRaw<Register::H, Safe>() & 0xffff);  // reads back sign extended
    const int32_t ofx = (int32_t)readRaw<Register::OFX, Safe>() >> 16;  // 16.16
    const int32_t ofy = (int32_t)readRaw<Register::OFY, Safe>() >> 16;
    // Plane distances, >= 0 inside: z - CLIP_NEAR_Z for the near plane, then
    // k*(x or y) + c*z for the box sides, k = +-H.
    const int32_t sideK[4] = {h, -h, h, -h};
    const SafeBox& box = safeBox();
    const int32_t X0 = box.minX + CLIP_BOX_MARGIN, X1 = box.maxX - CLIP_BOX_MARGIN;
    const int32_t Y0 = box.minY + CLIP_BOX_MARGIN, Y1 = box.maxY - CLIP_BOX_MARGIN;
    const int32_t sideC[4] = {ofx - X0, X1 - ofx, ofy - Y0, Y1 - ofy};

    // A triangle cut by five planes has at most 3 + 5 corners.
    ClipVert bufA[8], bufB[8];
    ClipVert* poly = bufA;
    ClipVert* next = bufB;
    poly[0] = clipCorner(tri.uvA, tri.colorA);
    poly[1] = clipCorner(tri.uvB, tri.colorB);
    poly[2] = clipCorner({tri.uvC.u, tri.uvC.v}, tri.colorC);
    if (env) {
        for (int i = 0; i < 3; i++) { poly[i].eu = env->u[i]; poly[i].ev = env->v[i]; }
    }
    // processTriangle left the triangle in V0-V2.
    viewPosition<Kernels::MV::V0>(poly[0]);
    viewPosition<Kernels::MV::V1>(poly[1]);
    poly[2].x = v2x;
    poly[2].y = v2y;
    poly[2].z = v2z;
    for (int i = 0; i < 3; i++) {
        ClipVert& c = poly[i];
        // Exact when SZ is past the divide overflow and did not saturate,
        // IR1/IR2 did not saturate, and the GPU can take it.
        c.gte = c.z >= m_nearSZ && c.z <= 0xffff && c.x >= -0x8000 && c.x < 0x8000 && c.y >= -0x8000 && c.y < 0x8000 &&
                !outsideRasterizerRange(projected[i]);
        c.sxy = projected[i];
    }
    int n = 3;
    psyqo::Vertex sxy[8];
    int32_t sz[8];

    // Trivial reject: all three corners behind the near plane, or all beyond
    // one side of the visible screen widened by a pixel. The sides are planes
    // through the eye (H*x + (OFX + 1)*z < 0 is sx < -1 for z > 0), so the test
    // holds whatever the corners' z: the whole triangle, and every piece S-H
    // would cut from it, lies beyond that side, where the fan's screen test
    // would drop it.
    {
        // In 32 bits when |x|, |y|, |z| < 2^21 and H < 512 (each product under
        // 2^30, each sum under 2^31, for an OFX/OFY no more than 320 pixels
        // from either edge of the screen), else 64.
        const int32_t sw = currentScreen().width, sh = currentScreen().height;
        auto small = [](int32_t v) { return (uint32_t)(v + (1 << 21)) < (2u << 21); };
        bool narrow = h < 512 && (uint32_t)ofx <= 320 && (uint32_t)(sw - ofx) <= 320 && (uint32_t)ofy <= 320 &&
                      (uint32_t)(sh - ofy) <= 320;
        for (int i = 0; i < 3; i++) narrow &= small(poly[i].x) & small(poly[i].y) & small(poly[i].z);
        unsigned all = 0x1f;
        for (int i = 0; i < 3; i++) {
            const ClipVert& c = poly[i];
            unsigned oc = c.z < CLIP_NEAR_Z ? 1u : 0u;
            if (narrow) {
                const int32_t hx = h * c.x, hy = h * c.y;
                oc |= (hx + (ofx + 1) * c.z < 0 ? 2u : 0u) | (hx - (sw + 1 - ofx) * c.z > 0 ? 4u : 0u) |
                      (hy + (ofy + 1) * c.z < 0 ? 8u : 0u) | (hy - (sh + 1 - ofy) * c.z > 0 ? 16u : 0u);
            } else {
                const int64_t hx = (int64_t)h * c.x, hy = (int64_t)h * c.y;
                oc |= (hx + (int64_t)(ofx + 1) * c.z < 0 ? 2u : 0u) | (hx - (int64_t)(sw + 1 - ofx) * c.z > 0 ? 4u : 0u) |
                      (hy + (int64_t)(ofy + 1) * c.z < 0 ? 8u : 0u) | (hy - (int64_t)(sh + 1 - ofy) * c.z > 0 ? 16u : 0u);
            }
            all &= oc;
        }
        if (all) return;
    }

    uint16_t litFlag = 0;
#if PSXSPLASH_FEATURE_LIGHTS
    // Lit at the triangle's own corners, before the cut, as splitTriangle does:
    // the shade does not depend on where the screen edge cuts it. After the
    // last read of V0-V2 and MAC, which this overwrites.
    if (UNLIKELY(m_objLit) && !(tri.flags & SPLIT_LIT_FLAG)) {
        psyqo::Color lit[3] = {tri.colorA, tri.colorB, tri.colorC};
        lightTriangle(tri, lit);
        for (int i = 0; i < 3; i++) { poly[i].r = lit[i].r; poly[i].g = lit[i].g; poly[i].b = lit[i].b; }
        litFlag = SPLIT_LIT_FLAG;
    }
#endif

    // Fast path: a triangle no plane cuts, which is most of them (near the
    // camera, not crossing the near plane): project the corners and draw it
    // whole. Inside a plane is tested on the projection, exactly as the plane
    // distance would: floor(v) >= X0 iff v >= X0, and floor(v) < X1 implies
    // v < X1 (a corner landing on X1 itself takes the slow path). The GTE's
    // own SXY is within a pixel or two of floor(v), so it must be 3 pixels in.
    bool fast = h < 512;
    for (int i = 0; i < 3 && fast; i++) {
        const ClipVert& c = poly[i];
        sz[i] = c.z > 0xffff ? 0xffff : c.z;
        if (c.z < CLIP_NEAR_Z) {
            fast = false;
        } else if (c.gte) {
            sxy[i] = c.sxy;
            fast = c.sxy.x >= X0 + 3 && c.sxy.x <= X1 - 3 && c.sxy.y >= Y0 + 3 && c.sxy.y <= Y1 - 3;
        } else {
            // |x|, |y| < 2^22 and H < 512 keep x*H and y*H inside 32 bits;
            // z < 2^21 is the projection loop's bound, below which it does not
            // halve, so this is its result to the bit.
            fast = c.z < (1 << 21) && (uint32_t)(c.x + (1 << 22)) < (2u << 22) &&
                   (uint32_t)(c.y + (1 << 22)) < (2u << 22);
            if (fast) {
                int32_t sx = ofx + floorDiv(c.x * h, c.z), sy = ofy + floorDiv(c.y * h, c.z);
                sxy[i].x = (int16_t)sx;
                sxy[i].y = (int16_t)sy;
                fast = sx >= X0 && sx < X1 && sy >= Y0 && sy < Y1;
            }
        }
    }

    if (!fast) {
        for (int p = 0; p < 5; p++) {
            int64_t d[8];
            int inside = 0;
            if (p == 0) {
                for (int i = 0; i < n; i++) {
                    d[i] = poly[i].z - CLIP_NEAR_Z;
                    inside += d[i] >= 0;
                }
            } else {
                const int32_t k = sideK[p - 1], c = sideC[p - 1];
                const bool useY = p >= 3;
                for (int i = 0; i < n; i++) {
                    d[i] = (int64_t)k * (useY ? poly[i].y : poly[i].x) + (int64_t)c * poly[i].z;
                    inside += d[i] >= 0;
                }
            }
            if (inside == n) continue;
            if (inside == 0) return;
            int m = 0;
            for (int i = 0; i < n; i++) {
                int j = i + 1 == n ? 0 : i + 1;
                bool inI = d[i] >= 0, inJ = d[j] >= 0;
                if (inI) next[m++] = poly[i];
                if (inI == inJ) continue;
                const ClipVert& a = inI ? poly[i] : poly[j];
                const ClipVert& b = inI ? poly[j] : poly[i];
                int64_t da = inI ? d[i] : d[j];     // >= 0
                int64_t db = -(inI ? d[j] : d[i]);  // > 0
                // t = da / (da + db) in 12 bits, with 32-bit division only.
                while ((uint64_t)(da + db) >> 18) {
                    da >>= 4;
                    db >>= 4;
                }
                int32_t t = ((int32_t)da << 12) / (int32_t)(da + db);
                ClipVert& c = next[m++];
                c.x = clipLerpWide(a.x, b.x, t);
                c.y = clipLerpWide(a.y, b.y, t);
                c.z = clipLerpWide(a.z, b.z, t);
                c.u = (uint8_t)clipLerp(a.u, b.u, t);
                c.v = (uint8_t)clipLerp(a.v, b.v, t);
                c.r = (uint8_t)clipLerp(a.r, b.r, t);
                c.g = (uint8_t)clipLerp(a.g, b.g, t);
                c.b = (uint8_t)clipLerp(a.b, b.b, t);
                c.eu = (uint8_t)clipLerp(a.eu, b.eu, t);
                c.ev = (uint8_t)clipLerp(a.ev, b.ev, t);
                c.gte = false;
            }
            ClipVert* t = poly; poly = next; next = t;
            n = m;
        }

        // Project: sx = OFX + x*H/z, sy = OFY + y*H/z. Every corner is inside the
        // inset box, so |x*H| <= 512*z and |y*H| <= 256*z (give or take the
        // rounding of a few units); halving x, y and z together until z < 2^21
        // keeps x*H and y*H under 2^30, inside 32 bits, and the ratio unchanged.
        for (int i = 0; i < n; i++) {
            const ClipVert& c = poly[i];
            sz[i] = c.z > 0xffff ? 0xffff : c.z;
            if (c.gte) {
                sxy[i] = c.sxy;
                continue;
            }
            int32_t x = c.x, y = c.y, z = c.z;
            while (z >= (1 << 21)) {
                x >>= 1;
                y >>= 1;
                z >>= 1;
            }
            sxy[i].x = (int16_t)(ofx + floorDiv(x * h, z));
            sxy[i].y = (int16_t)(ofy + floorDiv(y * h, z));
        }
    }

    const int16_t screenW = currentScreen().width, screenH = currentScreen().height;
    for (int i = 1; i + 1 < n; i++) {
        const psyqo::Vertex& a = sxy[0];
        const psyqo::Vertex& b = sxy[i];
        const psyqo::Vertex& c = sxy[i + 1];
        // Off-screen reject against the visible screen, then the backface
        // test: the signed area nclip would give, from the software SXY.
        if ((a.x < 0 && b.x < 0 && c.x < 0) || (a.x >= screenW && b.x >= screenW && c.x >= screenW) ||
            (a.y < 0 && b.y < 0 && c.y < 0) || (a.y >= screenH && b.y >= screenH && c.y >= screenH))
            continue;
        int32_t area = (int32_t)a.x * b.y + (int32_t)b.x * c.y + (int32_t)c.x * a.y - (int32_t)a.x * c.y -
                       (int32_t)b.x * a.y - (int32_t)c.x * b.y;
        if (area <= 0) continue;
        Tri piece = tri;
        piece.flags |= litFlag;
        setCorner(piece.uvA.u, piece.uvA.v, piece.colorA, poly[0]);
        setCorner(piece.uvB.u, piece.uvB.v, piece.colorB, poly[i]);
        setCorner(piece.uvC.u, piece.uvC.v, piece.colorC, poly[i + 1]);
        // Ordering-table depth: the piece's deepest view z, floored as processTriangle does.
        const int32_t psz[3] = {sz[0], sz[i], sz[i + 1]};
        int32_t zIndex = eastl::max(eastl::max(psz[0], psz[1]), psz[2]);
#if PSXSPLASH_FEATURE_SHADOWS
        if (zIndex > m_casterCap) zIndex = m_casterCap;
#endif
        if (zIndex < WORLD_DEPTH_MIN) zIndex = WORLD_DEPTH_MIN;
        EnvUV pieceEnv = {{poly[0].eu, poly[i].eu, poly[i + 1].eu}, {poly[0].ev, poly[i].ev, poly[i + 1].ev}};
        emitTriangle(piece, a, b, c, psz, zIndex, fogFarSZ, ot, balloc, uvOffset, env ? &pieceEnv : nullptr);
    }
}
