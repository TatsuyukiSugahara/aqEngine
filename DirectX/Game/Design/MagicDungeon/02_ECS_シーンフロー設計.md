# 02. ECS・シーンフロー設計

> 対象コミット: e118fbf / 最終更新: 2026-11-29
> 対応要求: R-14〜R-18([00_企画概要.md](00_企画概要.md))。ルールは [01](01_ゲームルール設計.md)、数値は [03](03_データ仕様.md)

モジュール構成、状態遷移、Component / System の分担を決める。名前空間は `app::md`
(ECS は `app::md::ecs`、ルール関数は `app::md::rules`)。AquaDash の `app::ecs` / `app::aquadash` と分ける。

## 0. 1 フレームの処理順(前提)

`aqEngine/Core/AppHost.cpp` の更新は次の順で進む(2026-11-29 に確認)。以下の設計はこの順を前提にする。

```
入力の更新 → EntityContext::Update(全 System → 遅延コマンドの反映 FlushCommands)
          → モジュールの OnUpdate(= DungeonFlow::Update。メインスレッド)
          → UI の更新 → CameraManager::UpdateAll(カメラの行列を作り直す)
```

- System が積んだ作成・破棄は、**そのフレームの System がすべて終わってから**反映される
  (`EntityContext::Update` → `entityManager_.FlushCommands()`)。同じフレームの後ろの System からは見えない。
- Flow が Component を読む時点では、そのフレームの System はすべて終わっている。
- Flow が書いた値(一時停止など)が System に効くのは、次のフレームから。

## 1. モジュール構成(R-18)

エンジンには起動引数 `-app=<名前>` でアプリのモジュールを選ぶ仕組みがある
(`aqEngine/Core/LaunchOptions.h` の `appName`、`Game/Application/GameModule.cpp` の
`RegisterAppModules` で名前とファクトリを登録)。これを使い、AquaDash と並べて登録する。

```cpp
// GameModule.cpp の RegisterAppModules に 1 件足す(AquaDash の登録はそのまま先頭に残す)
registry.Register("AquaDash",     [] { return std::make_unique<GameModule>(); });
registry.Register("MagicDungeon", [] { return std::make_unique<md::MagicDungeonModule>(); });
```

- 「空なら登録順の先頭」なので、引数なしの起動は今までどおり AquaDash になる。
- `MagicDungeonModule : aq::IAppModule` は `GameModule` を真似て作るが、継承はしない
  (ミニマップ・輪郭線・BGM など AquaDash 専用の持ち物を引き継がないため)。
- System の登録は `MagicDungeonModule::OnRegister` で行う。AquaDash の System は登録されないので、
  互いの System が同じワールドで動くことはない。
- `app::GameFlow`(AquaDash の状態機械。シングルトン)は使わない。マジックダンジョン専用に
  `md::DungeonFlow` を作る。状態の差し替え方(`IGameState` 相当、`ChangeState` を更新の境界で適用する)
  は `GameFlow` と同じ流儀にする。
- `GameInput` は共有する(`GameAction` に項目を足す。[01 §1](01_ゲームルール設計.md))。

| ファイル | 責務 |
|---|---|
| `MagicDungeon/MagicDungeonModule.h/.cpp` | `IAppModule` の実装。`OnInitialize` で `GameInput` と `DungeonFlow` を作る。`OnRegister` で System を登録。`OnUpdate` で `DungeonFlow::Update(dt)`。描画の設定(ライト・影・ポストエフェクトの既定値) |
| `MagicDungeon/Flow/DungeonFlow.h/.cpp` | 状態機械本体。セッションエンティティの作成と破棄。**ダンジョンのワールドの持ち主**(作ったエンティティのハンドル一覧を持ち、§8 で作って §8.3 で壊す) |
| `MagicDungeon/Flow/DungeonStates.h/.cpp` | `TitleState` / `LoadingState` / `InGameState` / `ClearState` / `GameOverState` |
| `MagicDungeon/Rules/*.h/.cpp` | 純粋なルール関数(§5)。ECS・UI・描画に依存しない |
| `MagicDungeon/Data/*.h/.cpp` | JSON を読んで構造体にする(魔法・敵・成長・相性・ダンジョン)。読み込み結果は変更しない値として共有する。ECS・UI・描画に依存しない |
| `MagicDungeon/ECS/*.h/.cpp` | Component / System(§3・§6) |
| `MagicDungeon/UI/*.h/.cpp` | 画面([04](04_UI設計.md)) |

