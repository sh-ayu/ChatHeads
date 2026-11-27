// Exported C ABI (see include/ChatHeadsApi.h). Nothing here may throw across the boundary.
#include "ChatHeadsApi.h"

#include "mod/ChatHeadsMod.h"

#include <cstring>
#include <string_view>

using chatheads::ChatHeadsMod;

namespace {
std::string_view view(char const* p, size_t n) noexcept { return (p && n) ? std::string_view(p, n) : std::string_view{}; }
} // namespace

CHATHEADS_API int ChatHeads_ApiVersion(void) { return CHATHEADS_API_VERSION; }

CHATHEADS_API int ChatHeads_IsEnabled(void) {
    try {
        return ChatHeadsMod::instance().isActive() ? 1 : 0;
    } catch (...) {
        return 0;
    }
}

CHATHEADS_API size_t ChatHeads_ResolveSender(
    int         messageType,
    char const* username,
    size_t      usernameLen,
    char const* authorXuid,
    size_t      authorXuidLen,
    char const* text,
    size_t      textLen,
    char*       outKey,
    size_t      outKeyCapacity
) {
    if (!outKey || outKeyCapacity == 0) return 0;
    outKey[0] = '\0';
    try {
        auto key = ChatHeadsMod::instance().resolveSender(
            messageType,
            view(username, usernameLen),
            view(authorXuid, authorXuidLen),
            view(text, textLen)
        );
        if (!key || key->empty() || key->size() + 1 > outKeyCapacity) return 0;
        std::memcpy(outKey, key->data(), key->size());
        outKey[key->size()] = '\0';
        return key->size();
    } catch (...) {
        return 0;
    }
}

CHATHEADS_API int ChatHeads_DrawHead(
    void*       uiRenderContext,
    char const* key,
    size_t      keyLen,
    float       x,
    float       y,
    float       size,
    float       alpha
) {
    if (!uiRenderContext || !key || keyLen == 0) return 0;
    try {
        auto& ctx = *static_cast<MinecraftUIRenderContext*>(uiRenderContext);
        return ChatHeadsMod::instance().drawHead(ctx, std::string_view(key, keyLen), x, y, size, alpha) ? 1 : 0;
    } catch (...) {
        return 0;
    }
}

CHATHEADS_API float ChatHeads_HeadSize(void) { return ChatHeadsMod::instance().headSize(); }
CHATHEADS_API float ChatHeads_HeadGap(void) { return ChatHeadsMod::instance().headGap(); }
