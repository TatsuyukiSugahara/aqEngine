# aqEngine — C++ ゲームエンジン / 技術ポートフォリオ

> シューティングやアクションなどのゲームを作れることを目標にした、C++ 製の自作ゲームエンジン。

**開発期間**: 2024 年 8 月 〜 現在（継続開発中）
**開発形態**: 個人開発

---

## 概要

`aqEngine` は、描画 API・プラットフォームに依存しないゲーム制作基盤を目指して開発している自作ゲームエンジンです。
グラフィックス・サウンド・入力（ゲームパッド）・プラットフォームといった**主要なプラットフォーム依存システムを Bridge パターンで抽象化**し、
上位レイヤー（ゲームロジック）を改修せずにバックエンドを差し替えられる設計にしています。

描画 API（DirectX11 / DirectX12 / Vulkan）の選択は、`ENGINE_GRAPHICS_*` マクロによる **ビルド時切り替え**です（既定は D3D12）。
実行時の動的切り替えではなく、ビルド構成でバックエンドを固定する方式を採っています。

このリポジトリは**エンジンだけ**を持ちます。ゲームはゲームごとの別リポジトリで、このリポジトリをサブモジュール `Engine/` として取り込んで作ります
（構成は [リポジトリ分離設計](設計書/リポジトリ分離設計.md)）。動作確認用の最小サンプルは [Sample/](Sample/README.md) にあります。