## 2. 状態遷移

```
 Title ──Confirm──▶ Loading ──読み込み完了──▶ InGame ──階段で Confirm──▶ Clear ──「もう一度」──▶ Loading
                                              │                           └「タイトルへ」──▶ Title
                                              └──HP 0──▶ GameOver ──「もう一度」──▶ Loading
                                                                     └「タイトルへ」──▶ Title
```

| 状態 | 入るとき | 毎フレーム | 出るとき |
|---|---|---|---|
| `TitleState` | 前のワールドが残っていれば壊す(§8.3)。タイトル画面を出す | 決定入力で Loading へ | 画面を閉じる |
| `LoadingState` | **前のワールドが残っていれば壊す(§8.3)**。データ JSON 5 種を読むジョブを出す | ジョブが終わったらワールドを作り(§8)、InGame へ | ロード画面を閉じる |
| `InGameState` | HUD を出す。`gameplayPaused = false` | `DungeonResultComponent` を読み、結果が出ていれば Clear / GameOver へ。System の結果を読んで HUD を更新。魔法メニューの開閉と操作([04 §3](04_UI設計.md)) | HUD を閉じる |
| `ClearState` | `gameplayPaused = true`。クリア画面を出す | 選択 | 画面を閉じる |
| `GameOverState` | `gameplayPaused = true`。ゲームオーバー画面を出す | 選択 | 画面を閉じる |

- 「もう一度」は**ワールドを作り直す**(敵・宝箱・扉・プレイヤーを初期状態から作る)。
  AquaDash の `ReactivateAll` のような「状態だけ戻す」方式は採らない。プロトタイプでは作り直す方が
  漏れが無く、ワールドが小さいので遅くもならない。
- ワールドを壊すのは「Loading に入るとき」と「Title に入るとき」の 2 か所で、どちらも §8.3 の同じ関数を呼ぶ。
- **結果が出たフレームの次のフレームから、ゲームの System は止まる**(§6 の実行条件)。
  `ChangeState` は更新の境界で適用され、`ClearState::OnEnter` で `gameplayPaused` を立てても System には
  1 フレーム遅れて効く(§0)。そのため一時停止だけには頼らず、System 自身が結果欄を見て止まる。

## 3. Component

### 3.1 セッション(共有状態。1 体だけ)

AquaDash の `SessionComponent`(`Game/Application/ECS/SessionComponent.h`)と同じ方式。
セッションエンティティ 1 体に載せ、`EntityContext::GetSingletonComponent` で取る。

| Component | 主なデータ | 書く側 / 読む側 |
|---|---|---|
| `DungeonSessionComponent` | `gameplayPaused`、読み込んだデータ一式(`shared_ptr<const GameData>`。魔法表・敵表・成長表・相性表・ダンジョン)、プレイヤーのハンドル、通路のマス目(§4) | **メインスレッドの状態クラスだけが書く**。System は const で読むだけ |
| `DungeonResultComponent` | 結果(`None` / `Cleared` / `Dead`)、撃破数 | **System が書く**。結果は `StairsSystem`(`Cleared`)と `PlayerHealthSystem`(`Dead`)、撃破数は `CombatSystem`。メインスレッドの `InGameState` が読む |

- 結果欄を `DungeonSessionComponent` と分けるのは、「メインだけが書く」という `SessionComponent` の決まりを
  崩さないため。書く System は 1 つの値につき 1 つに限る。
- **クリアと死亡が同じフレームに起きたら死亡を優先する。** `PlayerHealthSystem` を `StairsSystem` より前に置き、
  `StairsSystem` は結果がまだ `None` で、HP が 1 以上のときだけ `Cleared` を書く。
- 経過時間は `InGameState` がメインスレッドで数える(一時停止中とメニュー中は数えない)。Component には置かない。
- 作り直しのたびに、`DungeonResultComponent` を初期値に戻す(§8)。

