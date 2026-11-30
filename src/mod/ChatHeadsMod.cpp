#include "mod/ChatHeadsMod.h"

#include "ChatHeadsApi.h"
#include "mod/ChatHeadsCommands.h"

#include <chrono>
#include <cstdio>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <ll/api/Config.h>
#include <ll/api/event/EventBus.h>
#include <ll/api/event/client/ClientExitLevelEvent.h>
#include <ll/api/event/client/ClientJoinLevelEvent.h>
#include <ll/api/event/command/ClientCommandRegisterEvent.h>
#include <ll/api/event/render/UIRenderEvent.h>
#include <ll/api/io/Logger.h>
#include <ll/api/mod/NativeMod.h>
#include <ll/api/service/TargetedBedrock.h>

#include <mc/client/game/ClientInstance.h>
#include <mc/client/gui/GuiData.h>
#include <mc/client/gui/screens/ScreenView.h>
#include <mc/client/multiplayer/ClientLevel.h>

namespace chatheads {
namespace {

constexpr double kForcedResolveRefreshSec = 0.25;

double steadyNowSec() noexcept {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

MatchOptions matchOptionsFrom(HeadConfig const& cfg) {
    MatchOptions o;
    o.scanText           = cfg.scanText;
    o.scanSystemMessages = cfg.scanSystemMessages;
    return o;
}

} // namespace

ChatHeadsMod& ChatHeadsMod::instance() noexcept {
    static ChatHeadsMod inst;
    return inst;
}

bool ChatHeadsMod::isJavaChatLoaded() noexcept { return GetModuleHandleW(L"JavaChat.dll") != nullptr; }

bool ChatHeadsMod::load() {
    mSelf = ll::mod::NativeMod::current();
    if (!mSelf) return false;
    mConfigPath = mSelf->getConfigDir() / "config.json";

    HeadConfig cfg;
    try {
        if (!ll::config::loadConfig(cfg, mConfigPath)) {
            cfg.sanitize();
            ll::config::saveConfig(cfg, mConfigPath);
        }
    } catch (std::exception const& e) {
        mSelf->getLogger().warn("ChatHeads: invalid config ({}); using defaults", e.what());
        cfg = HeadConfig{};
        try {
            ll::config::saveConfig(cfg, mConfigPath);
        } catch (...) {
        }
    }
    cfg.sanitize();
    {
        std::lock_guard lock(mConfigMutex);
        mConfig = cfg;
    }
    mEnabledFlag.store(cfg.enabled);
    mHeadSize.store(cfg.headSize);
    mHeadGap.store(cfg.headGap);
    mSelf->getLogger().info("ChatHeads loaded (config: {})", mConfigPath.string());
    return true;
}

bool ChatHeadsMod::enable() {
    if (!mSelf) return false;
    mShutdown.store(false);
    auto& bus = ll::event::EventBus::getInstance();

    // Keep the face cache warm even before any chat line asks for it, so players who leave
    // right after talking still have a head.
    mRenderListener = bus.emplaceListener<ll::event::render::AfterUIRenderEvent>(
        [this](ll::event::render::AfterUIRenderEvent& ev) {
            if (mShutdown.load(std::memory_order_relaxed) || !mEnabledFlag.load(std::memory_order_relaxed)) return;
            try {
                auto const name = ev.screenView().getScreenName();
                if (name != "hud_screen" && name != "chat_screen") return;
                refreshFromClient(false);
            } catch (...) {
            }
        },
        ll::event::EventPriority::Normal,
        mSelf
    );
    mCommandListener = bus.emplaceListener<ll::event::command::ClientCommandRegisterEvent>(
        [this](auto&) {
            try {
                registerChatHeadsCommands(mSelf);
            } catch (std::exception const& e) {
                mSelf->getLogger().error("ChatHeads: failed to register /chatheads: {}", e.what());
            } catch (...) {
            }
        },
        ll::event::EventPriority::Low,
        mSelf
    );
    mJoinListener = bus.emplaceListener<ll::event::client::ClientJoinLevelEvent>(
        [this](auto&) { onJoinLevel(); },
        ll::event::EventPriority::Normal,
        mSelf
    );
    mExitListener = bus.emplaceListener<ll::event::client::ClientExitLevelEvent>(
        [this](auto&) { mCache.markAllOffline(); },
        ll::event::EventPriority::Normal,
        mSelf
    );

    mSelf->getLogger().info(
        "ChatHeads enabled (JavaChat {}; API v{})",
        isJavaChatLoaded() ? "detected" : "not detected yet",
        CHATHEADS_API_VERSION
    );
    return true;
}

bool ChatHeadsMod::disable() {
    mShutdown.store(true);
    auto& bus = ll::event::EventBus::getInstance();
    for (auto* l : {&mRenderListener, &mCommandListener, &mJoinListener, &mExitListener}) {
        if (*l) {
            bus.removeListener(*l);
            l->reset();
        }
    }
    try {
        mCache.clear();
    } catch (...) {
    }
    return true;
}

void ChatHeadsMod::onJoinLevel() {
    mCache.markAllOffline();
    if (isJavaChatLoaded() || mHintShown.exchange(true)) return;
    if (!configCopy().showJavaChatHint) return;
    try {
        auto client = ll::service::getClientInstance();
        if (!client) return;
        auto gui = client->getGuiData();
        gui->displayClientMessage(
            "\xC2\xA7" "e[ChatHeads] \xC2\xA7" "7Heads are drawn through \xC2\xA7" "fJavaChat\xC2\xA7"
            "7, which is not installed. Get it with \xC2\xA7" "blip install github.com/sh-ayu/JavaChat\xC2\xA7"
            "7 (hide this hint: showJavaChatHint=false).",
            std::nullopt,
            false
        );
    } catch (...) {
    }
}

HeadConfig ChatHeadsMod::configCopy() {
    std::lock_guard lock(mConfigMutex);
    return mConfig;
}

void ChatHeadsMod::saveConfigLocked() {
    mConfig.sanitize();
    mEnabledFlag.store(mConfig.enabled);
    mHeadSize.store(mConfig.headSize);
    mHeadGap.store(mConfig.headGap);
    try {
        if (!ll::config::saveConfig(mConfig, mConfigPath) && mSelf) {
            mSelf->getLogger().warn("ChatHeads: failed to save {}", mConfigPath.string());
        }
    } catch (...) {
    }
}

void ChatHeadsMod::refreshFromClient(bool force) {
    auto client = ll::service::getClientInstance();
    if (!client) return;
    ClientLevel* level = client->getLevel();
    if (!level) return;
    mCache.refresh(*level, configCopy(), steadyNowSec(), force);
}

bool ChatHeadsMod::isActive() const noexcept {
    return !mShutdown.load(std::memory_order_relaxed) && mEnabledFlag.load(std::memory_order_relaxed);
}

std::optional<std::string>
ChatHeadsMod::resolveSender(int type, std::string_view user, std::string_view xuid, std::string_view text) {
    if (!isActive()) return std::nullopt;
    HeadConfig cfg = configCopy();
    refreshFromClient(false);
    auto hit = mCache.resolve(type, user, xuid, text, matchOptionsFrom(cfg));
    double const now = steadyNowSec();
    if (!hit && (!user.empty() || !xuid.empty())
        && (mLastForcedResolveRefresh < 0.0 || now - mLastForcedResolveRefresh >= kForcedResolveRefreshSec)) {
        // A brand-new player may talk before our throttled scan saw them. Rate-limited so bursts of
        // unmatched senders (chat relays, history replay) don't rehash every skin per message.
        mLastForcedResolveRefresh = now;
        refreshFromClient(true);
        hit = mCache.resolve(type, user, xuid, text, matchOptionsFrom(cfg));
    }
    if (cfg.verboseLog && mSelf) {
        std::string snippet = stripFormatting(text).substr(0, 80);
        mSelf->getLogger().info(
            "resolve type={} user='{}' xuid='{}' text='{}' -> {}",
            type,
            stripFormatting(user),
            xuid,
            snippet,
            hit ? *hit : std::string("(none)")
        );
    }
    return hit;
}

bool ChatHeadsMod::drawHead(
    MinecraftUIRenderContext& ctx,
    std::string_view          key,
    float                     x,
    float                     y,
    float                     size,
    float                     alpha
) {
    if (!isActive()) return false;
    return mCache.draw(ctx, key, x, y, size, alpha, configCopy(), steadyNowSec());
}

float ChatHeadsMod::headSize() const noexcept { return mHeadSize.load(std::memory_order_relaxed); }
float ChatHeadsMod::headGap() const noexcept { return mHeadGap.load(std::memory_order_relaxed); }

std::string ChatHeadsMod::describeHelp() const {
    return "ChatHeads commands:\n"
           "/chatheads status - show state and cache stats\n"
           "/chatheads toggle - enable/disable heads\n"
           "/chatheads reload - reload config.json\n"
           "/chatheads clear - drop cached faces/textures\n"
           "/chatheads mode <auto|texture|pixels> - head renderer\n"
           "/chatheads hat <true|false> - draw the hat/overlay layer\n"
           "/chatheads scan <true|false> - detect names in server-formatted chat\n"
           "/chatheads system <true|false> - also detect names in system lines\n"
           "/chatheads size <6..16> - head size in GUI px";
}

std::string ChatHeadsMod::describeStatus() {
    HeadConfig cfg = configCopy();
    auto       st  = mCache.stats();
    bool const jc  = isJavaChatLoaded();
    char       buf[512];
    std::snprintf(
        buf,
        sizeof(buf),
        "ChatHeads: %s | mode=%s hat=%s scan=%s system=%s size=%.0f\n"
        "cache: %zu faces (%zu online, %zu textures, %zu texture failures)\n"
        "JavaChat: %s",
        cfg.enabled ? "enabled" : "disabled",
        cfg.renderMode.c_str(),
        cfg.hatLayer ? "on" : "off",
        cfg.scanText ? "on" : "off",
        cfg.scanSystemMessages ? "on" : "off",
        cfg.headSize,
        st.cached,
        st.online,
        st.textures,
        st.failed,
        jc ? "detected (heads appear in chat; /jchat heads <true|false>)"
           : "NOT installed - heads are rendered by JavaChat (lip install github.com/sh-ayu/JavaChat)"
    );
    return buf;
}

bool ChatHeadsMod::toggleEnabled() {
    std::lock_guard lock(mConfigMutex);
    mConfig.enabled = !mConfig.enabled;
    saveConfigLocked();
    return mConfig.enabled;
}

bool ChatHeadsMod::reloadConfig(std::string& msg) {
    HeadConfig cfg;
    try {
        ll::config::loadConfig(cfg, mConfigPath);
    } catch (std::exception const& e) {
        msg = std::string("ChatHeads: reload failed: ") + e.what();
        return false;
    }
    cfg.sanitize();
    {
        std::lock_guard lock(mConfigMutex);
        mConfig = cfg;
        saveConfigLocked();
    }
    refreshFromClient(true);
    msg = "ChatHeads: config reloaded";
    return true;
}

void ChatHeadsMod::clearCache() {
    mCache.clear();
    refreshFromClient(true);
}

std::string ChatHeadsMod::setRenderMode(std::string const& mode) {
    std::lock_guard lock(mConfigMutex);
    mConfig.renderMode = mode;
    saveConfigLocked();
    return mConfig.renderMode;
}

void ChatHeadsMod::setHatLayer(bool v) {
    {
        std::lock_guard lock(mConfigMutex);
        mConfig.hatLayer = v;
        saveConfigLocked();
    }
    refreshFromClient(true);
}

void ChatHeadsMod::setScanText(bool v) {
    std::lock_guard lock(mConfigMutex);
    mConfig.scanText = v;
    saveConfigLocked();
}

void ChatHeadsMod::setScanSystemMessages(bool v) {
    std::lock_guard lock(mConfigMutex);
    mConfig.scanSystemMessages = v;
    saveConfigLocked();
}

float ChatHeadsMod::setHeadSize(float v) {
    std::lock_guard lock(mConfigMutex);
    mConfig.headSize = v;
    saveConfigLocked();
    return mConfig.headSize;
}

} // namespace chatheads
