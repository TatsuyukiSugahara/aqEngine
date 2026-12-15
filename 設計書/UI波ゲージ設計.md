# UI 波ゲージ設計(中身が波打って流れる横棒のゲージ・Tab キー)

> 対象コミット: 29ff518 / 最終更新: 2026-12-15 / **状態: W1 実装済み(2026-12-15。Mac。結合の確認はゲームの U1・U2)**

HP・MP などの横棒のゲージの中身を、**ピクセルシェーダで描く「波打って流れる液体」**にする UI の描画部品
`UIWaveGaugeComponent` を足す。あわせて、キーボードの **Tab** を `KeyBoardType` に足す。
きっかけは MagicDungeon の HUD の改装。ゲーム側の設計は `Game/Docs/11_UI改装設計.md`(ゲーム側リポジトリ)。

## 1. 背景(実コードで確認した事実)

- UI の要素ごとにシェーダは選べない。描画部品(`UIImageComponent` / `UINineSliceComponent` / `UICircleGaugeComponent`)ごとに
  `UIShaderType`(`UI/UITypes.h`。`Standard` / `CircleGauge` / `SdfText`)が決まり、`UIBatchRenderer::CollectFromObject`(`CollectRenderItems` から呼ばれる)が
  部品から `UIRenderItem` を作る(`UI/Rendering/UIBatchRenderer.cpp` の `UICircleGaugeComponent` の節)。
- 円形ゲージが「専用の PS + 専用の定数バッファ + 専用の部品」を足した前例で、この設計はそれに倣う:
  - PS の作成と切り替え: `UIRenderPipeline` のコンストラクタ(`CreateShader("aqEngine/Assets/Shader/UICircleGauge.fx", "PSMain", PS)`)と `BindPS` の switch。
  - 定数バッファ: `UIRenderPipeline::UpdateCircleGaugeCB`(b0。16 バイト)。描画のたびに書き換える。
  - 描画スレッドへ渡す値: `UIDrawRange`(`UI/Rendering/UIBatchRenderCommand.h`)に CB の値を写す。
  - 束ね: `UIBatchRenderer` の `BuildBatches` は、CB の値が要素ごとに違うので `CircleGauge` を毎回別の `UIDrawRange` にする。
  - 描画: `UIBatchRenderCommand` が `range.shaderType == CircleGauge` のとき CB を更新してから `DrawIndexed`。
  - JSON: `UI/Resource/UIDocumentLoader.cpp` の `ApplyCircleGauge`(キー `circleGauge`)。保存は `UI/Resource/UIDocumentSerializer.cpp` の
    `SerializeCircleGauge`(描画部品は Image → NineSlice → CircleGauge の順で先頭 1 つだけ書く。デバッグパネルの Save / Save As が使う)。描画部品は 1 つの UIObject に 1 つだけ(`UIObject::HasRenderComponent`、`kIsUIRenderComponent`)。
- UI の頂点は `UIVertex`(NDC の位置・UV・色。32 バイト)。VS は全種別で共通(`UISprite.fx` の `VSMain`)。
  `Standard` の PS には CB が無く、時間などを渡す口は無い。
- シェーダの供給: D3D11 / D3D12 は `.fx` を実行時にコンパイルする。Mac / iOS / Vulkan はビルド時に
  `aqEngine/Assets/Shader/shader_entries.txt` の行から `.metal` / `.spv` を作る(`msl/` は git 管理外の生成物)。
  **`.fx` にエントリを足したら `shader_entries.txt` にも足す**(書かないと Mac で作れない)。
- UI 全体のブレンドは `AlphaBlend` 固定(`UIBatchRenderCommand.cpp`)。
- `fillAmount` は `GenerateQuad` で幅と UV を縮める(右向きだけ。`fillDir` は無視。README の既知の課題)。
- キーボード: `KeyBoardType`(`HID/IKeyboardBackend.h`)は `Left … Shift` の列挙で、値がそのまま `KeyboardState::keys` の添字。
  対応表は Win32 の `HID/Win32/DirectInputKeyboardBackend.cpp`(`DIK_*`)と Mac の `HID/Mac/CocoaInputSink.cpp`(`kVK_*`)の 2 か所。
  Mac の `kVK_*` は Carbon を引かずにファイルの中の列挙に値を写している(Tab の `kVK_Tab = 0x30` は無い)。
  UWP / iOS / Android はキーボードを読まない(Null)。J / K / Q / E / Tab などは無い。