### 3.2 プレイヤー

| Component | 主なデータ | 用途 |
|---|---|---|
| `PlayerInputComponent`(md 版) | 移動ベクトル、攻撃・魔法・調べるの押下、スロット切り替え | `GameInput` から転写する。AquaDash の同名 Component とは名前空間で分ける |
| `MoverComponent` | 速度、向き(Y 回転)、当たり半径 | プレイヤーと敵が共有する移動の状態 |
| `PlayerStatsComponent` | レベル、今のレベルで貯めた経験値、現在 HP / MP、ステータス 6 種([01 §6](01_ゲームルール設計.md))、無敵の残り時間、物理攻撃の再使用待ち | 成長と戦闘 |
| `MagicInventoryComponent` | 所持魔法リスト(最大 6)、スロット 3 つ、選択中スロット、魔法ごとの再使用待ち | 魔法の所持と装備([01 §4](01_ゲームルール設計.md)) |
| `NotificationComponent` | 表示待ちの通知(固定長のリング。文字列 ID と引数) | 宝箱・レベルアップ・「無効」などの通知を System から UI へ渡す |

### 3.3 敵・攻撃・物

| Component | 主なデータ | 用途 |
|---|---|---|
| `EnemyComponent` | 敵の種類 ID、属性、現在 HP、状態(待機 / 追跡 / 予備動作 / 攻撃 / ひるみ / **倒れた**)、状態の残り時間、初期位置、所属する部屋 ID | 敵 1 体 |
| `AttackIntentComponent` | 今フレームの攻撃(なし / 扇 / 円)、中心、向き、半径、角度、属性、ダメージ、「誰の攻撃か」 | **攻撃する側(プレイヤー・敵)に最初から付けておく**。`PlayerControlSystem` / `EnemyAISystem` が書き、同じフレームの `CombatSystem` が読んで「なし」に戻す。エンティティを作らないので、遅延コマンドを待たずに同じフレームで判定できる |
| `ProjectileComponent` | 魔法 ID、属性、ダメージ、速度ベクトル、残りの射程、**消えた印** | 飛んでいる魔法の弾。遅延コマンドで作るので、撃った次のフレームから飛ぶ |
| `ChestComponent` | 宝箱 ID、中身の魔法 ID、開いたかどうか | 宝箱 |
| `DoorComponent` | 扉 ID、開く条件の部屋 ID、開いたかどうか、塞いでいるマスの位置 | 扉 |
| `StairsComponent` | なし(印) | 階段 |
| `FloatingTextComponent` | 文字(ダメージ数値 / 「無効」)、ワールド座標、残り時間 | 敵の頭上に出る文字。表示はメインスレッドの UI が読んで出す([04 §2](04_UI設計.md)) |

- **倒れた敵と、当たって消えた弾**は、破棄の遅延コマンドを積むのと同時に「倒れた」「消えた印」を立てる。
  破棄が反映されるまでの間(同じフレームの後ろの System)は、どの System もこの印の付いたものを無視する。
  扉の「部屋の敵が全滅」も、倒れた印の無い敵を数える。
- 見た目は既存の Component を使う。
  - 主人公: `SkeletalMeshComponent` + `AnimationComponent`(`Assets/animData/idle.tka`・`walk.tka`・`run.tka`)。
  - 床と壁: `InstancedStaticMeshComponent` + `InstancedPointListComponent`(床で 1 体、壁で 1 体。全マスを
    インスタンス点として積み、動かないので `BakeStatic` する)。前例は AquaDash の路面
    (`Game/Application/Flow/AquaDashStates.cpp` の路面メッシュ作成)。メッシュは
    `BoxStaticMeshComponent::RegisterInstancedMesh` で共有の箱を登録して使う。
    `BoxStaticMeshComponent` を並べるだけではインスタンス描画にならない。
  - 扉・宝箱・階段・敵: 数が少ない(合わせて 40 個以下)ので 1 つずつ `BoxStaticMeshComponent`。
- どの Component も実行時だけに使うので `Reflect` は空にする。Prefab 化と Level エディタ対応は
  プロトタイプの範囲外。

