# Changelog

All notable changes to **ChatHeads** will be documented in this file.

## [1.0.6] - 2026-12-14

### Fixed

- Fix `lip install`: depend on `github.com/LiteLDev/LeviLamina` with a version range instead of the removed `#client` variant / an exact version. No code changes; the DLL is the same as in v1.0.5.

## [1.0.5] - 2026-12-14

### Fixed

- Fix `lip install`: depend on `github.com/LiteLDev/LeviLamina` with a version range instead of the removed `#client` variant / an exact version. No code changes; the DLL is the same as in v1.0.4.

## [1.0.4] - 2026-11-30

### Fixed

- Character Creator (persona) skins showed part of the legs instead of the face. Their head is not in the main skin atlas, so the face is now read from the animated face texture at the position its geometry gives.

### Changed

- `verboseLog` now logs each chat line's resolved sender and each skin's format, and saves the raw skin textures and geometry to `mods/ChatHeads/debug/`.

## [1.0.3] - 2026-11-29

### Fixed

- Rate-limit the forced skin rescan for unknown chat senders, so bursts of messages from unmatched names (chat relays, history replay) no longer cause frame drops.

## [1.0.2] - 2026-11-27

### Changed

- Add a mod icon (`assets/icon.png`) and use it as the package logo on LeviMC Mods instead of the author's avatar. No code changes.

## [1.0.1] - 2026-11-27

### Fixed

- Refresh cached chat heads when Minecraft finishes loading or updates a skin in place.
- Reject empty face data and show the head on earlier messages once the sender's skin becomes available.

## [1.0.0] - 2026-11-27

Initial public release for Minecraft Bedrock **1.26.60.5** / LeviLamina **26.60.8** (Windows x64 client).

### Features
- **8×8 player face + hat/overlay extraction** from Bedrock player skins, supporting classic 64×32 skins (with Java-style opaque legacy hat handling), 64×64 skins, and HD skins (128×128+).
- **Multi-stage sender detection**: matches by `GuiMessage::mAuthorXuid`, `GuiMessage::mUsername` (including prefixed names), or player names scanned from server/plugin-formatted message text on word boundaries.
- **Offline face cache (LRU)**: retains faces after players leave (`maxCachedHeads`, default `256`) so disconnect messages and older chat history keep their heads.
- **Dynamic GPU texture rendering with automatic pixel fallback**: uploads each face once as a dynamic texture (`renderMode: "auto"` / `"texture"`) and falls back to run-length-merged filled rectangles (`"pixels"`) on failure; rebuilds only when the skin content hash changes.
- **Stable C ABI (`include/ChatHeadsApi.h`, API v1)**: lets companion client mods such as [JavaChat](https://github.com/sh-ayu/JavaChat) (v1.2.0+) resolve senders and draw heads at runtime without a link-time dependency.
- **In-game client commands (`/chatheads`)**: `help`, `status`, `toggle`, `reload`, `clear`, `mode`, `hat`, `scan`, `system`, and `size`.
- **Packaging & distribution**: ships [`lip.toml`](lip.toml) (format 4), legacy [`tooth.json`](tooth.json), and `ChatHeads-client-windows-x64.zip` with `mods/ChatHeads/config/` preserved across upgrades.