## 2. 方式と選択理由

### 2.1 波ゲージ

- **専用の描画部品 `UIWaveGaugeComponent`(JSON のキー `waveGauge`)と、専用の PS `UIWaveGauge.fx` を足す。**
  円形ゲージと同じ作りにして、新しい仕組み(汎用のマテリアルや任意の定数)は作らない(使う所が 1 つのため)。
- 中身の絵は**テクスチャを使わずシェーダで計算する**(波の位相を時間で動かすため。画像を流すと継ぎ目と伸びが出る)。
  テクスチャは**形の抜き(アルファ)**にだけ使う(円形ゲージと同じく必須。白い画像で四角)。
- 塗りの割合は**クワッドを縮めず、PS で切る**(`fillAmount` で UV を縮めると波が一緒に縮むため。円形ゲージと同じ考え)。
- **「遅れて減る分」(`trailAmount`)も同じ部品で描く**。`fillAmount < x ≤ trailAmount` の所を `trailColor` で塗る。
  減り方(いつから・どの速さで追いつくか)はゲームが `trailAmount` を書いて決める(エンジンは描くだけ)。
- **時間はゲームが `time`(秒)に書く**。エンジンの UI は時計を持たないため。一時停止中に波を止めるかどうかもゲームが決められ、
  撮影の評価で時間を固定できる。
- 両端を丸める(`cornerRadius`)。棒の長さと高さの比(アスペクト)を CB で渡し、丸みと波の周期を**高さ基準**にする
  (長さの違う棒でも同じ見た目の波になる)。

### 2.2 Tab キー

- `KeyBoardType` の**末尾(`Shift` の後)に `Tab` を足す**(途中に入れると以降の値がずれ、`keys` の添字が変わるため)。
  対応表に `DIK_TAB`(Win32)と `kVK_Tab`(Mac。ファイルの中の列挙にも `kVK_Tab = 0x30` を足す)を 1 行ずつ足す。Null のバックエンドは変えない。

## 3. 波ゲージの仕様

### 3.1 部品のフィールド(`UI/Component/UIWaveGaugeComponent.h`)

| フィールド | 型・既定 | 意味 |
|---|---|---|
| `texturePath` / `texture` | 文字列 / SRV | 形の抜き(アルファだけ使う)。円形ゲージと同じ扱い(`texturePath` が正本、読み込みは非同期) |
| `color` | Vector4 `(0.5, 0.05, 0.05, 1)` | 液体の地の色(深い色)。頂点色として渡す。`a` は全体(遅れて減る分も含む)の不透明度 |
| `glowColor` | Vector4 `(1, 0.5, 0.3, 1)` | 流れる光の筋の色(地に足す)。`a` は筋の強さ |
| `trailColor` | Vector4 `(1, 0.9, 0.85, 0.45)` | 遅れて減る分の色 |
| `fillAmount` | float `1` | 0〜1。左からの塗りの割合 |
| `trailAmount` | float `0` | 0〜1。`fillAmount` より大きいときだけ、その間を `trailColor` で塗る |
| `time` | float `0` | 秒。波と筋の位相に使う。ゲームが毎フレーム書く |
| `waveAmplitude` | float `0.12` | 筋の上下の振れ幅(高さに対する割合) |
| `waveFrequency` | float `0.35` | 筋の波の細かさ(高さ 1 つ分の長さあたりの山の数) |
| `flowSpeed` | float `0.6` | 筋が流れる速さ(高さ 1 つ分の長さ / 秒) |
| `streakWidth` | float `0.06` | 筋の太さ(高さに対する割合)。**0.005 未満は 0.005 にする**(読み込みと PS の両方で。0 で割らないため) |
| `cornerRadius` | float `0.5` | 両端の丸みの半径(高さに対する割合。0 で四角、0.5 で半円) |

### 3.2 JSON(`*.screen.json`)

```json
"waveGauge": {
    "texture": "Assets/UI/Textures/white.png",
    "color": [0.5, 0.05, 0.05, 1.0], "glowColor": [1.0, 0.5, 0.3, 1.0], "trailColor": [1.0, 0.9, 0.85, 0.45],
    "fillAmount": 1.0, "trailAmount": 0.0,
    "waveAmplitude": 0.12, "waveFrequency": 0.35, "flowSpeed": 0.6, "streakWidth": 0.06, "cornerRadius": 0.5
}
```

