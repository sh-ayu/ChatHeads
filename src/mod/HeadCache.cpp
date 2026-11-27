#include "mod/HeadCache.h"

#include <algorithm>
#include <cmath>
#include <span>
#include <utility>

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
        std::string key = normalizeName(ple.mName.get());
        if (key.empty()) continue;

        auto [it, inserted] = mEntries.try_emplace(key);
        Entry& e            = it->second;
        if (inserted) {
            e.key        = key;
            mKnownDirty  = true;
        }
        if (e.xuid != ple.mXUID.get()) {
            e.xuid      = ple.mXUID.get();
            mKnownDirty = true;
        }
        e.displayName = ple.mName.get();
        e.online      = true;
        if (e.lastUsedSec <= 0.0) e.lastUsedSec = nowSec;

        auto const& skin = ple.mSkin->mSkinImpl;
        if (!skin) continue;

        try {
            mce::Image const& img = skin->mObject.mSkinImage.get();
            if (img.imageFormat != mce::ImageFormat::RGBA8Unorm) continue;
            auto const bytes = img.mImageBytes.getSpan();
            std::span<uint8_t const> rgba(bytes.data(), bytes.size());
            // A skin can finish loading without replacing its player-list reference.
            uint64_t const hash = hashBytes(rgba);
            if (!e.face.empty() && e.skinHash == hash && e.skinWidth == img.mWidth && e.skinHeight == img.mHeight
                && e.faceHatEnabled == cfg.hatLayer) {
                continue;
            }
            FaceImage face = extractFace(rgba, img.mWidth, img.mHeight, opts);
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