## 4. 当たり判定(マス目方式)

**Bullet(`aqEngine/Physics/`)は使わず、ダンジョンのマス目で判定する。**

| 理由 | 中身 |
|---|---|
| ダンジョンがマス目でできている | 壁は「通れないマス」なので、マス目を引くだけで判定できる。壁ごとに剛体を作る必要が無い |
| Game 側に使った実績が無い | `CharacterController` / `GhostBody` は Game のどこからも使われておらず(2026-11-29 に grep で確認)、ECS の `GhostBodyComponent` は中身が空。ワーカースレッドから呼んでよいかも確かめていない |
| 決まった結果になる | 同じ入力なら同じ結果になり、テストしやすい |

- 円とマス目: 移動先の円が重なる壁のマスを集め、X と Z を別々に押し戻す(壁に沿って滑る)。
  1 フレームの移動量が半径を超えないよう、超えるときは分けて動かす。
- 通れるかどうかを並べたマス目は `DungeonSessionComponent` に置き、変更しない値として読む。
  **扉だけが変わる**ので、扉は別の配列(扉が塞ぐマス → 開いたか)で持ち、`DoorSystem` だけが書く。
  移動の System は、扉の配列を前フレームの値として読む(`DoorSystem` を移動より後に置く)。
- 攻撃とキャラクター: 円と円、扇と円(距離と角度)。敵の数が少ない(1 部屋 2〜4 体、合計 20 体以下)ので、
  総当たりで足りる。
- 将来、斜面や複数階が要るようになったら Bullet への切り替えを検討する(このときは
  `DirectX/設計書/` 側に Physics の ECS 統合の設計を先に書く)。

## 5. ルール関数(`app::md::rules`)

ECS からも UI からも呼ぶ計算を、状態を持たない関数にまとめる。自己テスト([05](05_実装フェーズ計画.md))の対象。

| 関数 | 中身 | 一次資料 |
|---|---|---|
| `CanDamage(enemyAttr, attackAttr, table)` | 相性表で通るか | [01 §3](01_ゲームルール設計.md) |
| `CalcMeleeDamage` / `CalcMagicDamage` / `CalcEnemyDamage` | ダメージ式 | [01 §2](01_ゲームルール設計.md) |
| `AcquireMagic(inventory, magicId)` | 宝箱で手に入れたときの割り当て。結果(スロットに入った / リストだけ / 重複で MP 回復)を返す | [01 §4.2](01_ゲームルール設計.md) |
| `AssignSlot` / `ClearSlot` / `SwapSlots` | 魔法メニューの操作 | [01 §4.3](01_ゲームルール設計.md) |
| `AddExp(stats, exp, growth)` | 経験値を足し、上がったレベルの数を返す | [01 §6](01_ゲームルール設計.md) |
| `StatsAtLevel(level, growth)` | そのレベルのステータス(表を優先し、無い項目は式) | [03 §3](03_データ仕様.md) |
| `ResolveCircleVsGrid` | §4 の押し戻し | — |
| `CanReachStairs(dungeon, magicTable, attributeTable)` | 詰み防止の検査 | [03 §6.3](03_データ仕様.md) |

## 6. System(実行順)

**実行条件**: `gameplayPaused` が true か、`DungeonResultComponent` の結果が `None` でないときは、
`PlayerInputSystem` と `DungeonCameraSystem` と `FloatingTextSystem` 以外すべて何もしない。