`time` は JSON に書かない(ゲームが書く)。省いたキーは §3.1 の既定。

### 3.3 定数バッファ(b0。80 バイト)

```hlsl
cbuffer WaveGaugeCB : register(b0)
{
    float4 g_glowColor;
    float4 g_trailColor;
    float  g_fill;       float g_trail;      float g_time;        float g_aspect;       // aspect = 幅 / 高さ(px)
    float  g_amplitude;  float g_frequency;  float g_speed;       float g_streakWidth;
    float  g_corner;     float3 g_pad;
};
```

`g_aspect` は `UIBatchRenderer` が要素の `worldRect`(px)から計算して `UIRenderItem` に入れる(高さ 0 なら 1)。
C++ 側の構造体(`UIRenderPipeline.cpp` の `WaveGaugeCBData`)は同じ並びにし、`static_assert` で大きさ 80 と各メンバの `offsetof`
(0・16・32・48・64)を確かめる。SPIR-V / Metal への変換は `-fvk-use-dx-layout`(`Tools/ShaderCompile/dxc_args*.txt`)で D3D と同じ並びになる。

### 3.4 ピクセルシェーダの計算(`UIWaveGauge.fx` の `PSMain`)

座標は UV(`x` 右へ 0〜1、`y` 下へ 0〜1)。`X = x × aspect` を高さ基準の横位置とする。

1. **形**: `mask = tex.a × 丸めの抜き`。丸めは、両端を半径 `corner`(高さ基準)の角丸の四角の符号付き距離で作り、
   縁を 1 px ぶん(`fwidth` で)なめらかにする。
2. **切り**: `x > max(fill, trail)` は `discard`。`fill < x ≤ trail` は `(trailColor.rgb, trailColor.a × color.a × mask)` を返す(全体の不透明度に従う)。
3. **地**: `base = color.rgb × (1.15 − 0.45 × y)`(上を明るく、下を暗く)。上の縁 15% に弱い光(液面)を足す
   (白を強さ 0.15 で、上端から高さの 15% で 0 になるよう直線で弱める)。
4. **筋**: 3 本。`i = 0, 1, 2` ごとに、係数 `k = {1.0, 1.7, 0.6}`、`s = {1.0, −0.7, 1.4}`、位相 `p = {0, 2.1, 4.2}`、
   強さ `w = {1.0, 0.6, 0.45}` として
   `yc = 0.5 + amplitude × sin(2π × frequency × k × (X − time × speed × s) + p)`、
   `glow += w × exp(−((y − yc) / streakWidth)²)`(`X` と `time × speed` はどちらも高さ基準の長さ)。
5. **合成**: `rgb = base + glowColor.rgb × glowColor.a × glow`、`a = color.a × mask`。
   塗りの右端(`fill` の手前 `0.5 × 高さ` の範囲)は筋を強めて、端が光る見た目にする(範囲の入口の 1 倍から端の 1.3 倍へ直線で上げる。
   一律に 1.3 倍すると範囲の境目に段が出るため。W1 で決めた)。
6. 色は飽和させない(`saturate`)。UI は `AlphaBlend` なので、出力は非乗算のアルファ。

数式の係数(1.15、0.45、15%・0.15、k・s・p・w、0.5・1.3)はシェーダの中の定数にする(JSON には出さない)。
見た目の調整で変えるときはこの表を直す。

## 4. 変更するもの(ファイル別の責務)

