#include "mod/HeadCache.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <span>
#include <utility>

#include <ll/api/mod/NativeMod.h>
#include <mc/client/multiplayer/ClientLevel.h>
#include <mc/client/renderer/TextureGroup.h>
#include <mc/client/renderer/screen/MinecraftUIRenderContext.h>
#include <mc/deps/core/container/Blob.h>
#include <mc/deps/core/file/PathView.h>
#include <mc/deps/core/image/Image.h>
#include <mc/deps/core/image/ImageFormat.h>
#include <mc/deps/core/image/ImageUsage.h>
#include <mc/deps/core/math/Color.h>
#include <mc/deps/core/resource/ResourceFileSystem.h>
#include <mc/deps/core/resource/ResourceLocation.h>
#include <mc/deps/core/string/HashedString.h>
#include <mc/deps/core_graphics/ImageBuffer.h>
#include <mc/deps/json/Value.h>
#include <mc/world/actor/player/AnimatedImageData.h>
#include <mc/world/actor/player/persona/AnimatedTextureType.h>

#include "core/SkinGeometry.h"
#include "mod/LLCompat.h"
#include <mc/deps/input/RectangleArea.h>
#include <mc/deps/minecraft_renderer/renderer/BedrockTexture.h>
#include <mc/deps/minecraft_renderer/renderer/BedrockTextureData.h>
#include <mc/deps/minecraft_renderer/renderer/IsMissingTexture.h>
#include <mc/deps/minecraft_renderer/renderer/TextureLoadState.h>
#include <mc/deps/minecraft_renderer/renderer/TexturePtr.h>
#include <mc/platform/UUID.h>
#include <mc/util/ThreadOwner.h>
#include <mc/world/actor/player/PlayerListEntry.h>
#include <mc/world/actor/player/SerializedSkinImpl.h>
#include <mc/world/actor/player/SerializedSkinRef.h>
#include <mc/world/actor/player/SkinImage.h>

using llcompat::raw;