| # | System | 処理 | 書く Component |
|---|---|---|---|
| 1 | `PlayerInputSystem`(md 版) | `GameInput` → `PlayerInputComponent` | PlayerInput |
| 2 | `PlayerControlSystem` | 移動の目標速度と向き。物理攻撃 → 自分の `AttackIntent` に扇を書く。魔法 → MP と再使用待ちを確かめ、`Cone` / `Nova` は `AttackIntent` に書き、`Projectile` は弾の作成の遅延コマンドを積む。スロット切り替え。MP 回復。無敵時間 | Mover(プレイヤー)、AttackIntent(プレイヤー)、PlayerStats、MagicInventory |
| 3 | `EnemyAISystem` | 敵の状態機械([01 §2.3](01_ゲームルール設計.md))。攻撃のとき自分の `AttackIntent` に書く | Mover(敵)、AttackIntent(敵)、Enemy(状態) |
| 4 | `MovementSystem` | Mover の速度で動かし、マス目で押し戻す(§4)。敵どうしの押し合い | Transform |
| 5 | `ProjectileSystem` | 弾を動かす。壁 → 消えた印 + 破棄の遅延コマンド | Projectile、Transform(弾) |
| 6 | `CombatSystem` | 全員の `AttackIntent` と、消えていない弾の命中を集めてダメージを決める(相性 → 0 / 通る)。HP を減らし、ひるみ・無敵を付け、文字を出す(作成の遅延コマンド)。命中した弾 → 消えた印 + 破棄。撃破 → 倒れた印 + 破棄、経験値を足す(`rules::AddExp`)→ レベルアップの通知。読んだ `AttackIntent` を「なし」に戻す | Enemy(HP・ひるみ・倒れた)、PlayerStats、AttackIntent、Projectile(消えた印)、Notification、DungeonResult(撃破数) |
| 7 | `PlayerHealthSystem` | プレイヤーの HP が 0 → 結果を `Dead` に | DungeonResult(結果) |
| 8 | `InteractSystem` | プレイヤーの近くの宝箱 / 階段に調べる入力があれば処理。宝箱 → `rules::AcquireMagic` → 通知。階段 → `StairsComponent` の近くにいる印を立てる | Chest、MagicInventory、PlayerStats(MP 回復)、Notification |
| 9 | `StairsSystem` | 階段で調べた印があり、結果が `None` で HP が 1 以上 → 結果を `Cleared` に | DungeonResult(結果) |
| 10 | `DoorSystem` | 部屋の敵(倒れた印の無いもの)が 0 になった扉を開く(見た目を下げ、扉の配列を開にする) | Door、Transform(扉) |
| 11 | `DungeonCameraSystem` | 斜め見下ろしの追従(指数平滑)。カメラは揺らさない | カメラ |
| 12 | `PlayerAnimationSystem` | 速さに応じて待機 / 歩き / 走りを切り替える(`AnimationComponent::Play`) | Animation |
| 13 | `FloatingTextSystem` | 頭上の文字の残り時間を減らし、少し上へ動かす。0 になったら破棄の遅延コマンドを積む。**一時停止中と結果が出たあとも動かす**(残った文字が消えるように) | FloatingText |
| — | エンジンの `HierarcicalTransformSystem` / `AnimationSystem` / `RenderSystem` | 既存 | — |

- 依存は `EntityContext::AddSystem<T, 先に動く System...>` と `AddDependency` で、この表の順に一列につなぐ
  (同じ Component を書く System を並走させないため。AquaDash の `GameModule::OnRegister` と同じ書き方)。
  並列化はプロトタイプでは狙わない。
- 文字の寿命を持つのは `FloatingTextSystem` だけで、Flow と UI は読むだけ(消さない)。
- 床と壁のメッシュを `RegisterInstancedMesh` で登録する名前は、`md_` で始める。登録は名前で共有され、同じ名前なら
  前に登録したメッシュが返る(`DirectX/設計書/README.md` の既知の課題「`InstancedStaticMesh::RegisterFromData` は…」)。
  プロトタイプの箱は形が 1 つなので困らないが、ダンジョンごとに形を変えるときは名前にダンジョン ID を含める。
- System の中で作る / 消すものは、**弾・頭上の文字の作成と、敵・弾・文字の破棄だけ**で、すべて
  遅延コマンド(`RequestDestroyEntity` 等)で行う(`cpp-gamedev` の architecture.md §5)。
  攻撃の判定はエンティティを作らない(`AttackIntent`)ので、遅延の影響を受けない。
- `CombatSystem` は `AttackIntent` と弾の両方を受けるので、ダメージの出口は 1 か所になる。
  「相性が合わないと 0」はここでだけ判定する。
