# 地面の円(GroundDisc)設計(フォワード描画の床の上に敷く、半透明の円)

> 対象コミット: 0f4cabe / 最終更新: 2026-12-08 / **状態: 設計はユーザー承認済み(2026-12-08)。レビューの指摘は §8**

地面に敷く半透明の円(攻撃の予測円・魔法の範囲表示など)を、`BoxStaticMeshComponent` の使い方の 1 つとして足す。
きっかけは MagicDungeon の敵の攻撃予測円。ゲーム側の設計は `Game/Docs/08_戦闘の手応え設計.md` §2.5(ゲーム側リポジトリ)。

## 1. 背景(実コードで確認した事実)

- 投影デカール(`DecalComponent` + `DecalPass`)は、G-Buffer(`GBuffer2` の worldPos・`GBuffer3` の pixelTag)に書かれた面にしか貼れない
  (`Assets/Shader/Decal.fx`)。`InstancedStaticMesh`(MagicDungeon の床・壁)は **`ForwardPass` が描く**(`ForwardPass.cpp` の `frame.instancedItems`)ので、
  G-Buffer に入らず、デカールが貼れない(実機で確認: `DecalComponent` は `Ready` でも何も描かれなかった)。
- シーンの深度バッファを SRV として読む経路は無い(深度から位置を復元するデカールは、描画パスの新設になり大きい)。
- `ForwardPass` は `RenderItem::translucent` が立った forward アイテムを、不透明のあとに奥→手前の順で `AlphaBlend` で描く。**変更前は `instancedItems`(床・壁)を半透明より後に描き、半透明も深度を書いていた**ため、そのままだと板の下の床が消える(§3 で直した)。
- `BoxStaticMeshComponent` は共有の単位キューブ(±0.5)を `SimpleBox` シェーダで描く(`BodyComponentSystem.cpp`)。単色は `MaterialCB.params[0]`。

## 2. 方式と選択理由

**床は平らなので、投影はせず、薄い箱(板)を床の少し上に置いて、シェーダで円を描く**。

- 板(単位キューブを `scale = (直径, 0.02, 直径)` にしたもの)の上面に、ピクセルシェーダで円・輪郭・塗りを描き、円の外は `discard`(または alpha 0)。
  テクスチャは使わない(滑らかな縁・塗りの広がりをシェーダで計算できる。ロード待ちの出遅れもない)。
- 半透明は既存の `translucent` の経路(`AlphaBlend`・奥→手前)に乗せる。**描画パスは増やさない**。
- 床が平らでない場所(段差・斜面)には貼れない(板は床に沿わない)。投影デカールの代わりではなく、「平らな床の上の円」専用。必要になれば深度デカールを別に設計する。

## 3. 変更するもの(ファイル別責務)

| ファイル | 変更 |
|---|---|
| `Rendering/Pipeline/Passes/ForwardPass.cpp` | `instancedItems` を半透明より前に描く。半透明を描く間だけ深度を `ReadOnly`(`SetDepthModeCommand`。`SetBlendModeCommand.h` に足した)にして、終わったら `ReadWrite` に戻す |
| `Assets/Shader/shader_entries.txt` | `GroundDisc.fx` の VS / PS の 2 行 |
| `Assets/Shader/GroundDisc.fx`(新規) | VS は `SimpleBox` と同じ入力で、ローカル位置 `position.xz` を `TEXCOORD1` で PS へ渡す(共有キューブの UV は全頂点 (0,0))。PS は `r = length(localPos.xz) * 2`(0 〜 1)から、輪郭(`r` が 1 付近の帯)と塗り(`r < fill`)のアルファを `smoothstep` で作り、色は `params[0].rgb`、アルファは `params[0].a` × マスク。マスクは `r ≥ 1` で必ず 0(箱の側面・辺の筋を出さない)。0 なら `clip`。`params[1] = (fill, ringWidth, 0, 0)` |
| `Graphics/StaticMesh.h/.cpp` | `ShaderType::GroundDisc` を enum の**末尾**に足す。表は enum の値で引くので、未登録だった `InstancedGrass` の埋め草の行を足してから `GroundDisc` の行を足し、`static_assert` で数を合わせる。`SetForwardTranslucent(bool)` と `translucent_` を足し、`FillRenderItem` で `item.translucent` を立てる(アルファは `params[0].a`) |
| `Component/BodyComponentSystem.h/.cpp` | `BoxStaticMeshComponent::SetGroundDisc()`(`SetPBRMaterial` と同じく**初期化前(最初の `Update` より前)だけ有効**。シェーダ種別を `GroundDisc`・半透明にする)と `SetDiscParams(float fill, float ringWidth)`(`params[1]`。初期化前は保持し、初期化完了時に反映)。`SetPBRMaterial` と両方呼んだら `SetGroundDisc` が優先。色・不透明度は既存の `SetColor`(アルファが不透明度)。`BodyComponentSystem` の forward への振り分けは `default` に入るので変更なし |
| `Component/` の Reflect | 永続化しない(ゲームがコードで作る。エディタでの編集は範囲外) |

