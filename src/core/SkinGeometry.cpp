#include "core/SkinGeometry.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace chatheads {

std::optional<UvRect> frontFaceUv(std::span<MeshPoly const> polys) {
    constexpr float kEps = 1e-3f;
    float           minZ = std::numeric_limits<float>::infinity();
    for (auto const& p : polys)
        for (auto const& v : p.pos) minZ = std::min(minZ, v[2]);
    if (!std::isfinite(minZ)) return std::nullopt;

    UvRect r{1, 1, 0, 0};
    bool   any = false;
    for (auto const& p : polys) {
        if (p.pos.size() < 3 || p.uv.size() != p.pos.size()) continue;
        bool front = std::all_of(p.pos.begin(), p.pos.end(), [&](auto const& v) { return std::fabs(v[2] - minZ) < kEps; });
        if (!front) continue;
        for (auto const& t : p.uv) {
            r.u0 = std::min(r.u0, t[0]);
            r.v0 = std::min(r.v0, t[1]);
            r.u1 = std::max(r.u1, t[0]);
            r.v1 = std::max(r.v1, t[1]);
        }
        any = true;
    }
    if (!any || !(r.u1 > r.u0) || !(r.v1 > r.v0) || r.u0 < -kEps || r.v0 < -kEps || r.u1 > 1 + kEps || r.v1 > 1 + kEps)
        return std::nullopt;
    return r;
}

std::optional<PixelRect> uvToPixels(UvRect const& uv, float texW, float texH, uint32_t imageW, uint32_t imageH) {
    if (!(texW >= 1.0f) || !(texH >= 1.0f) || imageW == 0 || imageH == 0) return std::nullopt;
    float const sx    = static_cast<float>(imageW) / texW;
    float const sy    = static_cast<float>(imageH) / texH;
    float const scale = std::floor(std::min(sx, sy) + 1e-4f);
    if (scale < 1.0f) return std::nullopt;
    float const frameW = texW * scale;
    float const frameH = texH * scale;

    auto px = [](float v) { return static_cast<long>(std::lround(v)); };
    long const x0 = px(uv.u0 * frameW), x1 = px(uv.u1 * frameW);
    long const y0 = px(uv.v0 * frameH), y1 = px(uv.v1 * frameH);
    long const w = x1 - x0, h = y1 - y0;
    if (x0 < 0 || y0 < 0 || w <= 0 || w != h || w % 8 != 0) return std::nullopt;
    if (x1 > static_cast<long>(imageW) || y1 > static_cast<long>(imageH)) return std::nullopt;
    return PixelRect{static_cast<uint32_t>(x0), static_cast<uint32_t>(y0), static_cast<uint32_t>(w)};
}

} // namespace chatheads