- 1 回の攻撃でダメージが 1 回だけ入ることは P2、撃破の経験値が 1 回だけ入ることは P3(物理)と P4(弾と殴りが同じフレーム)の評価で確かめる([05](05_実装フェーズ計画.md))。

## 7. メインスレッドとの受け渡し

- **HUD**: AquaDash と同じく、`InGameState::OnUpdate`(メインスレッド)が `EntityContext::GetComponent` で
  `PlayerStats` / `MagicInventory` / `Notification` / `FloatingText` を読み、画面クラスの `SetHUD(...)` に渡す
  (前例: `Game/Application/Flow/AquaDashStates.cpp` の `InGameState::OnUpdate`)。
  §0 のとおり、Flow が読む時点でそのフレームの System は終わっているので、読んでいる最中に書き換わることは無い。
- **魔法メニュー**: 開くと `gameplayPaused = true` にする。`gameplayPaused` が System に効くのは次のフレームからだが、
  メニューの操作はメインスレッドで、そのフレームの System が終わったあとに行う(§0)ので、`MagicInventory` を書く
  System(#2・#8)と重ならない。次のフレームからは #2・#8 が止まる。閉じるときに `gameplayPaused = false` に戻す。
  メニューの入力の扱いは [04 §3](04_UI設計.md)。
- **通知**: System は `NotificationComponent` のリングに積むだけ。メインスレッドが読んで表示し、読んだ位置を進める。
  書く側と読む側の位置は別の変数にし、それぞれ片方のスレッドしか書かない。

## 8. ワールドの作成と破棄

### 8.1 読み込み(LoadingState)

1. データ JSON 5 種([03](03_データ仕様.md))を ThreadPool のジョブで読む。完了を待つ間もロード画面は描き続ける
   (AquaDash の `LoadingState` と同じ)。読み込みに失敗したら、ログを出してタイトルへ戻す。
2. ジョブが終わったら、メインスレッドで §8.2 を行う。

### 8.2 作成

- ダンジョンのマス目から、床・壁・扉・宝箱・階段・敵・プレイヤーのエンティティを作る(メインスレッド。
  System の外なので遅延コマンドを使わずに作ってよい)。
- 作ったエンティティのハンドルはすべて `DungeonFlow` の一覧に入れる(壊すときに使う)。
- `DungeonSessionComponent` のデータとプレイヤーのハンドルを書き、`DungeonResultComponent` を初期値に戻す。
- ライトは天井からの点光源を部屋ごとに 1 つ + 弱い環境光。影は主人公だけにかける
  (具体的な描画の設定は P1 で決めて追記する)。

### 8.3 破棄

AquaDash の `DestroyStageWorld`(`Game/Application/Flow/AquaDashStates.cpp`)と同じ手順で行う。

1. 一覧のハンドルを `RequestDestroyEntity` する。System が途中で作った弾・文字も、
   `ProjectileComponent` / `FloatingTextComponent` を持つものをすべて同じく積む(一覧に入っていないため)。
2. `DungeonSessionComponent` のデータとハンドルを空にする。
3. レンダースレッドを止めて GPU を待ってから、`EntityContext::FlushPendingCommands()` で破棄を確定する
   (描画中のフレームが参照しているバッファを消さないため)。

## 9. チェックポイント

- [ ] `-app=MagicDungeon` で起動でき、`-app=AquaDash` と引数なしの起動が今までと変わらない(P0)
- [ ] AquaDash の System がマジックダンジョンのワールドで動いていない(登録した System の一覧をログに出して確かめる。P0)
- [ ] **System の中**で作る / 消す処理が遅延コマンドだけになっている。`ECS/` 以下の System の .cpp で
      `CreateEntity` / 即時の破棄を呼んでいないことを grep で確かめ、呼び出し先(自作の補助関数)の中身も読む(P2・P4)
- [ ] 相性の判定が `rules::CanDamage` の 1 か所だけにある(P5)
- [ ] 「もう一度」を 3 回くり返しても、エンティティの数が増えていかない(各回の読み込み直後にエンティティ数をログに出す。P2)
- [ ] 結果が出たフレームの次のフレームから、敵の攻撃でプレイヤーの HP が減らない(階段の上で敵に触れたまま降りる。P5)
