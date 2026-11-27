#pragma once

#include <algorithm>
#include <string>

namespace chatheads {

// Persisted as mods/ChatHeads/config/config.json via ll::config (reflection-based).
struct HeadConfig {
    int         version            = 1;
    bool        enabled            = true;
    std::string renderMode         = "auto"; // auto | texture | pixels
    bool        hatLayer           = true;
    bool        scanText           = true;   // detect names in plugin/server formatted chat
    bool        scanSystemMessages = true;   // "Steve joined the game", etc.
    float       headSize           = 8.0f;   // GUI px at font scale 1.0 (6..16)
    float       headGap            = 2.0f;   // GUI px between head and text (0..6)
    int         maxCachedHeads     = 256;    // remembered faces incl. players who left (16..2048)
    bool        showJavaChatHint   = true;   // one-time in-game hint when JavaChat is missing
    bool        verboseLog         = false;

    void sanitize() {
        if (renderMode != "auto" && renderMode != "texture" && renderMode != "pixels") renderMode = "auto";
        if (!(headSize == headSize)) headSize = 8.0f;
        if (!(headGap == headGap)) headGap = 2.0f;
        headSize       = std::clamp(headSize, 6.0f, 16.0f);
        headGap        = std::clamp(headGap, 0.0f, 6.0f);
        maxCachedHeads = std::clamp(maxCachedHeads, 16, 2048);
    }
};

} // namespace chatheads