| ファイル | 変更 |
|---|---|
| `aqEngine/UI/Component/UIWaveGaugeComponent.h`(新規。データだけなので `.cpp` なし) | §3.1 のフィールド |
| `aqEngine/UI/UITypes.h` | `UIShaderType` に `WaveGauge` を足す |
| `aqEngine/UI/UIObject.h` / `.cpp` | `kIsUIRenderComponent<UIWaveGaugeComponent>` と `HasRenderComponent` に足す(描画部品は 1 つだけの判定) |
| `aqEngine/UI/Resource/UIWaveGaugeJson.h` / `.cpp`(新規) | `waveGauge` の JSON と部品のフィールド(テクスチャの読み込み以外)の相互変換: `ReadWaveGaugeFields(JSON, 部品)`(省いたキーは既定、`streakWidth` の下限、`texturePath` まで)と `WriteWaveGaugeFields(部品) → JSON`(`time` は書かない)。UIContext も GPU も要らない純粋な関数にして、ローダーとシリアライザーの両方から使う(T19 が画面なしで試せるように) |
| `aqEngine/UI/Resource/UIDocumentLoader.cpp` | `waveGauge` を読む(`ApplyWaveGauge`。フィールドは `ReadWaveGaugeFields`)。テクスチャの読み込みは `circleGauge` と同じ。他の描画部品との併用は既存と同じく拒否。`streakWidth` の下限 |
| `aqEngine/UI/Resource/UIDocumentSerializer.cpp` | `SerializeWaveGauge`(中身は `WriteWaveGaugeFields`)を足し、描画部品の保存の順に WaveGauge を足す(Image → NineSlice → CircleGauge → WaveGauge)。`time` は書かない |
| `aqEngine/UI/Rendering/UIRenderItem.h` | `WaveGaugeParams` 構造体(§3.3 の CB の中身)を定義し、`UIRenderItem` に持たせる |
| `aqEngine/UI/Rendering/UIBatchRenderCommand.h` | `UIDrawRange` に `WaveGaugeParams` を持たせる |
| `aqEngine/UI/Rendering/UIBatchRenderer.cpp` | `CollectFromObject` で部品から `UIRenderItem` を作る(`GenerateQuad` は `fillAmount = 1`・UV 全体・回転あり。`aspect` を計算)。`BuildBatches` で `WaveGauge` は毎回別の `UIDrawRange` にする |
| `aqEngine/UI/Rendering/UIRenderPipeline.h` / `.cpp` | `waveGaugePS_` の作成、`BindPS` の分岐、CB(80 バイト)の作成と `UpdateWaveGaugeCB` |
| `aqEngine/UI/Rendering/UIBatchRenderCommand.cpp` | `WaveGauge` のとき CB を更新してから描く |
| `aqEngine/Assets/Shader/UIWaveGauge.fx`(新規) | `VSMain`(`UISprite` と同じ素通し)と `PSMain`(§3.4) |
| `aqEngine/Assets/Shader/shader_entries.txt` | `UIWaveGauge.fx VSMain vs` と `PSMain ps` の 2 行(冒頭の本数・エントリ総数の注記も直す) |
| `aqEngine/HID/IKeyboardBackend.h` | `KeyBoardType` の末尾に `Tab` |
| `aqEngine/HID/Win32/DirectInputKeyboardBackend.cpp` | `{ KeyBoardType::Tab, DIK_TAB }` |
| `aqEngine/HID/Mac/CocoaInputSink.cpp` | 列挙に `kVK_Tab = 0x30`、表に `{ KeyBoardType::Tab, kVK_Tab }` |
| `Tools/ReflectionTest/Main.cpp`・`TestData/`・`README.md` | §6 の T19 |
| VS のプロジェクト(`aqEngine/Engine.vcxproj` / `.filters`) | 新しいヘッダ(`UIWaveGaugeComponent.h`・`UIWaveGaugeJson.h`)、`UIWaveGaugeJson.cpp`(`ClCompile`)を登録する(`.fx` は既存の UI シェーダと同じく登録しない。`vs-project-files` スキル。VS は `.cpp` を個別に登録するので、漏れると Windows でだけリンクに失敗する)。CMake は `aqEngine/CMakeLists.txt` の再帰グロブで拾うので変えない |
| `設計書/README.md` | 設計書の一覧にこの書を足す |

**入れないもの**: UI アニメーション(`UIAnimationTrack`)からの色・`fillAmount` の書き換え(波ゲージには効かない。要るときに足す)、
エディタのインスペクター、`fillDir`(右向きだけ)、加算ブレンド。

## 5. スレッド境界

- 部品の値はメインスレッド(UI の更新)で書き、`UIBatchRenderer::CollectFromObject` が `UIRenderItem` に**値で写す**。
  描画スレッドは写した値(`UIDrawRange` の `WaveGaugeParams`)だけを読む(円形ゲージと同じ)。部品への参照を描画側へ渡さない。
- CB は描画スレッドの `UIBatchRenderCommand` の中でだけ更新する。

