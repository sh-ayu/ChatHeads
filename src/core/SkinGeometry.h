#pragma once

#include "core/HeadFace.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace chatheads {

// One polygon of a Bedrock "poly_mesh" bone, already resolved to positions and UVs.
// UVs are normalized with a top-left origin (Bedrock stores normalized mesh UVs bottom-up; flip on read).
struct MeshPoly {
    std::vector<std::array<float, 3>> pos;
    std::vector<std::array<float, 2>> uv;
};

struct UvRect {
    float u0 = 0, v0 = 0, u1 = 0, v1 = 0; // normalized, top-left origin
};

// The front of a head mesh is the face at its smallest z (models face -z / north). Returns the UV bounds
// of the polygons lying in that plane, or nothing when the mesh has no such face.
std::optional<UvRect> frontFaceUv(std::span<MeshPoly const> polys);

// Maps a normalized UV rect to pixels of the first frame of a texture. The geometry describes a
// `texW` x `texH` frame; animated textures stack frames, so the frame scale is the smaller axis ratio.
// Requires a square result whose side is a multiple of 8.
std::optional<PixelRect>
uvToPixels(UvRect const& uv, float texW, float texH, uint32_t imageW, uint32_t imageH);

} // namespace chatheads
