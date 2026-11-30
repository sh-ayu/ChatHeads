#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace chatheads {

// Square RGBA8 face image (front of the head + optional hat overlay composited on top).
struct FaceImage {
    uint32_t             size = 0; // width == height
    std::vector<uint8_t> rgba;     // size * size * 4

    bool     empty() const noexcept { return size == 0 || rgba.size() != size_t(size) * size * 4; }
    uint32_t pixel(uint32_t x, uint32_t y) const noexcept; // packed 0xAARRGGBB
};

struct FaceExtractOptions {
    bool     hatLayer   = true; // composite the hat/overlay layer
    uint32_t minOutSize = 32;   // nearest-upscale small faces to at least this (keeps pixels crisp)
};

// Extracts the 8x8 (scaled for HD skins) face from a Minecraft skin atlas.
// Accepts RGBA8 skins whose width is a multiple of 64 and height is width or width/2
// (classic 64x32, 64x64, 128x128, ...). Returns an empty image on unsupported input.
FaceImage extractFace(
    std::span<uint8_t const> rgba,
    uint32_t                 width,
    uint32_t                 height,
    FaceExtractOptions const& opts = {}
);

// A square region of a texture, in pixels.
struct PixelRect {
    uint32_t x = 0, y = 0, size = 0;
};

// Crops the face at `face` (and composites the overlay at `hat`, when given and the same size) from any
// RGBA8 texture. Used for skins whose head is not in the classic atlas position (persona skins draw the
// head from their animated face texture). `face.size` must be a multiple of 8. Empty on bad input.
FaceImage extractFaceAt(
    std::span<uint8_t const>  rgba,
    uint32_t                  width,
    uint32_t                  height,
    PixelRect                 face,
    PixelRect const*          hat,
    FaceExtractOptions const& opts = {}
);

// Cheap content hash used to detect skin changes without keeping the whole atlas.
uint64_t hashBytes(std::span<uint8_t const> bytes) noexcept;

// Horizontal runs of identical opaque colors, for the rectangle-fill fallback renderer.
struct FaceRun {
    uint8_t  x0, y, len;
    uint32_t argb;
};
std::vector<FaceRun> buildRuns(FaceImage const& face, uint32_t logicalSize = 8);

} // namespace chatheads
