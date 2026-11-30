#include "core/HeadFace.h"

#include <algorithm>

namespace chatheads {
namespace {

struct Px {
    uint8_t r, g, b, a;
};

Px readPx(std::span<uint8_t const> rgba, uint32_t width, uint32_t x, uint32_t y) noexcept {
    size_t i = (size_t(y) * width + x) * 4;
    return {rgba[i], rgba[i + 1], rgba[i + 2], rgba[i + 3]};
}

// Standard "source over" for an opaque destination.
Px blendOver(Px dst, Px src) noexcept {
    if (src.a == 255) return src;
    if (src.a == 0) return dst;
    auto mix = [&](uint8_t d, uint8_t s) -> uint8_t {
        return static_cast<uint8_t>((s * src.a + d * (255 - src.a) + 127) / 255);
    };
    return {mix(dst.r, src.r), mix(dst.g, src.g), mix(dst.b, src.b), 255};
}

FaceImage composeFace(
    std::span<uint8_t const>  rgba,
    uint32_t                  width,
    PixelRect                 face,
    PixelRect const*          hat,
    bool                      legacy,
    FaceExtractOptions const& opts
);

} // namespace

uint32_t FaceImage::pixel(uint32_t x, uint32_t y) const noexcept {
    if (empty() || x >= size || y >= size) return 0;
    size_t i = (size_t(y) * size + x) * 4;
    return (uint32_t(rgba[i + 3]) << 24) | (uint32_t(rgba[i]) << 16) | (uint32_t(rgba[i + 1]) << 8)
         | uint32_t(rgba[i + 2]);
}

FaceImage extractFace(
    std::span<uint8_t const>  rgba,
    uint32_t                  width,
    uint32_t                  height,
    FaceExtractOptions const& opts
) {
    FaceImage out;
    if (width < 64 || width % 64 != 0) return out;
    if (height != width && height * 2 != width) return out;
    if (rgba.size() < size_t(width) * height * 4) return out;

    uint32_t const scale    = width / 64;
    uint32_t const faceSize = 8 * scale;
    uint32_t const faceX    = 8 * scale;
    uint32_t const faceY    = 8 * scale;
    uint32_t const hatX     = 40 * scale;
    uint32_t const hatY     = 8 * scale;
    bool const     legacy   = (height * 2 == width);

    // Legacy 64x32 skins: Java treats a fully opaque hat region as "no hat" (Notch transparency).
    bool useHat = opts.hatLayer;
    if (useHat && legacy) {
        bool anyTransparent = false;
        for (uint32_t y = 0; y < faceSize && !anyTransparent; ++y)
            for (uint32_t x = 0; x < faceSize; ++x)
                if (readPx(rgba, width, hatX + x, hatY + y).a < 128) {
                    anyTransparent = true;
                    break;
                }
        if (!anyTransparent) useHat = false;
    }

    PixelRect const hat{hatX, hatY, faceSize};
    return composeFace(rgba, width, {faceX, faceY, faceSize}, useHat ? &hat : nullptr, legacy, opts);
}

FaceImage extractFaceAt(
    std::span<uint8_t const>  rgba,
    uint32_t                  width,
    uint32_t                  height,
    PixelRect                 face,
    PixelRect const*          hat,
    FaceExtractOptions const& opts
) {
    auto fits = [&](PixelRect const& r) {
        return r.size > 0 && r.x <= width && r.size <= width - r.x && r.y <= height && r.size <= height - r.y;
    };
    if (width == 0 || height == 0 || rgba.size() < size_t(width) * height * 4) return {};
    if (face.size % 8 != 0 || !fits(face)) return {};
    if (hat && (!opts.hatLayer || hat->size != face.size || !fits(*hat))) hat = nullptr;
    return composeFace(rgba, width, face, hat, false, opts);
}

namespace {

FaceImage composeFace(
    std::span<uint8_t const>  rgba,
    uint32_t                  width,
    PixelRect                 face,
    PixelRect const*          hat,
    bool                      legacy,
    FaceExtractOptions const& opts
) {
    FaceImage      out;
    uint32_t const faceSize = face.size;
    uint32_t       factor   = 1;
    while (faceSize * factor < opts.minOutSize && factor < 16) factor *= 2;
    out.size = faceSize * factor;
    out.rgba.assign(size_t(out.size) * out.size * 4, 0);

    bool hasFaceData = false;
    for (uint32_t y = 0; y < faceSize; ++y) {
        for (uint32_t x = 0; x < faceSize; ++x) {
            Px p = readPx(rgba, width, face.x + x, face.y + y);
            hasFaceData = hasFaceData || p.r != 0 || p.g != 0 || p.b != 0 || p.a != 0;
            p.a  = 255; // base head layer is always opaque
            if (hat) {
                Px h = readPx(rgba, width, hat->x + x, hat->y + y);
                if (legacy) h.a = h.a < 128 ? 0 : 255; // legacy skins use alpha test, not blending
                hasFaceData = hasFaceData || h.a != 0;
                p = blendOver(p, h);
            }
            for (uint32_t dy = 0; dy < factor; ++dy) {
                for (uint32_t dx = 0; dx < factor; ++dx) {
                    size_t i       = (size_t(y * factor + dy) * out.size + (x * factor + dx)) * 4;
                    out.rgba[i]     = p.r;
                    out.rgba[i + 1] = p.g;
                    out.rgba[i + 2] = p.b;
                    out.rgba[i + 3] = p.a;
                }
            }
        }
    }
    if (!hasFaceData) return {}; // An empty face region may be awaiting skin data.
    return out;
}

} // namespace

uint64_t hashBytes(std::span<uint8_t const> bytes) noexcept {
    uint64_t h = 0xcbf29ce484222325ull;
    for (uint8_t b : bytes) h = (h ^ b) * 0x100000001b3ull;
    return h ^ bytes.size();
}

std::vector<FaceRun> buildRuns(FaceImage const& face, uint32_t logicalSize) {
    std::vector<FaceRun> runs;
    if (face.empty() || logicalSize == 0 || logicalSize > 255 || face.size % logicalSize != 0) return runs;
    uint32_t const step = face.size / logicalSize;
    for (uint32_t y = 0; y < logicalSize; ++y) {
        uint32_t x = 0;
        while (x < logicalSize) {
            uint32_t c   = face.pixel(x * step, y * step);
            uint32_t end = x + 1;
            while (end < logicalSize && face.pixel(end * step, y * step) == c) ++end;
            if ((c >> 24) != 0) {
                runs.push_back({static_cast<uint8_t>(x), static_cast<uint8_t>(y), static_cast<uint8_t>(end - x), c});
            }
            x = end;
        }
    }
    return runs;
}

} // namespace chatheads
