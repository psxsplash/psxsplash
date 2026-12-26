#pragma once

#include <psyqo/gte-registers.hh>
#include <psyqo/primitives/common.hh>

namespace psxsplash {

  // Sentinel value for untextured (vertex-color-only) triangles
  static constexpr uint16_t UNTEXTURED_TPAGE = 0xFFFF;

  // Flags for tris, was going to use Utilities::BitField but I couldn't get it to be in 2 bytes
  static constexpr uint16_t ANIM_FLAG = 0x1;
  // The texture is a paletted cutout (palette entry 0 is the transparent texel),
  // so the fog pass can draw through the fog mask CLUT and skip its holes.
  static constexpr uint16_t CUTOUT_FLAG = 0x2;
  // The triangle shines: drawn again through its object's reflection texture
  // (shinemath.hh), whose shine record carries its vertex normals.
  static constexpr uint16_t SHINE_FLAG = 0x4;
  // A decal: the exporter clipped it onto the surface under it, so it is drawn
  // kDecalDepthBias buckets in front of its own depth (otdepth.hh).
  static constexpr uint16_t DECAL_FLAG = 0x8;
  // Semi-transparent: drawn over what is behind it with the GPU blend mode in
  // the next two bits, which are where the texture page word holds it too
  // (psyqo::Prim::TPageAttr::SemiTrans). A textured triangle blends only its
  // texels with the STP bit set, an untextured one everywhere.
  static constexpr uint16_t BLEND_FLAG = 0x10;
  static constexpr int BLEND_MODE_SHIFT = 5;
  // Some texels of a blended triangle have no STP and are drawn opaque: in the
  // fog it is drawn as an opaque triangle is, or those would go black.
  static constexpr uint16_t BLEND_MIXED_FLAG = 0x80;
  // Set by the renderer only, on the pieces of a split or clipped triangle, whose
  // corner colours already carry the point lights. Never in a splashpack.
  static constexpr uint16_t SPLIT_LIT_FLAG = 0x8000;

  class Tri final {
    public:
      psyqo::GTE::PackedVec3 v0, v1, v2;  
      psyqo::GTE::PackedVec3 normal;  // for the point lights; v1's and v2's own may be in vertexnormal.hh's bytes
  
      psyqo::Color colorA, colorB, colorC; 
  
      psyqo::PrimPieces::UVCoords uvA, uvB; 
      psyqo::PrimPieces::UVCoordsPadded uvC; 
  
      psyqo::PrimPieces::TPageAttr tpage; 
      uint16_t clutX;
      uint16_t clutY;
      uint16_t flags;

      /// The GPU blend mode of a triangle with BLEND_FLAG.
      psyqo::Prim::TPageAttr::SemiTrans blendMode() const {
          return static_cast<psyqo::Prim::TPageAttr::SemiTrans>((flags >> BLEND_MODE_SHIFT) & 3);
      }

      /// Returns true if this triangle has no texture (vertex-color only).
      bool isUntextured() const {
          return *reinterpret_cast<const uint16_t*>(&tpage) == UNTEXTURED_TPAGE;
      }
  };
  static_assert(sizeof(Tri) == 52, "Tri is not 52 bytes");
  static_assert(alignof(Tri) == 4, "Tri is not word aligned");

  /// Loads the corners of tri into V0-V2, in 6 reads.
  [[gnu::always_inline]] inline void loadCorners(const Tri& tri) {
      using namespace psyqo::GTE;
      typedef uint32_t __attribute__((may_alias)) Word;
      typedef uint16_t __attribute__((may_alias)) Half;
      const Word* w = reinterpret_cast<const Word*>(&tri);
      const Half* h = reinterpret_cast<const Half*>(&tri);
      const uint32_t v1yz = w[2];
      write<Register::VXY0, Unsafe>(uint32_t(w[0]));
      write<Register::VZ0, Unsafe>(uint32_t(h[2]));
      write<Register::VXY1, Unsafe>(uint32_t(h[3]) | v1yz << 16);
      write<Register::VZ1, Unsafe>(v1yz >> 16);
      write<Register::VXY2, Unsafe>(uint32_t(w[3]));
      write<Register::VZ2, Safe>(uint32_t(h[8]));
  }
  
} // namespace psxsplash
