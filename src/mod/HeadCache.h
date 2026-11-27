#pragma once

#include "core/HeadFace.h"
#include "core/SenderMatcher.h"
#include "mod/HeadConfig.h"

#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

class ClientLevel;
class MinecraftUIRenderContext;
class SerializedSkinImpl;
namespace mce {
class TextureGroup;
}
namespace Bedrock::Application {
template <typename T0, int WrongThreadBehavior>
class ThreadOwner;
}

namespace chatheads {

// Face cache keyed by normalized player name. Faces survive players leaving (LRU-bounded),
// so "Steve left the game" and scrolled-back history keep their heads.
class HeadCache {
public:
    // Re-scan the level's player list (throttled). Client/UI thread only.
    void refresh(ClientLevel& level, HeadConfig const& cfg, double nowSec, bool force = false);

    std::optional<std::string> resolve(
        int                 messageType,
        std::string_view    username,
        std::string_view    authorXuid,
        std::string_view    text,
        MatchOptions const& opts
    );

    bool draw(
        MinecraftUIRenderContext& ctx,
        std::string_view          key,
        float                     x,
        float                     y,
        float                     size,
        float                     alpha,
        HeadConfig const&         cfg,
        double                    nowSec
    );

    // Drops faces and unloads uploaded textures (next draw re-uploads).
    void clear();
    void markAllOffline();

    struct Stats {
        size_t cached   = 0;
        size_t online   = 0;
        size_t textures = 0;
        size_t failed   = 0;
    };
    Stats stats();

private:
    using SkinOwner = Bedrock::Application::ThreadOwner<SerializedSkinImpl, 0>;

    struct Entry {
        std::string              key;
        std::string              displayName;
        std::string              xuid;
        std::weak_ptr<SkinOwner> skinRef;
        uint64_t                 skinHash     = 0;
        uint64_t                 faceVersion  = 0;
        FaceImage                face;
        std::vector<FaceRun>     runs;
        std::string              texturePath;
        uint64_t                 textureVersion = 0;
        bool                     textureReady = false;
        int                      textureFails = 0;
        bool                     online       = false;
        double                   lastUsedSec  = 0.0;
    };

    void evictLocked(size_t maxEntries);
    void rebuildKnownLocked();
    bool drawTextureLocked(MinecraftUIRenderContext& ctx, Entry& e, float x, float y, float size, float alpha);
    void drawPixelsLocked(MinecraftUIRenderContext& ctx, Entry const& e, float x, float y, float size, float alpha);
    void queueUnloadLocked(std::string path);
    void flushUnloadsLocked(mce::TextureGroup& group);

    std::mutex                              mMutex;
    std::unordered_map<std::string, Entry>  mEntries;
    std::vector<KnownPlayer>                mKnown;
    bool                                    mKnownDirty    = true;
    double                                  mLastRefresh   = -1.0;
    void const*                             mLastLevel     = nullptr;
    bool                                    mLastHatLayer  = true;
    uint64_t                                mTextureSerial = 0;
    uint64_t                                mFaceSerial    = 0;
    std::vector<std::string>                mPendingUnloads;
    std::weak_ptr<mce::TextureGroup>        mTextureGroup;
};

} // namespace chatheads
