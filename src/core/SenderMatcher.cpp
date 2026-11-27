#include "core/SenderMatcher.h"

#include <algorithm>
#include <array>

namespace chatheads {
namespace {

bool isNameChar(unsigned char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

char lowerAscii(char c) noexcept { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

size_t utf8Len(unsigned char lead) noexcept {
    if (lead < 0x80) return 1;
    if ((lead >> 5) == 0x6) return 2;
    if ((lead >> 4) == 0xE) return 3;
    if ((lead >> 3) == 0x1E) return 4;
    return 1;
}

} // namespace

std::string stripFormatting(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size();) {
        if (static_cast<unsigned char>(text[i]) == 0xC2 && i + 1 < text.size()
            && static_cast<unsigned char>(text[i + 1]) == 0xA7) {
            i += 2;
            if (i < text.size()) i += utf8Len(static_cast<unsigned char>(text[i]));
            continue;
        }
        out.push_back(text[i]);
        ++i;
    }
    return out;
}

std::string normalizeName(std::string_view name) {
    std::string s = stripFormatting(name);
    size_t      b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    size_t e = s.find_last_not_of(" \t\r\n");
    s        = s.substr(b, e - b + 1);
    for (char& c : s) c = lowerAscii(c);
    return s;
}

bool isPlayerChatType(int messageType) noexcept {
    // ChatMessage = 1, WhisperMessage = 5, TextObjectWhisperMessage = 7
    return messageType == 1 || messageType == 5 || messageType == 7;
}

std::string_view senderWindow(std::string_view plain, size_t maxScanChars) noexcept {
    static constexpr std::array<std::string_view, 6> kSeparators = {
        ": ", "> ", "\xC2\xBB", " >> ", " | ", "\xE2\x86\x92" // "»", "→"
    };
    size_t best = std::string_view::npos;
    for (auto sep : kSeparators) {
        size_t p = plain.find(sep);
        if (p != std::string_view::npos && p > 0 && p < best) best = p;
    }
    // Separator far into the line is probably part of the message body itself.
    size_t const limit = std::max<size_t>(maxScanChars * 2, 64);
    if (best != std::string_view::npos && best <= limit) return plain.substr(0, best);
    return plain.substr(0, std::min(plain.size(), maxScanChars));
}

std::optional<size_t> findNameInWindow(
    std::string_view             windowLower,
    std::span<KnownPlayer const> players,
    size_t                       minNameLen
) noexcept {
    std::optional<size_t> bestIdx;
    size_t                bestPos = std::string_view::npos;
    size_t                bestLen = 0;
    for (size_t i = 0; i < players.size(); ++i) {
        std::string_view name = players[i].key;
        if (name.size() < std::max<size_t>(minNameLen, 1)) continue;
        size_t from = 0;
        while (from < windowLower.size()) {
            size_t p = windowLower.find(name, from);
            if (p == std::string_view::npos) break;
            size_t end    = p + name.size();
            bool   leftOk = p == 0 || !isNameChar(static_cast<unsigned char>(windowLower[p - 1]));
            bool   rightOk = end >= windowLower.size() || !isNameChar(static_cast<unsigned char>(windowLower[end]));
            if (leftOk && rightOk) {
                if (p < bestPos || (p == bestPos && name.size() > bestLen)) {
                    bestIdx = i;
                    bestPos = p;
                    bestLen = name.size();
                }
                break;
            }
            from = p + 1;
        }
    }
    return bestIdx;
}

std::optional<size_t> resolveSender(
    int                          messageType,
    std::string_view             username,
    std::string_view             authorXuid,
    std::string_view             formattedText,
    std::span<KnownPlayer const> players,
    MatchOptions const&          opts
) {
    if (players.empty()) return std::nullopt;

    if (!authorXuid.empty()) {
        for (size_t i = 0; i < players.size(); ++i) {
            if (!players[i].xuid.empty() && players[i].xuid == authorXuid) return i;
        }
    }

    if (!username.empty()) {
        std::string key = normalizeName(username);
        if (!key.empty()) {
            for (size_t i = 0; i < players.size(); ++i) {
                if (players[i].key == key) return i;
            }
            // Servers sometimes put a rank/prefix into the source name ("[Admin] Steve").
            if (auto hit = findNameInWindow(key, players, 1)) return hit;
        }
    }

    if (!opts.scanText) return std::nullopt;
    if (!opts.scanSystemMessages && !isPlayerChatType(messageType)) return std::nullopt;

    std::string plain = stripFormatting(formattedText);
    for (char& c : plain) c = lowerAscii(c);
    std::string_view window = senderWindow(plain, opts.maxScanChars);
    return findNameInWindow(window, players, opts.minNameLenForScan);
}

} // namespace chatheads
