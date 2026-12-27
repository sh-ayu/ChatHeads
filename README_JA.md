# ChatHeads

[English README](README.md)

**Minecraft 統合版 (Windows x64)** 向けの **LeviLamina クライアント MOD** です。チャットの各メッセージの横に、送信者の **プレイヤーの頭** を表示します。Java 版 MOD「Chat Heads」に着想を得た独自実装で、コードの移植ではありません。

> **[JavaChat](https://github.com/sh-ayu/JavaChat) との併用を推奨します。** バニラ統合版のチャットは JSON UI で描画されていて、各行の座標をネイティブ側から確実に取得できません。そこで、ChatHeads が「誰の発言か」の判定と顔テクスチャの生成を担当し、JavaChat が Java 版風チャットの中に頭を描画します。両方入れると、閉じた HUD チャット・開いたチャット・検索結果・スクロールした履歴のすべてに頭が表示されます。JavaChat がない場合、ChatHeads はキャッシュの保持と、ゲーム内での一度だけの案内表示のみを行います。

**LeviLamina 26.60.8**（Minecraft 統合版 **1.26.60.5**）向けにビルドしています。

気に入ったら、GitHub で Star を付けてもらえると励みになります。

---

## 機能

- **顔 8×8 ＋ 帽子（オーバーレイ）レイヤー** をスキンから取り出します。旧形式 64×32（Java 版の「全面不透明な旧帽子は無視する」ルールも再現）、64×64、HD スキン（128×128 以上）、キャラクタークリエイターのスキン（頭は表情アニメ用テクスチャから取得）に対応しています。
- **送信者の判定**（上から優先）
  1. 送信者 XUID（`GuiMessage::mAuthorXuid`）
  2. 送信者名（`GuiMessage::mUsername`）。`[VIP] Steve` のような接頭辞付きの名前にも対応
  3. 本文より前の部分にあるプレイヤー名。`<Steve> hi`、`[Admin] Steve: hi`、`Steve » hi`、`Steve joined the game` などのサーバーやプラグイン独自の書式を拾えます。単語境界で一致したものだけを採用し、同じ位置なら最も手前の名前、次に最も長い名前を優先します。3 文字未満の名前は本文からは探しません。
- **退出したプレイヤーの顔も保持** します（LRU 方式、`maxCachedHeads`）。`Steve left the game` や古い履歴にも頭が残ります。
- **GPU テクスチャ描画**（`mode auto`）：顔ごとに小さな動的テクスチャを一度だけアップロードします。失敗した場合は、同じ色のピクセルをまとめた矩形の塗りつぶしで描く方式（`mode pixels`）に自動で切り替えます。
- **スキン変更の検知**：スキンの中身のハッシュが変わったときだけ顔を作り直します。
- **安定した C API**（[`include/ChatHeadsApi.h`](include/ChatHeadsApi.h)）を公開しているので、他の MOD もリンクなしで頭を描画できます。

## 導入

```powershell
lip install github.com/sh-ayu/ChatHeads
lip install github.com/sh-ayu/JavaChat   # 推奨（v1.2.0 以降）
```

手動で入れる場合は、[Releases](https://github.com/sh-ayu/ChatHeads/releases) から `ChatHeads-client-windows-x64.zip` をダウンロードし、`mods/ChatHeads/ChatHeads.dll` となるように展開してください。

JavaChat 側の頭表示は既定でオン（`chatHeads: true`）です。`/jchat heads false` でオフにできます。

## コマンド（`/chatheads`）

| コマンド | 説明 |
|---|---|
| `/chatheads` / `help` | コマンド一覧を表示 |
| `/chatheads status` | 状態、キャッシュの統計、JavaChat を検出できているかを表示 |
| `/chatheads toggle` | 頭表示のオン／オフを切り替え |
| `/chatheads reload` | `config.json` を再読み込み |
| `/chatheads clear` | 顔とテクスチャのキャッシュを破棄（自動で作り直されます） |
| `/chatheads mode <auto\|texture\|pixels>` | 描画方式を選択 |
| `/chatheads hat <true\|false>` | 帽子レイヤーを描くかどうか |
| `/chatheads scan <true\|false>` | サーバー独自書式の本文から名前を探すかどうか |
| `/chatheads system <true\|false>` | 参加・死亡・プラグインの通知など、システム行からも名前を探すかどうか |
| `/chatheads size <6..16>` | 頭のサイズ（フォント倍率 1.0 のときの GUI px） |

## 設定（`mods/ChatHeads/config/config.json`）

| キー | 既定値 | 説明 |
|---|---|---|
| `enabled` | `true` | 全体のオン／オフ |
| `renderMode` | `"auto"` | `auto`（テクスチャ描画、失敗時は矩形描画）、`texture`、`pixels` |
| `hatLayer` | `true` | 帽子レイヤーを重ねる |
| `scanText` | `true` | ゲームから送信者が渡されない場合に本文から名前を探す |
| `scanSystemMessages` | `true` | チャット以外の行にも本文からの名前検出を使う |
| `headSize` | `8.0` | 頭のサイズ（`6`〜`16`）。JavaChat 側の `fontScale` が掛けられます |
| `headGap` | `2.0` | 頭と文字の間隔（`0`〜`6`） |
| `maxCachedHeads` | `256` | 覚えておく顔の数。オフラインのプレイヤーも含む（`16`〜`2048`） |
| `showJavaChatHint` | `true` | JavaChat がない場合にゲーム内で一度だけ案内を出す |
| `verboseLog` | `false` | 詳細なログを出力（各チャット行の判定結果とスキン形式）。不具合報告用に、スキン画像とジオメトリを `mods/ChatHeads/debug/` に保存します |

## MOD 開発者向け：C API

実行時に `GetModuleHandleW(L"ChatHeads.dll")` でモジュールを探し、`GetProcAddress` で各関数を取得して使います（[`include/ChatHeadsApi.h`](include/ChatHeadsApi.h)）。どの関数も、LeviLamina の `UIRenderEvent` のリスナー内など、クライアントの UI スレッドから呼んでください。メッセージを受け取ったときに `ChatHeads_ResolveSender` で一度だけキーを求めて保存し、描画のたびに `ChatHeads_DrawHead` を呼ぶ使い方を想定しています。完全な実装例として、JavaChat の [`ChatHeadsBridge`](https://github.com/sh-ayu/JavaChat/blob/main/src/mod/ChatHeadsBridge.cpp) を参照してください。

## ビルド

```powershell
xmake f -m release -p windows -a x64
xmake build
xmake run chatheads_tests
./scripts/package.ps1
```

## ライセンス

MIT
