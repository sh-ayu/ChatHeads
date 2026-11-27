#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace chatheads {

// Removes Bedrock/Java "§x" formatting codes.
std::string stripFormatting(std::string_view text);

// Strips formatting, trims whitespace and ASCII-lowercases. Used as the head cache key.
std::string normalizeName(std::string_view name);

struct KnownPlayer {
    std::string key;  // normalizeName(player name)
    std::string xuid; // may be empty
};

struct MatchOptions {
    bool   scanText           = true; // look for player names inside the message text
    bool   scanSystemMessages = true; // also scan non-chat lines ("Steve joined the game", plugin chat)
    size_t maxScanChars       = 48;   // window when no "name/message" separator is found
    size_t minNameLenForScan  = 3;    // avoid matching very short names inside random text
};

// GuiMessage::MessageType values that carry a real chat author.
bool isPlayerChatType(int messageType) noexcept;

// Returns the part of a plain (unformatted) line that precedes the message body, e.g.
// "<Steve" for "<Steve> hi" or "[Admin] Steve" for "[Admin] Steve: hi".
std::string_view senderWindow(std::string_view plain, size_t maxScanChars) noexcept;

// Finds the player whose name occurs earliest (then longest) in `window` at word boundaries.
std::optional<size_t> findNameInWindow(
    std::string_view             windowLower,
    std::span<KnownPlayer const> players,
    size_t                       minNameLen
) noexcept;

// Resolves the sender of a chat line to an index into `players`.
// Priority: author XUID -> exact username -> name found in the username -> name found in the text.
std::optional<size_t> resolveSender(
    int                          messageType,
    std::string_view             username,
    std::string_view             authorXuid,
    std::string_view             formattedText,
    std::span<KnownPlayer const> players,
    MatchOptions const&          opts = {}
);

} // namespace chatheads
