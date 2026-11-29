#pragma once

#include "mod/HeadCache.h"
#include "mod/HeadConfig.h"

#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include <ll/api/event/ListenerBase.h>

class MinecraftUIRenderContext;

namespace ll::mod {
class NativeMod;
}

namespace chatheads {

class ChatHeadsMod {
public:
    static ChatHeadsMod& instance() noexcept;

    bool load();
    bool enable();
    bool disable();

    // API surface (render thread).
    bool                       isActive() const noexcept;
    std::optional<std::string> resolveSender(int type, std::string_view user, std::string_view xuid, std::string_view text);
    bool  drawHead(MinecraftUIRenderContext& ctx, std::string_view key, float x, float y, float size, float alpha);
    float headSize() const noexcept;
    float headGap() const noexcept;

    // Commands.
    std::string describeStatus();
    std::string describeHelp() const;
    bool        toggleEnabled();
    bool        reloadConfig(std::string& msg);
    void        clearCache();
    std::string setRenderMode(std::string const& mode);
    void        setHatLayer(bool v);
    void        setScanText(bool v);
    void        setScanSystemMessages(bool v);
    float       setHeadSize(float v);

    static bool isJavaChatLoaded() noexcept;

private:
    ChatHeadsMod() = default;

    HeadConfig configCopy();
    void       saveConfigLocked();
    void       refreshFromClient(bool force);
    void       onJoinLevel();

    std::shared_ptr<ll::mod::NativeMod> mSelf;
    std::filesystem::path               mConfigPath;

    mutable std::mutex mConfigMutex;
    HeadConfig         mConfig;
    HeadCache          mCache;

    ll::event::ListenerPtr mRenderListener;
    ll::event::ListenerPtr mCommandListener;
    ll::event::ListenerPtr mJoinListener;
    ll::event::ListenerPtr mExitListener;

    std::atomic<bool>  mShutdown{true};
    std::atomic<bool>  mEnabledFlag{true};
    std::atomic<float> mHeadSize{8.0f};
    std::atomic<float> mHeadGap{2.0f};
    std::atomic<bool>  mHintShown{false};
    double             mLastForcedResolveRefresh{-1.0}; // UI thread only (see ChatHeadsApi.h)
};

} // namespace chatheads