## 6. フェーズ W1(1 フェーズ)と評価

実装は §4 の全部。テスト方針: **W1 の完了はエンジンだけで判定する**(`ReflectionTest` に T19 を足す)。
画面に出した見た目と、実際のキーの入力は、ゲームの U1・U2(`Game/Docs/11_UI改装設計.md` §8)で**結合の確認**として行い、
W1 の完了条件には入れない。

T19(画面も Engine も作らない。`UIDocumentLoader::Load` は `UIContext`(GPU のパイプラインを作る)が要るので使わず、
`UIWaveGaugeJson` を直接試す。全構成):
- (a) `TestData/T19_WaveGauge.json`(`waveGauge` の中身に §3.1 の全キーを既定と違う値で書いたもの)を JSON として読み、
  `ReadWaveGaugeFields` で全フィールドが書いた値になる。空の `{}` では §3.1 の既定になる。`streakWidth: 0` は 0.005 になる。
- (b) (a) の部品を `WriteWaveGaugeFields` で書いて `ReadWaveGaugeFields` で読み直すと、`time` 以外の全フィールドが同じ(`time` のキーは無い)。
- (c) `KeyBoardType::Tab` の値が `Shift` の次で、既存の値(`Left` = 0 … `Shift`)が変わっていない。
- 描画部品の排他(`waveGauge` と他の描画部品を 1 つの要素に持てない)は、`kIsUIRenderComponent<UIWaveGaugeComponent>` の
  `static_assert` で確かめる(`UIObject.h` の判定はこのテンプレートと `HasRenderComponent` による)。

- [x] Mac(Metal)でエンジンとゲームがビルドでき、警告が増えない。`msl/UIWaveGauge.PSMain.ps.metal` が生成される
- [x] Mac でゲームを起動して、UI のパイプラインの作成(`UIWaveGauge.fx` の Metal の実行時コンパイル)でエラーが出ない(起動ログ)
- [x] `WaveGaugeCBData` の `static_assert`(大きさ 80・各 `offsetof`)と `kIsUIRenderComponent<UIWaveGaugeComponent>` の `static_assert` がビルドで通る
- [ ] (結合の確認。U1 で) HUD の JSON の `waveGauge` が読まれて画面に出る(ローダーの `ApplyWaveGauge` の経路)
- [x] `shader_entries.txt` の注記の本数・総数が実際の行数と合う(`grep -c` で数える)
- [x] `ReflectionTest --selftest` の T19 (a)〜(c) が通り、既存の T1〜T18 が壊れない(Mac・Debug)
- [ ] (結合の確認。U1 で) 値の違う 3 本の波ゲージを並べて、色・塗りがそれぞれの値で描かれる(CB の混線がない)
- [ ] (結合の確認。U2 で) Mac で Tab を押すと押した判定になり、`Shift` など既存のキーが変わらず効く
- [ ] Windows 機の宿題: D3D11 / D3D12 で `UIWaveGauge.fx` が実行時にコンパイルでき、DirectInput で Tab が効く

## 7. 到達点

- **W1 実装済み(2026-12-15、Mac)。** ビルドは警告の増加なし(新しい差分からの警告 0)。`msl/UIWaveGauge.*.metal` が生成され、ゲームの起動で
  UI のパイプラインが作れた(タイトルの UI が描かれる。PS が 1 本でも作れないと UI 全体が出ない作り)。`ReflectionTest --selftest`(Debug)は
  PASS 729・既知の失敗 1 で終了コード 0、T19 は (a)〜(c) の 9 項目とも PASS。
- `--assets <game>/Game/Assets` を付けると T18 (b) が「実データのマニフェストを読めない」で落ちる。MagicDungeon のリポジトリには
  `Game/Assets/AssetManifest.json` が無いためで、W1 の前からの状態(W1 とは関係ない)。
- `shader_entries.txt` の冒頭の注記(.fx の本数・エントリ総数)は W1 の前から実数とずれていた(42 / 37 / 60 → 実際は 47 / 42 / 68)。
  W1 で実数に直した(48 / 43 / 70)。
- `.fx` は VS のプロジェクトに登録しない(既存の UI シェーダも登録されていない。§4 の表の「`UIWaveGauge.fx` を登録」は不要だった)。
- 結合の確認(U1・U2)と Windows 機の宿題は §6 の残りの項目。