このエンジンで作ったゲーム（公開リポジトリ）: [AquaDash](https://github.com/TatsuyukiSugahara/AquaDash)（海上を走るレース） / [MagicDungeon](https://github.com/TatsuyukiSugahara/MagicDungeon)（ダンジョンを進むゲーム）。

### リポジトリの構成

| フォルダ | 内容 |
| --- | --- |
| `aqEngine/` | エンジン本体のソース（`#include "aqEngine/..."` の基点。アセットの基点 `aqEngine/Assets` もここ） |
| `Editor/` | エディタ（ヒエラルキー / インスペクター / シーンビュー）。ゲームのコードとリンクして動くので、ゲーム側のリポジトリからビルドする |
| `Sample/` | 箱が 1 個出るだけの最小サンプル（エンジン単体の動作確認用） |
| `Tools/` | ビルド補助・アセット変換・テスト（ReflectionTest / MixerTest）・Unity のパーティクル書き出し（`Tools/Unity/`）など |
| `ThirdParty/` | 同梱している外部ライブラリ（Bullet / ImGui / DirectXTex など） |
| `cmake/` | CMake の共通部（ゲーム側のルートからも `include` して使う） |
| `設計書/` | エンジンの設計書（[索引](設計書/README.md)） |

### スクリーンショット

| タイトル画面 | ステージを走っているところ |
| --- | --- |
| ![タイトル画面](Docs/Images/game_title.jpg) | ![ステージ](Docs/Images/game_stage.jpg) |
| エンジンで作ったゲームの例（検証用の「AQUA DASH」）のタイトル。海・空・雲・UI（文字の縁取り、ステージ選択のパネル）をすべてエンジンで描画しています。 | ステージ 1 を時速 286km で走っている状態。道路の両側の草（約 10 万本のインスタンス描画）、右上のタイム、左上のミニマップ、下のコイン数と速度は、すべてエンジンの UI と描画で出しています。 |

いずれも D3D12 バックエンド・Windows（RTX 5070）で、エディタのゲームビューから撮影したものです。ゲームのコードはこのリポジトリには含まれません（別リポジトリ）。

### アーキテクチャ

```mermaid
flowchart LR
    Game[ゲーム（別リポジトリ）] --> Engine[aqEngine]
    Engine --> ECS[ECS / Prefab / Level]
    Engine --> Rendering[Rendering]
    Engine --> Resource[Resource / ThreadPool]
    Engine --> Sound[Sound]
    Rendering --> GraphicsIF[Graphics Interface]
    GraphicsIF --> D3D11[D3D11]
    GraphicsIF --> D3D12[D3D12]
    GraphicsIF --> Vulkan[Vulkan]
    Sound --> XAudio2[XAudio2]
```

---

## 開発環境

| 項目 | デスクトップ（Windows） | Xbox（UWP） |
| --- | --- | --- |
| IDE | Visual Studio 2026 | Visual Studio（v142 導入） |
| プラットフォームツールセット | v145 | v142 |
| Windows SDK | 10.0.26100.0 | 10.0.22621.0（最小 10.0.19041.0） |
| 言語標準 | C++20（`stdcpp20`） | C++20（`stdcpp20`） |
| グラフィックス API | DirectX 11 / DirectX 12 / Vulkan（ビルド時に選択） | DirectX 12 |

**主な外部ライブラリ**: Bullet Physics / ufbx / Dear ImGui / XAudio2 ほか

### 開発・検証に使っている機材

| 用途 | 機材 | 主な構成 |
| --- | --- | --- |
| メインの開発 PC（Windows） | 自作デスクトップ | Intel Core i9-13900K（24 コア / 32 スレッド）/ NVIDIA GeForce RTX 5070 / メモリ 32GB / マザーボード ASRock Z790 Steel Legend WiFi / Windows 11 Home |
| Mac / iOS の開発 | Mac | Apple M5 / macOS 26 |
| iOS 実機 | iPhone 17 | Apple A19 GPU / iOS 26 |
| Android 実機 | Google Pixel 7a | Android 16 / Mali GPU / Vulkan 1.4 |
| Xbox 実機 | Xbox One（製品版を Dev Mode で使用） | UWP / D3D12（Feature Level 12_0） |

Windows 版の開発・性能確認はメインの開発 PC で行い、Mac・iOS・Android・Xbox は移植の動作確認に使っています。

---

## はじめて使う方へ

**箱が 1 個出るだけの最小サンプル**と入門ガイドを用意しています。
新しくゲームを作るときは、このフォルダをコピーして始めてください。

> [Sample/README.md — はじめての aqEngine](Sample/README.md)
> (動かす → 自分のアセットを置く → 自分の System を足す、の 3 歩)

---

## ビルドと実行

このリポジトリ単体で、エンジンと `Sample` をビルドして動かせます。

1. **必要環境**
   - デスクトップ: Visual Studio 2026（v145 ツールセット）
   - Xbox（UWP）: Visual Studio と v142 ツールセット
   - Windows SDK 10.0.26100.0（UWP は 10.0.22621.0）
   - C++20 対応
   - Vulkan バックエンドをビルドする場合のみ Vulkan SDK が別途必要
2. **短いパスに clone する**（例 `C:\GitqEngine`。深いパスだと CMake のコンパイラ検出が失敗する）。
3. **ソリューション**: `aqEngine.sln`（エンジンと ThirdParty のみ）。新しい clone では先に NuGet を復元する
   - `msbuild aqEngine.sln -t:Restore -p:RestorePackagesConfig=true -p:Configuration=Debug -p:Platform=x64`
   - `msbuild aqEngine.sln -p:Configuration=Debug -p:Platform=x64 -m`（Bullet の `.lib` もここでできる）
4. **構成の選択**: `Debug` / `Release`（`x64`）。Xbox（UWP）は `DebugXbox` / `ReleaseXbox`
5. **描画バックエンドの切り替え**
   - MSBuild プロパティ `AqGraphicsApi`（`aqEngine/GraphicsApi.props`）で選ぶ。既定は **D3D12**
   - 例: `msbuild aqEngine.sln /p:Configuration=Release /p:Platform=x64 /p:AqGraphicsApi=D3D11`
   - `ENGINE_GRAPHICS_*` の定義とリンクするライブラリの両方がこのプロパティから決まるため、
     `aq.h` を編集する必要はない（複数同時定義はビルドエラーになる）
   - CMake からビルドする場合は同じ意味のキャッシュ変数 `AQ_GRAPHICS_API` を使う
6. **CMake（Windows / Mac / iOS / Android）**: `cmake --preset windows-vs2026`、`cmake --build build/windows-vs2026 --config Debug --target Sample`
   （Windows では先に手順 3 で Bullet の `.lib` を作る。Mac / iOS / Android は [Tools/SetupCMake/README.md](Tools/SetupCMake/README.md)）
7. **実行**: `Sample` を `Sample/` を作業ディレクトリにして起動（手順は [Sample/README.md](Sample/README.md)）

ゲームを作るときは、ゲーム側のリポジトリでこのリポジトリを `Engine/` として取り込みます
（ゲーム側の sln / CMake の作り方は [リポジトリ分離設計](設計書/リポジトリ分離設計.md) §2・§4 と [ゲーム分離設計](設計書/ゲーム分離設計.md)）。

> ※作業ディレクトリやアセットの配置など、実行時の前提はプロジェクト設定に依存します。

---

## 実装状況

| システム | 状況 | 補足 |
| --- | --- | --- |
| D3D12 バックエンド | 実機動作確認済み | 既定バックエンド |
| D3D11 バックエンド | 実機動作確認済み | Xbox UWP の FL10 系フォールバック経路あり |
| Vulkan バックエンド | 実機描画まで確認 | 一部機能に制約あり |
| ECS（アーキタイプ方式） | 実装済み | System 並列実行対応 |
| Level システム | 実装済み | 非同期ロード / GameFlow 連携 |
| パーティクル | 検証中 | Unity ParticleSystem の主要機能への対応を進めているが、まだ完全ではない（後述） |
| サウンド（XAudio2） | 実装済み | 3D サウンド / ECS 統合 |
| 物理（Bullet） | 実装済み | 型エイリアスで切替口を用意、実装は Bullet に密結合 |
| GPU 駆動カリング | D3D12 / Metal で実装済み（既定は OFF） | D3D11 は CPU 方式で代替、Vulkan は未対応。効果が出るのは三角形数の多いメッシュだけ（後述） |
| Xbox（UWP）移植 | 実機描画確認済み・継続開発中 | 機能制限へのフォールバックを実装。入力・音声を含む全機能の実機検証を継続 |

---

## 主な実装内容

### グラフィックス抽象化
- **DirectX11 / DirectX12 / Vulkan** をバックエンドとして持つ描画レイヤー（ビルド時に選択）
- ディファードレンダリング、シャドウ、ポストプロセス、カリング
- インスタンシング描画（Bullet Physics と連動した物理インスタンス対応）
- フラスタムカリング / Hi-Z オクルージョンカリング（オブジェクト単位）と、GPU 駆動のクラスタカリング（後述）

### GPU 駆動カリング（クラスタカリング）

**何をしているか**

画面に映らない三角形を、GPU 自身が判定して描画から外す仕組みです。

1. ロード時に、メッシュを小さな三角形の塊（クラスタ）に分け、クラスタごとの境界ボックスと面の向きの範囲（法線の錐）を計算して GPU に置いておく
2. 毎フレーム、コンピュートシェーダが全クラスタを並列に判定する
   - **視錐台カリング**: カメラの視野の外にあるクラスタを外す
   - **背面カリング**: すべての面がカメラの反対を向いているクラスタを外す
   - **Hi-Z オクルージョンカリング**: 前フレームの深度から作った縮小深度（Hi-Z）を使い、手前の物に隠れているクラスタを外す
3. 残ったクラスタの三角形だけを GPU 上で 1 本のインデックスバッファに詰め、**ExecuteIndirect（間接描画）** で描く

判定から描画の引数作りまでを GPU で完結させるので、CPU は可視判定にもインデックスの転送にも関わりません。
CPU 側で同じ判定をしてインデックスを毎フレーム転送する方式（CPU 方式）も持っており、こちらは非対応のバックエンドの代わりとして残しています。

**制限**

- **対応バックエンド**: D3D12 と Metal で動作します。D3D11 は GPU 駆動に対応しておらず、CPU 方式（視錐台 + 背面のみ。Hi-Z は使わない）で代替します。Vulkan は間接描画の経路が未実装のため、クラスタカリングは行わず通常どおり全体を描画します（描画結果は正しい）
- **既定は OFF**: デバッグ UI（Rendering タブの Culling）から有効にします
- **効果が出るのは三角形数の多いメッシュだけ**: メッシュごとに「判定の Dispatch・バリア・間接描画」の固定コストがかかるため、小さなメッシュではかえって遅くなります。そのため、クラスタ数が閾値（既定 256）未満のメッシュは対象外にして通常どおり描画します
- **Hi-Z は 1 フレーム遅れ**: クラスタ判定は今のフレームの深度ができる前に走るため、前フレームの Hi-Z を使います。カメラが速く動いた直後などは、隠れている物を描いてしまう（安全側に倒れる）ことがあります
- **背面・Hi-Z を加えた判定の実機検証は途中**: 視錐台だけの判定は D3D12 の実機で表示が正しいことを確認済み。背面と Hi-Z を加えた現在の判定は、Metal で CPU 方式と描画結果がほぼ同じ（画素の平均差 1/255 程度）ことを確認済みで、D3D12 の実機での確認が残っています
- **対象外の描画**: テラインと海はクラスタ化しておらず、オブジェクト単位の視錐台カリングだけを行います

詳細は [カリング設計](設計書/カリング設計.md) を参照してください。

### ECS（Entity Component System）
- アーキタイプ方式の ECS を自作
- System の並列実行に対応
- **JSON によるデータ駆動 Prefab**（コード改修なしでエンティティ定義を追加）

### Level システム
- Unreal Engine / Unity 風の **Level 管理**
- 非同期ロードに対応し、`GameFlow`（状態機械）と連携したシーン遷移

### パーティクルシステム（検証中）
- **Unity ParticleSystem の主要機能への対応を進めている**（まだ完全ではなく、一部はサブセット・近似。見た目が Unity と一致するかを検証中）
- Unity 側の[専用エクスポータ](Tools/Unity/Editor/AqParticleExporter.cs)で `.particle` 形式へ変換し、エンジンで再生
- Billboard / Mesh の両レンダラに対応（3D Start Rotation / Size、Separate Axes、UV Tiling など）
- **ufbx** による FBX メッシュ読み込み

### サウンド
- **XAudio2** バックエンド
- 3D サウンド、ECS 統合

### 物理
- **Bullet Physics** による衝突判定・剛体シミュレーション
- 型エイリアス方式で将来のバックエンド差し替え口を用意（現状の実装は Bullet に密結合）

### リソース管理
- `ResourceManager` による**非同期ロードと共有キャッシュ**
- `UnloadUnused()` / `Unload<T>()` による未使用リソースの解放

### 入力
- キーボード / マウス / ゲームパッド（XInput・WinRT）を抽象化
- **ActionMap** による入力バインディング

### マルチスレッド
- ThreadPool、RenderThread、非同期ロード、プロファイラ

### ツール / デバッグ
- **Dear ImGui** によるエディタ・デバッグ UI（Prefab / Level / サウンド編集など）
- **Unity に近い操作感のエディタ（Editor.exe）**: ヒエラルキー / インスペクター / シーンビュー（ギズモ）/ コンテンツブラウザ / コンソール、Play・Pause・Stop、Undo / Redo、Prefab の override 編集（開発中。[エディタ全体設計](設計書/エディタ全体設計.md)）

---

## 設計の特徴

- **API・プラットフォーム非依存**: Bridge パターンにより、上位レイヤーを無改修のままバックエンドを差し替え可能（描画 API はビルド時、その他は実行時に選択）
- **データ駆動**: Prefab や Level を JSON で定義し、C++ の再ビルドなしにコンテンツを追加・変更
- **オブジェクト指向とデータ指向の使い分け**: エンジン基盤はデザインパターン主体、ゲームエンティティは ECS（データ指向）で設計
- **マルチプラットフォーム対応**: Windows 版をベースに、Xbox（UWP）への移植を進行中

---

## 技術的なアピールポイント

このプロジェクトを通して、単にゲームを「作る」だけでなく、**大規模なコードベースを設計・保守し続ける力**を意識して開発しています。

- **低レベル API を直接扱える**
  DirectX11 / DirectX12 / Vulkan の 3 つを自前で実装。コマンドリスト、ディスクリプタ、リソースバリア、同期といった各 API の低レベルな差異を理解した上で、共通インターフェースへ抽象化しています。

- **大規模設計を破綻させないアーキテクチャ力**
  描画・入力・サウンド・プラットフォームを Bridge パターンで抽象化し、機能追加やバックエンド差し替えが局所的な変更で済む構造を維持。「上位レイヤーを触らずに拡張できること」を設計の軸にしています。

- **パフォーマンスを意識した実装**
  ECS のアーキタイプ方式、System の並列実行、ThreadPool / RenderThread によるマルチスレッド化、GPU 駆動カリングやインスタンシングなど、**CPU / GPU 両面のボトルネックを見据えた最適化**に取り組んでいます。

  **プロファイラ（ゲーム内のデバッグ UI → Profiling → Profiler）**

  ![プロファイラ](Docs/Images/profiler.png)

  ステージ走行中の 1 フレームを計測している状態です。上段は 1 フレームの時間（5.37ms = 約 186 FPS）、メインスレッドと描画スレッドそれぞれの CPU 時間、描画パスごとのドローコール数。下段はスレッドごとのタイムラインで、メインスレッドの `AppHost::Update`（ゲーム更新）→ `AppHost::Render` → `BuildRenderFrame`（描画データの組み立て）の流れと、ワーカースレッドに振られた仕事が並びます。どこで時間を使っているかを、ゲームを動かしたまま確認できます。

  **カリングの設定と統計（ゲーム内のデバッグ UI → Rendering → Culling）**

  ![カリングの設定パネル](Docs/Images/culling_panel.png)

  視錐台カリング（この瞬間は 2 個中 1 個を描画から外している）、Hi-Z オクルージョンカリング、GPU 駆動のクラスタカリングを実行中に切り替えられます。クラスタカリングは「クラスタ数 256 以上のメッシュだけを対象にする」閾値もここで変えられ、Stats を ON にするとクラスタ・三角形の描画割合が出ます（このステージのキャラクターは画面内にすべて映っているので 100% 描画）。仕組みと制限は「主な実装内容」の [GPU 駆動カリング](#gpu-駆動カリングクラスタカリング) を参照してください。

  **Hi-Z の確認（ゲーム内のデバッグ UI → Rendering → Hi-Z）**

  ![Hi-Z ピラミッド](Docs/Images/hiz_pyramid.png)

  オクルージョンカリングに使う Hi-Z（各画素の奥行きの最大値を段階的に縮小した画像の列）を表示している状態です。赤い部分が空（一番奥）、黒い部分が地面や道路で、L0（502x338）→ L1（251x169）→ … と縮小されていきます。上の緑の行は、GPU から CPU への読み戻しが成功していること（Readback: OK）と、「手前の物は見える・奥の物は隠れる」と正しく判定できる自己テストが通っていること（Self-test: PASS）を示しています。

- **既存の設計を分析し、自分の設計へ落とし込む力**
  Unity の ParticleSystem 互換を目指したパーティクル（専用エクスポータ付き。検証中）や、Unreal Engine / Unity 風の Level 管理など、実績ある設計を研究し、自作エンジンの制約に合わせて再設計・実装しています。

- **開発を止めない周辺整備**
  ImGui によるインエディタツール、非同期ロード、リソースの共有キャッシュ／解放、プロファイラなど、**制作効率と安定性を支える基盤**まで自作しています。

  **エディタ（Editor.exe）で Level を編集しているところ**

  ![エディタの編集画面](Docs/Images/editor_edit.jpg)

  Playground の Level を開き、キャラクター（`FBX_Character`）を選んでいる状態です。左がヒエラルキー（Level の中のエンティティの木）、中央がシーンビュー（黄色の枠が選択中の範囲、矢印が移動用のギズモ）、右がインスペクター（Transform・Skeletal Mesh・Animation の値を、エンジンのリフレクションから自動で並べたもの）、下がコンテンツブラウザです。ここで変えた値は Undo / Redo でき、`.level.json` に保存されます。

  **エディタで Play しているところ**

  ![エディタの Play 中の画面](Docs/Images/editor_play.jpg)

  上のツールバーの Play を押してゲームを動かしている状態です。中央のゲームビューでは実際のゲームが動き、左のヒエラルキーには実行中に生成されたエンティティ（道路・草・コイン・プレイヤーなど）がそのまま並びます。Stop を押すと、Play 前の編集中の状態に戻ります。

- **ドキュメントを書きながら継続開発**
  機能ごとに設計書を残し、長期にわたる個人開発でも**設計意図を追える状態を保ちながら**開発を継続しています。

---

## 設計ドキュメント

概要設計、バックエンド詳細、仕様、移植記録を [設計書インデックス](設計書/README.md) に集約しています。

- [ゲームアプリケーションコア設計](設計書/06_ゲームアプリケーションコア設計.md)
- [レンダリング設計](設計書/01_レンダリング設計.md) / [D3D12](設計書/D3D12Backend設計.md) / [Vulkan](設計書/VulkanBackend設計.md)
- [ECS設計](設計書/04_ECS設計.md) / [Prefab設計](設計書/Prefab設計.md) / [Level設計](設計書/Level設計.md)
- [マルチスレッド設計](設計書/05_マルチスレッド設計.md) / [リソース管理設計](設計書/07_リソース管理設計.md)
- [ParticleSystem導入設計](設計書/FBX・ParticleSystem導入設計.md) / [.particle仕様](設計書/particleフォーマット仕様v1.md)
- [Sound設計](設計書/Sound設計.md) / [Audio Authoring設計](設計書/AudioAuthoring設計.md)
- [Xbox移植設計](設計書/Xbox移植設計.md) / [UWP移植変更まとめ](設計書/Xbox_UWP移植_変更まとめ.md)