namespace chatheads {
namespace {

constexpr double kRefreshIntervalSec = 1.0;
constexpr int    kMaxTextureFails    = 3;

ResourceLocation makeLocation(std::string const& path) {
    return ResourceLocation(Core::PathView{path}, ResourceFileSystem::Raw);
}

bool isTextureLoaded(mce::TexturePtr const& tex) noexcept {
    auto const& data = tex.mClientTexture.get();
    if (!data || data->mIsMissingTexture == IsMissingTexture::Yes) return false;
    auto state = static_cast<unsigned char>(static_cast<TextureLoadState>(data->mTextureLoadState));
    return (state & static_cast<unsigned char>(TextureLoadState::LoadedBit)) != 0;
}

// verboseLog only: raw RGBA (+ geometry JSON) of a skin, for offline inspection of bad heads.
void dumpSkin(
    std::filesystem::path const& dir,
    std::string const&           key,
    uint64_t                     hash,
    uint32_t                     width,
    uint32_t                     height,
    std::span<uint8_t const>     rgba,
    Json::Value const&           geometry
) noexcept {
    try {
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        std::string safe;
        for (char c : key) safe.push_back((std::isalnum(static_cast<unsigned char>(c)) || c == '_') ? c : '_');
        char tail[64];
        std::snprintf(tail, sizeof(tail), "_%016llx_%ux%u", static_cast<unsigned long long>(hash), width, height);
        std::string const base = safe + tail;
        if (std::ofstream f(dir / (base + ".rgba"), std::ios::binary); f) {
            f.write(reinterpret_cast<char const*>(rgba.data()), static_cast<std::streamsize>(rgba.size()));
        }
        if (std::ofstream f(dir / (base + ".geometry.json"), std::ios::binary); f) {
            f << geometry.toStyledString();
        }
    } catch (...) {
    }
}

// --- skin geometry (persona skins) ---------------------------------------------------------------

std::optional<std::array<float, 3>> readVec(Json::Value const& v, size_t n) {
    if (!v.isArray() || v.size() < n) return std::nullopt;
    std::array<float, 3> out{};
    for (size_t i = 0; i < n; ++i) {
        Json::Value const& c = v[static_cast<int>(i)];
        if (!c.isNumeric()) return std::nullopt;
        out[i] = static_cast<float>(c.asDouble(0.0));
    }
    return out;
}

// Polygons of `bone`'s poly_mesh, with UVs normalized to a top-left origin. Empty when the bone has no
// usable mesh (cube-based bones keep the classic atlas path).
std::vector<MeshPoly> readBoneMesh(Json::Value const& bone) {
    std::vector<MeshPoly> polys;
    if (!bone.isObject() || !bone.isMember("poly_mesh")) return polys;
    Json::Value const& mesh = bone["poly_mesh"];
    if (!mesh.isObject()) return polys;
    // Bedrock writes normalized mesh UVs bottom-up; pixel UVs are not used by persona meshes.
    if (!mesh.isMember("normalized_uvs") || !mesh["normalized_uvs"].asBool(false)) return polys;
    Json::Value const& positions = mesh["positions"];
    Json::Value const& uvs       = mesh["uvs"];
    Json::Value const& list      = mesh["polys"];
    if (!positions.isArray() || !uvs.isArray()) return polys;

    auto addPoly = [&](std::vector<std::pair<uint32_t, uint32_t>> const& verts) {
        MeshPoly p;
        for (auto [pi, ui] : verts) {
            if (pi >= positions.size() || ui >= uvs.size()) return;
            auto pos = readVec(positions[static_cast<int>(pi)], 3);
            auto uv  = readVec(uvs[static_cast<int>(ui)], 2);
            if (!pos || !uv) return;
            p.pos.push_back(*pos);
            p.uv.push_back({(*uv)[0], 1.0f - (*uv)[1]});
        }
        polys.push_back(std::move(p));
    };

    if (list.isArray()) {
        for (uint32_t i = 0; i < list.size(); ++i) {
            Json::Value const& poly = list[static_cast<int>(i)];
            if (!poly.isArray()) continue;
            std::vector<std::pair<uint32_t, uint32_t>> verts;
            for (uint32_t k = 0; k < poly.size(); ++k) {
                auto idx = readVec(poly[static_cast<int>(k)], 3); // [position, normal, uv]
                if (!idx || (*idx)[0] < 0 || (*idx)[2] < 0) {
                    verts.clear();
                    break;
                }
                verts.emplace_back(static_cast<uint32_t>((*idx)[0]), static_cast<uint32_t>((*idx)[2]));
            }
            if (!verts.empty()) addPoly(verts);
        }
    } else if (list.isString()) {
        std::string const kind = list.asString("");
        uint32_t const    n    = kind == "quad_list" ? 4 : kind == "tri_list" ? 3 : 0;
        if (n == 0) return polys;
        for (uint32_t base = 0; base + n <= positions.size(); base += n) {
            std::vector<std::pair<uint32_t, uint32_t>> verts;
            for (uint32_t k = 0; k < n; ++k) verts.emplace_back(base + k, base + k);
            addPoly(verts);
        }
    }
    return polys;
}

struct GeometryFace {
    UvRect                face;
    std::optional<UvRect> hat;
    float                 texW = 0, texH = 0;
};

// Finds the head (and hat) front in the geometry whose identifier matches `pred`.
template <class Pred>
std::optional<GeometryFace> findGeometryFace(Json::Value const& root, Pred&& pred) {
    if (!root.isObject() || !root.isMember("minecraft:geometry")) return std::nullopt;
    Json::Value const& geos = root["minecraft:geometry"];
    if (!geos.isArray()) return std::nullopt;
    for (uint32_t g = 0; g < geos.size(); ++g) {
        Json::Value const& geo = geos[static_cast<int>(g)];
        if (!geo.isObject() || !geo.isMember("description") || !geo.isMember("bones")) continue;
        Json::Value const& desc = geo["description"];
        if (!desc.isObject() || !pred(desc["identifier"].asString(""))) continue;
        GeometryFace out;
        out.texW = static_cast<float>(desc["texture_width"].asDouble(0.0));
        out.texH = static_cast<float>(desc["texture_height"].asDouble(0.0));
        Json::Value const& bones = geo["bones"];
        if (!bones.isArray()) continue;
        std::optional<UvRect> head;
        for (uint32_t b = 0; b < bones.size(); ++b) {
            Json::Value const& bone = bones[static_cast<int>(b)];
            if (!bone.isObject()) continue;
            std::string const name = bone["name"].asString("");
            if (name != "head" && name != "hat") continue;
            auto polys = readBoneMesh(bone);
            if (polys.empty()) continue;
            auto rect = frontFaceUv(polys);
            if (!rect) continue;
            if (name == "head") head = rect;
            else out.hat = rect;
        }
        if (!head) continue;
        out.face = *head;
        return out;
    }
    return std::nullopt;
}

struct FaceSource {
    FaceImage   face;
    char const* kind = "classic";
};

FaceImage extractFromGeometry(
    GeometryFace const&       geo,
    mce::Image const&         img,
    FaceExtractOptions const& opts
) {
    if (img.imageFormat != mce::ImageFormat::RGBA8Unorm) return {};
    auto const bytes = img.mImageBytes.getSpan();
    std::span<uint8_t const> rgba(bytes.data(), bytes.size());
    auto face = uvToPixels(geo.face, geo.texW, geo.texH, img.mWidth, img.mHeight);
    if (!face) return {};
    std::optional<PixelRect> hat;
    if (geo.hat) hat = uvToPixels(*geo.hat, geo.texW, geo.texH, img.mWidth, img.mHeight);
    return extractFaceAt(rgba, img.mWidth, img.mHeight, *face, hat ? &*hat : nullptr, opts);
}

// Persona skins have no head in their main atlas: the head is drawn from the animated face texture
// through the "geometry.animated_face_*" mesh. Classic skins keep the fixed atlas layout.
FaceSource extractSkinFace(SerializedSkinImpl const& skin, FaceExtractOptions const& opts) {
    FaceSource         out;
    Json::Value const& geometry = raw(skin.mGeometryData);
    mce::Image const&  main     = raw(skin.mSkinImage);

    for (auto const& anim : raw(skin.mSkinAnimatedImages)) {
        if (static_cast<persona::AnimatedTextureType>(anim.mType) != persona::AnimatedTextureType::Face) continue;
        auto geo = findGeometryFace(geometry, [](std::string const& id) {
            return id.rfind("geometry.animated_face", 0) == 0;
        });
        if (!geo) break;
        out.face = extractFromGeometry(*geo, raw(anim.mImage), opts);
        if (!out.face.empty()) {
            out.kind = "animated face";
            return out;
        }
        break;
    }

    std::string const defaultName = raw(skin.mDefaultGeometryName);
    if (auto geo = findGeometryFace(geometry, [&](std::string const& id) { return !id.empty() && id == defaultName; })) {
        out.face = extractFromGeometry(*geo, main, opts);
        if (!out.face.empty()) {
            out.kind = "geometry";
            return out;
        }
    }

    if (main.imageFormat != mce::ImageFormat::RGBA8Unorm) return out;
    auto const bytes = main.mImageBytes.getSpan();
    out.face = extractFace(std::span<uint8_t const>(bytes.data(), bytes.size()), main.mWidth, main.mHeight, opts);
    out.kind = "classic";
    return out;
}

// Changes to either the atlas or the animated face texture must re-extract the face.
uint64_t skinContentHash(SerializedSkinImpl const& skin) {
    auto const bytes = raw(skin.mSkinImage).mImageBytes.getSpan();
    uint64_t   h     = hashBytes(std::span<uint8_t const>(bytes.data(), bytes.size()));
    for (auto const& anim : raw(skin.mSkinAnimatedImages)) {
        if (static_cast<persona::AnimatedTextureType>(anim.mType) != persona::AnimatedTextureType::Face) continue;
        auto const fb = raw(anim.mImage).mImageBytes.getSpan();
        h = (h * 0x9E3779B97F4A7C15ull) ^ hashBytes(std::span<uint8_t const>(fb.data(), fb.size()));
    }
    return h;
}

} // namespace

void HeadCache::refresh(ClientLevel& level, HeadConfig const& cfg, double nowSec, bool force) {
    std::lock_guard lock(mMutex);
    void const* levelPtr = &level;
    bool        hatFlip  = (mLastHatLayer != cfg.hatLayer);
    if (!force && !hatFlip && levelPtr == mLastLevel && nowSec - mLastRefresh < kRefreshIntervalSec) return;
    mLastRefresh  = nowSec;
    mLastLevel    = levelPtr;
    mLastHatLayer = cfg.hatLayer;

    for (auto& [_, e] : mEntries) e.online = false;

    FaceExtractOptions opts;
    opts.hatLayer = cfg.hatLayer;

    auto const& list = level.getPlayerList();
    for (auto const& [uuid, ple] : list) {
        std::string key = normalizeName(raw(ple.mName));
        if (key.empty()) continue;

        auto [it, inserted] = mEntries.try_emplace(key);
        Entry& e            = it->second;
        if (inserted) {
            e.key        = key;
            mKnownDirty  = true;
        }
        if (e.xuid != raw(ple.mXUID)) {
            e.xuid      = raw(ple.mXUID);
            mKnownDirty = true;
        }
        e.displayName = raw(ple.mName);
        e.online      = true;
        if (e.lastUsedSec <= 0.0) e.lastUsedSec = nowSec;

        auto const& skin = raw(ple.mSkin).mSkinImpl;
        if (!skin) continue;

        try {
            SerializedSkinImpl const& skinData = skin->mObject;
            mce::Image const& img = raw(skinData.mSkinImage);
            auto const bytes = img.mImageBytes.getSpan();
            std::span<uint8_t const> rgba(bytes.data(), bytes.size());
            // A skin can finish loading without replacing its player-list reference.
            uint64_t const hash = skinContentHash(skinData);
            bool const logThis  = cfg.verboseLog && e.loggedSkinHash != hash;
            if (logThis) {
                // Diagnostic for heads that look wrong: one line (and one dump) per distinct skin.
                e.loggedSkinHash = hash;
                if (auto self = ll::mod::NativeMod::current()) {
                    self->getLogger().info(
                        "skin '{}': {}x{} format={} bytes={} persona={} geometry='{}'",
                        e.displayName,
                        img.mWidth,
                        img.mHeight,
                        static_cast<int>(img.imageFormat),
                        bytes.size(),
                        static_cast<bool>(skin->mObject.mIsPersona),
                        std::string(raw(skin->mObject.mDefaultGeometryName))
                    );
                    dumpSkin(self->getModDir() / "debug", e.key, hash, img.mWidth, img.mHeight, rgba,
                        raw(skinData.mGeometryData));
                    for (auto const& anim : raw(skinData.mSkinAnimatedImages)) {
                        mce::Image const& ai = raw(anim.mImage);
                        auto const        ab = ai.mImageBytes.getSpan();
                        self->getLogger().info(
                            "animated '{}': type={} {}x{} format={} frames={}",
                            e.displayName,
                            static_cast<int>(static_cast<persona::AnimatedTextureType>(anim.mType)),
                            ai.mWidth,
                            ai.mHeight,
                            static_cast<int>(ai.imageFormat),
                            static_cast<float>(anim.mFrames)
                        );
                        dumpSkin(self->getModDir() / "debug", e.key + "_anim" + std::to_string(static_cast<int>(static_cast<persona::AnimatedTextureType>(anim.mType))),
                            hash, ai.mWidth, ai.mHeight, std::span<uint8_t const>(ab.data(), ab.size()), Json::Value());
                    }
                }
            }
            if (!e.face.empty() && e.skinHash == hash && e.skinWidth == img.mWidth && e.skinHeight == img.mHeight
                && e.faceHatEnabled == cfg.hatLayer) {
                continue;
            }
            FaceSource src  = extractSkinFace(skinData, opts);
            FaceImage  face = std::move(src.face);
            if (logThis) {
                if (auto self = ll::mod::NativeMod::current()) {
                    self->getLogger().info("face '{}': {} ({})", e.displayName, src.kind, face.empty() ? "none" : "ok");
                }
            }
            if (face.empty()) continue;
            auto runs      = buildRuns(face, 8);
            e.skinHash     = hash;
            e.skinWidth    = img.mWidth;
            e.skinHeight   = img.mHeight;
            e.faceHatEnabled = cfg.hatLayer;
            e.faceVersion  = ++mFaceSerial;
            e.face         = std::move(face);
            e.runs         = std::move(runs);
            e.textureReady = false;
            e.textureFails = 0;
        } catch (...) {
        }
    }

    evictLocked(static_cast<size_t>(cfg.maxCachedHeads));
    if (mKnownDirty) rebuildKnownLocked();
}

void HeadCache::evictLocked(size_t maxEntries) {
    while (mEntries.size() > maxEntries) {
        auto victim = mEntries.end();
        for (auto it = mEntries.begin(); it != mEntries.end(); ++it) {
            if (it->second.online) continue;
            if (victim == mEntries.end() || it->second.lastUsedSec < victim->second.lastUsedSec) victim = it;
        }
        if (victim == mEntries.end()) break; // everyone is online; keep them
        if (!victim->second.texturePath.empty()) queueUnloadLocked(victim->second.texturePath);
        mEntries.erase(victim);
        mKnownDirty = true;
    }
}

void HeadCache::rebuildKnownLocked() {
    mKnown.clear();
    mKnown.reserve(mEntries.size());
    for (auto const& [key, e] : mEntries) {
        // History resolves the sender once. A face can become available after the message arrives.
        mKnown.push_back({key, e.xuid});
    }
    // Deterministic order: online first doesn't matter for matching (earliest/longest wins).
    std::sort(mKnown.begin(), mKnown.end(), [](KnownPlayer const& a, KnownPlayer const& b) { return a.key < b.key; });
    mKnownDirty = false;
}

std::optional<std::string> HeadCache::resolve(
    int                 messageType,
    std::string_view    username,
    std::string_view    authorXuid,
    std::string_view    text,
    MatchOptions const& opts
) {
    std::lock_guard lock(mMutex);
    if (mKnownDirty) rebuildKnownLocked();
    auto idx = resolveSender(messageType, username, authorXuid, text, mKnown, opts);
    if (!idx) return std::nullopt;
    return mKnown[*idx].key;
}

void HeadCache::queueUnloadLocked(std::string path) { mPendingUnloads.push_back(std::move(path)); }

void HeadCache::flushUnloadsLocked(mce::TextureGroup& group) {
    for (auto const& path : mPendingUnloads) {
        try {
            group.unloadTexture(makeLocation(path), false);
        } catch (...) {
        }
    }
    mPendingUnloads.clear();
}

bool HeadCache::drawTextureLocked(MinecraftUIRenderContext& ctx, Entry& e, float x, float y, float size, float alpha) {
    if (e.textureFails >= kMaxTextureFails) return false;
    std::shared_ptr<mce::TextureGroup> group = ctx.mTextureGroup;
    if (!group) return false;
    mTextureGroup = group;
    if (!mPendingUnloads.empty()) flushUnloadsLocked(*group);

    if (!e.textureReady || e.textureVersion != e.faceVersion) {
        if (!e.texturePath.empty()) {
            try {
                group->unloadTexture(makeLocation(e.texturePath), false);
            } catch (...) {
            }
        }
        e.texturePath = "chatheads/head_" + std::to_string(++mTextureSerial);
        try {
            mce::Image img(e.face.size, e.face.size, mce::ImageFormat::RGBA8Unorm, mce::ImageUsage::SRGB);
            img.setRawImage(mce::Blob(e.face.rgba.data(), e.face.rgba.size()));
            group->uploadTexture(makeLocation(e.texturePath), cg::ImageBuffer(std::move(img)));
            e.textureReady = true;
            e.textureVersion = e.faceVersion;
        } catch (...) {
            e.textureReady = false;
            ++e.textureFails;
            return false;
        }
    }

    mce::TexturePtr tex = ctx.getTexture(makeLocation(e.texturePath), false);
    if (!isTextureLoaded(tex)) {
        ++e.textureFails;
        e.textureReady = false;
        return false;
    }
    e.textureFails = 0;
    ctx.drawImage(tex.mClientTexture.get()->mClientTexture, {x, y}, {size, size}, {0.0f, 0.0f}, {1.0f, 1.0f}, false);
    static HashedString const material("ui_textured_and_glcolor");
    ctx.flushImages(mce::Color(1.0f, 1.0f, 1.0f, 1.0f), alpha, material);
    return true;
}

void HeadCache::drawPixelsLocked(
    MinecraftUIRenderContext& ctx,
    Entry const&              e,
    float                     x,
    float                     y,
    float                     size,
    float                     alpha
) {
    float const cell = size / 8.0f;
    for (auto const& run : e.runs) {
        RectangleArea a;
        a._x0 = x + cell * run.x0;
        a._y0 = y + cell * run.y;
        a._x1 = x + cell * (run.x0 + run.len);
        a._y1 = y + cell * (run.y + 1);
        mce::Color c(
            static_cast<float>((run.argb >> 16) & 0xFF) / 255.0f,
            static_cast<float>((run.argb >> 8) & 0xFF) / 255.0f,
            static_cast<float>(run.argb & 0xFF) / 255.0f,
            1.0f
        );
        float a8 = static_cast<float>((run.argb >> 24) & 0xFF) / 255.0f;
        ctx.fillRectangle(a, c, alpha * a8);
    }
}

bool HeadCache::draw(
    MinecraftUIRenderContext& ctx,
    std::string_view          key,
    float                     x,
    float                     y,
    float                     size,
    float                     alpha,
    HeadConfig const&         cfg,
    double                    nowSec
) {
    if (alpha <= 0.001f || !(size > 0.0f)) return false;
    std::lock_guard lock(mMutex);
    auto it = mEntries.find(std::string(key));
    if (it == mEntries.end() || it->second.face.empty()) return false;
    Entry& e      = it->second;
    e.lastUsedSec = nowSec;

    // Snap to whole GUI pixels so the 8x8 grid stays crisp.
    x = std::round(x);
    y = std::round(y);

    bool const wantTexture = cfg.renderMode != "pixels";
    if (wantTexture) {
        try {
            if (drawTextureLocked(ctx, e, x, y, size, alpha)) return true;
        } catch (...) {
            ++e.textureFails;
        }
        if (cfg.renderMode == "texture") return false;
    }
    drawPixelsLocked(ctx, e, x, y, size, alpha);
    return true;
}

void HeadCache::clear() {
    std::lock_guard lock(mMutex);
    for (auto& [_, e] : mEntries) {
        if (!e.texturePath.empty()) queueUnloadLocked(e.texturePath);
    }
    mEntries.clear();
    mKnown.clear();
    mKnownDirty  = true;
    mLastRefresh = -1.0;
    mLastLevel   = nullptr;
    if (auto group = mTextureGroup.lock()) flushUnloadsLocked(*group);
}

void HeadCache::markAllOffline() {
    std::lock_guard lock(mMutex);
    for (auto& [_, e] : mEntries) e.online = false;
    mLastLevel   = nullptr;
    mLastRefresh = -1.0;
}

HeadCache::Stats HeadCache::stats() {
    std::lock_guard lock(mMutex);
    Stats s;
    s.cached = mEntries.size();
    for (auto const& [_, e] : mEntries) {
        if (e.online) ++s.online;
        if (e.textureReady) ++s.textures;
        if (e.textureFails >= kMaxTextureFails) ++s.failed;
    }
    return s;
}

} // namespace chatheads
