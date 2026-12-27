# ChatHeads

[日本語版 README はこちら (README_JA.md)](README_JA.md)

A **LeviLamina client mod** for **Minecraft Bedrock Edition** (Windows x64) that shows the sender's **player head** next to chat messages, inspired by the Java Edition *Chat Heads* mod. This is an independent implementation, not a port of its code.

> **Use it with [JavaChat](https://github.com/sh-ayu/JavaChat) (recommended).** Bedrock's vanilla chat is drawn by JSON UI, and its line positions can't be read reliably from native code. So ChatHeads works out who sent each message and builds the head textures, and JavaChat draws them in its Java-style chat. With both installed you get heads in the closed HUD chat, the open chat, search results and scroll-back history. Without JavaChat, ChatHeads only keeps its cache and shows a one-time in-game hint.

Built against **LeviLamina 26.60.8** (Minecraft Bedrock **1.26.60.5**).

If you enjoy ChatHeads, a star on GitHub helps other players find it.

---

## Features

- **8×8 face plus the hat/overlay layer**, taken from each player's skin. Works with classic 64×32 skins (including Java's "Notch transparency" rule for fully opaque legacy hats), 64×64 skins, HD skins (128×128 and up) and Character Creator (persona) skins, whose head comes from their animated face texture.
- **Sender detection**, in priority order:
  1. Author XUID (`GuiMessage::mAuthorXuid`)
  2. Sender name (`GuiMessage::mUsername`), including prefixed names such as `[VIP] Steve`
  3. A player name found in the text before the message body. This covers server/plugin formats like `<Steve> hi`, `[Admin] Steve: hi`, `Steve » hi` and `Steve joined the game`. Matches must sit on word boundaries; at the same position the earliest and then longest name wins, and names shorter than 3 characters are skipped.
- **Remembers faces after players leave** (LRU, `maxCachedHeads`), so `Steve left the game` and old history keep their heads.
- **GPU texture renderer** (`mode auto`): each face is uploaded once as a small dynamic texture. If that fails, ChatHeads falls back to drawing the face from run-length-merged filled rectangles (`mode pixels`).
- **Skin change detection**: faces are rebuilt only when a player's skin data actually changes (content hash).
- **Stable C API** ([`include/ChatHeadsApi.h`](include/ChatHeadsApi.h)), so any client mod can draw heads without linking against ChatHeads.

## Installation

```powershell
lip install github.com/sh-ayu/ChatHeads
lip install github.com/sh-ayu/JavaChat   # recommended companion (v1.2.0+)
```

Or extract `ChatHeads-client-windows-x64.zip` from [Releases](https://github.com/sh-ayu/ChatHeads/releases) so that `mods/ChatHeads/ChatHeads.dll` exists in your LeviLauncher instance.

In JavaChat, heads are on by default (`chatHeads: true`). Turn them off with `/jchat heads false`.

## Commands (`/chatheads`)

| Command | Description |
|---|---|
| `/chatheads` / `help` | List commands |
| `/chatheads status` | State, cache statistics, and whether JavaChat was detected |
| `/chatheads toggle` | Turn heads on or off |
| `/chatheads reload` | Reload `config.json` |
| `/chatheads clear` | Drop cached faces and textures (they rebuild automatically) |
| `/chatheads mode <auto\|texture\|pixels>` | Choose the renderer |
| `/chatheads hat <true\|false>` | Draw the hat/overlay layer |
| `/chatheads scan <true\|false>` | Detect names inside server-formatted chat text |
| `/chatheads system <true\|false>` | Also detect names in system lines (joins, deaths, plugin messages) |
| `/chatheads size <6..16>` | Head size in GUI px at font scale 1.0 |

## Configuration (`mods/ChatHeads/config/config.json`)

| Key | Default | Description |
|---|---|---|
| `enabled` | `true` | Master switch |
| `renderMode` | `"auto"` | `auto` (texture, with rectangle fallback), `texture`, or `pixels` |
| `hatLayer` | `true` | Composite the hat/overlay layer |
| `scanText` | `true` | Find player names in the text when the game gives no sender |
| `scanSystemMessages` | `true` | Apply text detection to non-chat lines too |
| `headSize` | `8.0` | Head size in GUI px (`6`–`16`); JavaChat multiplies it by its `fontScale` |
| `headGap` | `2.0` | Gap between head and text (`0`–`6`) |
| `maxCachedHeads` | `256` | Faces remembered, including offline players (`16`–`2048`) |
| `showJavaChatHint` | `true` | One-time in-game hint when JavaChat isn't installed |
| `verboseLog` | `false` | Extra logging: which player each chat line resolved to, plus each skin's format. Also saves raw skin textures and geometry to `mods/ChatHeads/debug/` for bug reports |

## For mod developers: C API

Look up `ChatHeads.dll` at runtime with `GetModuleHandleW` and resolve the exports with `GetProcAddress`; see [`include/ChatHeadsApi.h`](include/ChatHeadsApi.h). Call everything on the client UI thread, for example inside a LeviLamina `UIRenderEvent` listener.

```c
size_t ChatHeads_ResolveSender(int type, const char* user, size_t userLen, const char* xuid, size_t xuidLen,
                               const char* text, size_t textLen, char* outKey, size_t outCap);
int    ChatHeads_DrawHead(void* MinecraftUIRenderContext, const char* key, size_t keyLen,
                          float x, float y, float size, float alpha);
```

Resolve the sender once when a message arrives, store the key, then draw it every frame. JavaChat's [`ChatHeadsBridge`](https://github.com/sh-ayu/JavaChat/blob/main/src/mod/ChatHeadsBridge.cpp) is a complete reference implementation.

## Building

```powershell
xmake f -m release -p windows -a x64
xmake build          # ChatHeads.dll + chatheads_tests
xmake run chatheads_tests
./scripts/package.ps1
```

## License

MIT