## 4. 実装上の注意

- 板の**下端**を床から 0.02〜0.05 離す(`scale.y = 0.02` なら中心は床 + 0.03〜0.06)。深度テストで床には隠れず、壁や人には隠れる。半透明の板は深度を書かない(ReadOnly)ので、重なった円・後ろの粒子を隠さない。
- 半透明の影: `HardShadowRenderer` は `translucent` を影に落とさない(実装済み)。受ける側は `receiveShadow = false`。
- `GroundDisc.fx` は `SimpleBox.fx` と同じ頂点の入力・定数バッファ(b0/b2)を使う。Vulkan / Metal のシェーダ変換が通るか(`.fx` の一覧・変換の登録先)を確認する。**動作確認は D3D12 だけ**(他は未確認と明記)。
- `scale.y` を 0.02 にした箱の側面は `r ≥ 1`(円の外)なので `discard` で消える(§3 のとおり、マスクは `r ≥ 1` で必ず 0)。底面は背面カリングで描かれない。

## 5. フェーズ

### G0 エンジン

**実装**: §3 の変更。**評価**
- [x] 自動: CMake の `Game` のビルドが通る(エンジン単体の sln・サンプルは未確認)。描画順の変更で MagicDungeon の床・壁・敵が今までどおり描かれる(2026-12-08。ユーザーが実機で確認)
- [x] 自動(ユーザーが実機で確認。2026-12-08): MagicDungeon の床の上に `SetGroundDisc` の板を置いて撮影し、円・輪郭・塗りが描かれる(床に隠れない・壁の向こうは隠れる)
- [ ] 自動: D3D12 のデバッグレイヤの警告なし
- [ ] ユーザー確認: 円の縁が滑らかで、半透明で、床の模様が透けて見える

### G1 ゲーム側(別リポジトリ。`08_戦闘の手応え設計.md` §2.5 を直して実装)

予測円を 1 エンティティ(`BoxStaticMeshComponent` + `SetGroundDisc`)にする。塗りは `fill` を 0 → 1 へ動かす。デカール・テクスチャ・先読みの 2 枚は不要になるので消す。

## 6. チェックポイント

- [ ] G0 の評価欄が埋まる
- [ ] README の索引にこの設計書を足した
- [ ] ゲーム側 08 §2.5 とコードを直した(G1)

## 8. レビューの指摘と対応(2026-12-08。Claude の別エージェント。ユーザー指示で Codex の代わり)

重大 1・中 4・軽 7 を受けた。重大の描画順は実コードで確かめた(`ForwardPass.cpp:79-99`)。

| # | 指摘 | 対応 |
|---|---|---|
| 1(重) | instanced の床が半透明より後に描かれ、円の内側の床が消える | 採用。`instancedItems` を半透明の前へ(§3 の ForwardPass 行) |
| 2 | 半透明が深度を書き、重なった円が欠ける | 採用。半透明の間は深度 `ReadOnly` |
| 3 | ShaderType の表の添字がずれる | 採用。末尾に足し、埋め草の行と `static_assert` |
| 4 | `shader_entries.txt` への登録が無い | 採用 |
| 5 | パーティクルの Mesh 経路の検討が無い | 採用。fill を外から毎フレーム動かしにくく、アセットも要るので採らない |
| 6〜9 | Box の振り分け・SetDiscParams の初期化前の扱い・優先順位・アルファ・VS 出力 | 採用(§3 へ反映) |
| 10 | 側面・辺の筋 | 採用。マスクは `r ≥ 1` で必ず 0 |
| 11 | SkeletalMesh の半透明は確かめられない | 対象外と明記 |
| 12 | 板の置き方(下端か中心か) | 採用(§4) |

> 注: §3 の責務表への反映は実装時に実コードと突き合わせて行う(ForwardPass / StaticMesh / shader_entries / BoxStaticMeshComponent の各行)。
