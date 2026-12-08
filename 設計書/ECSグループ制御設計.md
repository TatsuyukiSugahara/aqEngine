# ECS グループ制御設計(一時停止・描画停止・ヒットストップ)

> 対象コミット: cf1eefe / 最終更新: 2026-12-08 / **状態: 承認済み。E1・E2 実装済み(Windows で MSVC のビルドと `ECSGroupTest` の実行まで済み。`Sample` の目視が未。§10)**

**エンティティ**と**コンポーネントの型**に、アプリが意味を決める**グループビット**(数値)を持たせ、`EntityManager` に対して
「このビットに当たるものを止める」「描画しない」「指定した秒数だけ止める(ヒットストップ)」を指示できるようにする。
ビットの意味(プレイヤー・敵・弾・AI・演出など)はアプリ側で決める。エンジンは意味を持たない。

止める対象は 2 通りで指定でき、同じマスクで一緒に使える。

- **エンティティのビット**: 「このエンティティ(プレイヤー・敵など)を止める」。**付けるコードを書かなくてよい**。
  コンポーネントの定義に `EntityGroupBits` を宣言しておくと、そのコンポーネントを持つエンティティに**自動で付く**(§2.1)。
  個別に足したいときだけ `SetGroupBits`。
- **コンポーネントの型のビット**: 「このコンポーネントを処理する System を止める」(例: AI コンポーネントだけ止めても、
  描画やアニメは動く)。コンポーネントの定義に `GroupBits` を宣言する(§2.1)。
- **System のビット**: 「この System を丸ごと止める」。`SystemBase::GetGroupBits()` を override して返す(§5.1)。
  走査の中身を問わず、停止マスクに当たれば `Update` を呼ばない(System 単位で止めたいときの一番簡単な手段)。

図解(ブラウザで開く): [ECSグループ制御設計図.html](ECSグループ制御設計図.html)

## 0. 要求と結論

| 要求 | 結論 |
|---|---|
| 一時停止などをエンジン機能で足したい | 実現できる。`Foreach` の走査でエンティティごとに「止めるか」を判定する |
| タグなどの数値はアプリ側で決め、数値(bit)で渡したい | `uint32_t` のビットマスク。エンジンは予約ビットを持たない |
| `EntityManager` に対して、指定した対象を止める | `SetPausedMask` / `PauseGroups` / `ResumeGroups`(§2) |
| Component を作るときに設定できる / このコンポーネントに対して止める | コンポーネントの定義に `GroupBits` を宣言する(§2.1)。そのビットを止めると、そのコンポーネントを走査する System が止まる(§4) |
| 描画も同じように | `SetHiddenMask`(描画する側の走査で判定。§4) |
| ヒットストップ | 「指定した秒数だけ止める」時限版を同じ仕組みに載せる。グループ単位と、1 体単位の両方(§3) |
| System の更新も止めたい | `SystemBase::GetGroupBits()` を持たせ、`SystemManager::Update` が停止マスクに当たる System を呼ばない(§5.1) |

## 1. 方式の選択

エンティティが持つグループビットを、**`EntitySlot`(ID → 位置の表。`EntityManager::slots_`)に置く**。
`Foreach` は行ごとに `MakeEntity(id)` を通る(`EntityView::ForEach`)ので、その中で判定できる。個別のビットと時限はスロット表に持ち、コンポーネントから自動で付くビットは Chunk に 1 つ持つ(Chunk を分けない。§2.1)。

| 案 | 内容 | 採否 |
|---|---|---|
| A. `EntitySlot` に置く(採用) | 既存のスロット表に `GroupMask groupBits`(個別に足すビット)と `float freezeRemaining` を足す。自動のビットは Chunk に `entityGroupBits` を 1 つ足すだけ(Chunk は分けない。Archetype は変更なし)。個別のビットの変更は即時(構造変更でない) | 採用 |
| B. Chunk 単位の共有タグ | タグ別に Chunk を分け、止める Chunk ごと飛ばす。速いが、タグを変えるたびにエンティティを別の Chunk へ移す構造変更になり、実装が重い | 不採用(エンティティ数が少ない用途に見合わない) |
| C. タグ用のコンポーネント | `GroupComponent` を足す。`Foreach` が行ごとに別コンポーネントを引く必要があり、Archetype も増える | 不採用 |
| D. System 単位で止める | `SystemBase` ごとに止める。対象のエンティティを選べない(敵だけ止める、ができない) | 単独では不採用。A と**併用**する(§5.1。System の丸ごと停止も同じマスクで指示できる) |

## 2. API

### 2.1 コンポーネントのグループビットの宣言(Component を作るときに設定)

コンポーネントのクラスに、次の 2 つを(必要なものだけ)書く。書かなければ 0(どのマスクにも当たらない)。
値はアプリが決める定数(エンジンは意味を持たない)。

| 宣言 | 効き方 |
|---|---|
| `static constexpr GroupMask EntityGroupBits` | このコンポーネントを**持つエンティティ**に自動で付くビット。生成・`AddComponent`・`RemoveComponent` に追従する(付けるコードは書かない) |
| `static constexpr GroupMask GroupBits` | このコンポーネントを**走査する System** にだけ効くビット(エンティティ全体は止めない) |

```cpp
// アプリ側の定数(例)
namespace app::group { constexpr aq::ecs::GroupMask PLAYER = 1u << 0, ENEMY = 1u << 1, AI = 1u << 2, FX = 1u << 3; }

class EnemyComponent : public aq::ecs::IComponent        // 「敵」を表すコンポーネント
{
    ecsComponent(app::EnemyComponent);
public:
    static constexpr aq::ecs::GroupMask EntityGroupBits = app::group::ENEMY;   // 持つエンティティに自動で付く
};

class EnemyAIComponent : public aq::ecs::IComponent
{
    ecsComponent(app::EnemyAIComponent);
public:
    static constexpr aq::ecs::GroupMask GroupBits = app::group::AI;            // AI を走査する System にだけ効く
};

// 生成: 引数は要らない。EnemyComponent を持つので ENEMY が自動で付く
context.CreateEntity<EnemyComponent, EnemyAIComponent, ...>();
```

- 1 つのコンポーネントに複数のビットを OR で付けられる。
- **仕組み**: 2 つの値はコンポーネントの登録時に型情報(`TypeInfo` / `ComponentRegistry`)へ写す(`ecsComponent` が登録するので、
  Prefab・実行時の型リストからの生成でも同じ値が使える)。Chunk(= Archetype)ごとに `entityGroupBits`(持つ型の `EntityGroupBits` の OR)を
  **Chunk を作るときに 1 回だけ**求めて持つ。`AddComponent` / `RemoveComponent` はエンティティが別の Chunk へ移るだけなので、
  自動で追従する。エンティティごとの記憶は要らない。
- `CreateEntity<Args...>(entityBits)` のような生成時の引数は付けない。個別に足したいときだけ §2.3 の `SetGroupBits`(自動のビットに OR される)。

### 2.2 ビットの一元管理(`Types.h`)

ビットの定義は**アプリ側の 1 つのヘッダ**(`Game/Application/Types.h`)に集める。
コンポーネントの宣言・`PauseGroups`・`SetHiddenMask` はすべてここの名前を使い、数値を直接書かない。
エンジンは、そのヘッダを書きやすくする**補助だけ**を持つ(ビットの意味は持たない)。

| エンジンの補助(`ECS/GroupMask.h`) | 内容 |
|---|---|
| `using GroupMask = uint32_t;`、`constexpr GroupMask GroupBit(uint32_t index)` | `1u << index`。`index` が範囲外(32 以上)ならコンパイルエラー(`static_assert` / `consteval`) |
| `constexpr bool GroupMasksAreUnique(std::initializer_list<GroupMask>)` | 並べたビットが重ならず、どれも 1 ビットだけかを確かめる(`static_assert` に渡す) |
| `GroupRegistry::SetName(uint32_t index, const char*)`(デバッグ用。任意) | ビット番号に名前を付ける。デバッグ UI とログで「ENEMY」のように表示する。登録しなくても動く |

```cpp
// Game/Application/Types.h : アプリのビットの一覧(ここだけを見れば全部わかる)
#pragma once
#include "ECS/GroupMask.h"

namespace app::group
{
    // 対象(エンティティ。コンポーネントの EntityGroupBits で自動で付く)
    constexpr aq::ecs::GroupMask PLAYER     = aq::ecs::GroupBit(0);
    constexpr aq::ecs::GroupMask ENEMY      = aq::ecs::GroupBit(1);
    constexpr aq::ecs::GroupMask PROJECTILE = aq::ecs::GroupBit(2);
    // 処理(コンポーネントの GroupBits。その型を走査する System にだけ効く)
    constexpr aq::ecs::GroupMask AI         = aq::ecs::GroupBit(8);
    constexpr aq::ecs::GroupMask FX         = aq::ecs::GroupBit(9);

    // まとまり(OR で作る)
    constexpr aq::ecs::GroupMask ACTORS     = PLAYER | ENEMY | PROJECTILE;

    static_assert(aq::ecs::GroupMasksAreUnique({ PLAYER, ENEMY, PROJECTILE, AI, FX }), "グループのビットが重なっている");
}
```

- 起動時に `GroupRegistry::SetName` で名前を付ける呼び出しは、`Types.h` に対の `Types.cpp`(`RegisterGroupNames()`)を置いて 1 か所にまとめる。
- 「対象」と「処理」でビット番号の範囲を分けるのは、アプリの規則(エンジンは区別しない)。

### 2.3 EntityManager の API

`aq::ecs::EntityManager`(`EntityContext` の同名の窓口も足す。`Entity` ラッパーに `GetGroupBits` / `SetGroupBits` を足す)。

| API | 動作 | 呼べる場所 |
|---|---|---|
| `void SetGroupBits(const EntityHandle&, GroupMask bits)` / `GroupMask GetGroupBits(const EntityHandle&) const` | **個別に足す**グループビット(`EntitySlot`。既定 0)。自動のビット(`EntityGroupBits`)に OR される。`GetGroupBits` は OR した結果を返す | メインスレッド(Update の外)と `RequestCreateEntity` の `onCreated` の中 |
| `void SetPausedMask(uint32_t)` / `PauseGroups(uint32_t)` / `ResumeGroups(uint32_t)` / `uint32_t GetPausedMask() const` | 常時の停止マスク。`PauseGroups` は OR、`ResumeGroups` は AND NOT | メインスレッド(Update の外) |
| `void SetHiddenMask(uint32_t)` / `GetHiddenMask() const` | 常時の描画停止マスク | メインスレッド(Update の外) |
| `void RequestFreezeGroups(uint32_t mask, float seconds)` | 指定のビットを持つエンティティを `seconds` 秒止める(ヒットストップ) | どのスレッドからでもよい(遅延コマンド。反映は次のフレームから) |
| `void RequestFreezeEntity(const EntityHandle&, float seconds)` | 1 体だけを `seconds` 秒止める | 同上 |
| `bool IsFrozen(EntityID) const` | 判定(§3) | 走査の中 |
| `bool IsFrozen(const EntityHandle&) const` | 同じ判定のハンドル版。世代も確かめる(破棄・再利用されたスロットを取り違えない。無効なハンドルは false)。アプリはこちらを使う | 走査の中・System |

- `GroupMask` は `using GroupMask = uint32_t;`(E-01)。
- **止まる条件**(走査 `ForeachActive<Cs...>` の 1 行ごと): `((個別のビット | Chunk の entityGroupBits | OR(Cs の GroupBits)) & 有効な停止マスク) != 0`、
  または `freezeRemaining > 0`。ビットが 0 のものは、停止マスクがどうであっても止まらない。
  `OR(Cs の GroupBits)` は走査に渡した型だけで決まる定数なので、**その System が走査する型が止められていれば、
  1 行も見ずに走査ごと飛ばせる**。`Chunk の entityGroupBits` が当たる Chunk も、まるごと飛ばせる(行ごとの判定は個別のビットだけ)。
- 時限版を重ねたとき(連続ヒット)は、残り時間を**足さず、長い方にする**(`max`)。同じマスクの二重登録も 1 つにまとめる。
- `RequestFreeze*` の `seconds` は 0 以下なら何もしない。止める対象が破棄されたら、時限も破棄する。

## 3. 時間と判定(ヒットストップ)

- 時限の減らし方は**実時間**(`aq::Engine::GetDeltaTime()`)。止まっている間も減る(止まったまま戻らない事故を避ける)。
- `EntityContext::Update` の先頭で、(1) 前フレームの `RequestFreeze*` を適用 → (2) 時限を `dt` ぶん減らし、切れたものを外す →
  (3) **有効な停止マスクをこのフレーム分だけ確定**(`persistentPausedMask | 時限のグループの OR`)してから `SystemManager::Update` を呼ぶ。
  System(ワーカースレッド)は確定済みの値を**読むだけ**で、フレームの途中で変わらない。
- `RequestFreeze*` は System からも呼ばれる(戦闘 System で命中したとき)ので、`commandMutex_` で守った遅延コマンドに積み、
  `FlushCommands` で適用する。反映は次のフレームの先頭 → 命中の 1 フレーム後から止まる(既存の遅延コマンドと同じ流儀)。
- 1 体の時限は `EntitySlot::freezeRemaining`(秒)に直接持つ。グループの時限は `EntityManager` が `{mask, remaining}` の小さな配列で持つ。

## 4. 走査への適用(オプトイン)

既存の `Foreach` は**変更しない**(全員を走査する。既存のコードの挙動は変わらない)。止めたい System と描画だけが新しい走査を使う。

| 新しい走査 | 飛ばす条件 | 使うところ |
|---|---|---|
| `ForeachActive<Cs...>(func)` | 型: `OR(Cs の GroupBits) & 停止マスク` なら走査ごと飛ばす。行: `IsFrozen(id)`(§2.3) | 止めたい System(エンジンの Animation・Particle の更新、ゲームの移動・AI・弾など) |
| `ForeachVisible<Cs...>(func)` | 型: `OR(Cs の GroupBits) & 描画停止マスク` なら走査ごと飛ばす。行: `(entityBits & 描画停止マスク) != 0` | `BodyComponentSystem.cpp` の描画用の収集(`BuildRenderFrame`)の `Foreach<…MeshComponent>`・Decal・Particle・Instanced |

- 実装は `EntityView` に `ForEachFiltered`(判定関数を取る)を足し、上の 2 つはその薄い版にする。判定は `EntityManager` の
  `const` メンバ(スロット表の読み取りだけ)なので、既存の `iterationMutex_` のリードロックの内側でそのまま呼べる。
- **描画を隠す**とは、`RenderItem` を作らない(影・G-Buffer・フォワードなど全パスから消える)こと。止める(`PauseGroups`)とは独立で、
  止めても描画は続く。

## 5. エンジンの System の扱い

| System | 対応 |
|---|---|
| `AnimationSystem`(`AnimationComponentSystem.cpp`) | `ForeachActive` にする(止まったエンティティはアニメが止まる。ヒットストップの見た目の核) |
| パーティクル(`ParticleComponentSystem.cpp` の発生・更新) | `ForeachActive` にする(要確認: 発生器の時間を進める箇所だけ。描画の収集は `ForeachVisible`) |
| `HierarcicalTransformSystem` | `Foreach` のまま(位置が変わっていないので結果は同じで、止める必要が無い) |
| `SpawnSystem`・`SceneHierarchySystem` | `Foreach` のまま |
| 描画の収集(`BodyComponentSystem.cpp`) | `ForeachVisible` |
| ゲームの System | アプリが選ぶ(`ForeachActive` か `Foreach`) |

### 5.1 System 自体の停止(`SystemBase::GetGroupBits`)

`SystemBase` に `virtual GroupMask GetGroupBits() const { return 0; }` を足す。`SystemManager::Update` は、各 System を submit する前に
`(system->GetGroupBits() & 有効な停止マスク) != 0` なら**その System を呼ばない**(`GetRunModes()` の判定と同じ場所。wave の順序は変えない)。

- 有効な停止マスクは §3 で確定した値(常時のマスク + 時限のグループ)。`SystemManager::Update(RunMode, GroupMask pausedMask)` で渡す
  (`EntityContext::Update` が確定値を渡す。引数の既定は 0 = 今までと同じ)。**時限(ヒットストップ)も System に効く**。
- 描画停止(`SetHiddenMask`)は System には効かない(System の停止と描画の停止は別。描画の収集は `ForeachVisible` が判定する)。
- 既定は 0 なので、override しない System は止まらない(既存の System は書き換え不要)。
- 使い分け: **System 全体が不要な間は `GetGroupBits`**(例: AI System ごと止める。走査すらしない)、**一部のエンティティだけ止めるなら
  エンティティのビットと `ForeachActive`**。同じビット(例: `AI`)を System とコンポーネントの両方に使うと、一つの `PauseGroups(AI)` で揃って止まる。
- 注意: 止めた System が書くはずだった結果(位置・状態)は更新されない。それを読む後続の System は前フレームの値を読む(依存順は保たれる)。
- 時限で System を止めると、止まっている間は `Update` が呼ばれないので、System 内部で持つタイマーなどは進まない(実時間で進めたいものは止める対象にしない)。

System 全体を「モード」で止める既存の `GetRunModes()` は変えない(エディタの Play / Edit の切り替え用。グループとは別の軸)。

## 6. フェーズ

| フェーズ | 内容 | 評価 |
|---|---|---|
| E1 コア | `EntitySlot` の 2 フィールド、`SetGroupBits`・マスク・`IsFrozen`、`ForeachActive` / `ForeachVisible`、時限と遅延コマンド、`SystemBase::GetGroupBits` と `SystemManager::Update` の停止判定、`EntityContext` の窓口 | 自動: `Tools/` に小さなテスト(止まる・時限が切れる・長い方を取る・ビット 0 は止まらない・破棄で時限が消える・スロット再利用で前のビットが残らない・ビットを当てた System の `Update` が呼ばれず、外すと再び呼ばれる・時限でも System が止まる) |
| E2 エンジンの System | Animation・Particle の更新を `ForeachActive`、描画の収集を `ForeachVisible` | 自動: 既存のサンプルの起動(`Sample`)で描画が今までどおり / 手動: 止めた箱のアニメと隠した箱の確認 |
| G ゲーム側(MagicDungeon リポジトリで別に設計) | `GameLogic` のグループ割り当て、魔法メニューを `PauseGroups` に置き換え(`gameplayPaused` の整理)、命中でヒットストップ | ゲーム側の設計書で扱う |

## 7. 互換と範囲外

- 既定は `groupBits = 0`・マスク 0 なので、何も足さなければ今までと同じ挙動。
- 範囲外(今回はやらない): エンティティのグループビットの Prefab / シーン保存、エディタでの表示と編集、`uint64_t` への拡張、
  物理(Bullet)の停止、サウンドの停止。
- スロットを再利用するとき(破棄 → 新規作成)は、`groupBits` と `freezeRemaining` を 0 に戻す。

## 8. 決めてほしいこと

| ID | 内容 | 仮決め |
|---|---|---|
| E-01 | ビット幅 | `uint32_t`(32 種類)。足りなければ後で `uint64_t` にできるよう、型は `using GroupMask = uint32_t;` にする |
| E-02 | 1 体だけ止める(`RequestFreezeEntity`)を入れるか | 入れる(攻撃した側と受けた側だけを止めるヒットストップに要る。グループ単位だけでは「その 2 体だけ」ができない) |
| E-03 | エンジンの System のうち自動で止まるもの | Animation とパーティクルの更新だけ。物理・サウンドは範囲外 |
| E-04 | 隠す(描画停止)の意味 | 全パスで描かない(影も出ない) |
| E-05 | コンポーネントのビットの意味 | 「そのコンポーネントを**走査する System**が止まる」(エンティティ全体は止まらない。同じエンティティを走査する別の System は動く) |
| E-06 | コンポーネントのビットをデータ(Prefab / リフレクション)でも持つか | 持たない(コード側の宣言だけ。実行時に変えられない)。実行時に変えたいものは `SetGroupBits` で表す |
| E-08 | ビットの一元管理 | アプリ側の `Types.h` に集める。エンジンは `GroupMask.h`(`GroupBit`・重複確認)と、デバッグ用の `GroupRegistry::SetName` を持つ |
| E-09 | System 自体の停止(§5.1) | 入れる。`SystemBase::GetGroupBits()`(既定 0)が停止マスクに当たれば `Update` を呼ばない。時限(ヒットストップ)も効く。描画停止マスクは System に効かない |
| E-07 | エンティティのビットの付け方 | コンポーネントの `EntityGroupBits` で**自動**(生成・Add/Remove に追従)。個別の `SetGroupBits` は足したいときだけ |

## 9. チェックポイント

- [ ] ビットの数値がアプリの `Types.h` 以外に書かれていない(コンポーネントの宣言も `PauseGroups` もその名前を使う)
- [ ] `Types.h` の `static_assert`(重複確認)が、わざとビットを重ねると失敗する
- [ ] 既存の `Foreach` の挙動が変わっていない(オプトインの走査だけが判定する)
- [ ] `GroupBits` / `EntityGroupBits` を書かないコンポーネントは 0 として扱われ、既存のコンポーネントを書き換えなくてよい
- [ ] 2 つの値が型情報へ写り、Prefab・実行時の型リストからの生成でも同じ値で Chunk の `entityGroupBits` が決まる
- [ ] `AddComponent` / `RemoveComponent` のあと、移った Chunk の `entityGroupBits` でそのまま判定される(エンティティごとの再設定が要らない)
- [ ] 型のビットで走査ごと飛ばす場合も、エンティティのビットで 1 行ずつ飛ばす場合も、止まる条件が同じ式になっている(§2.3)
- [ ] 判定が `iterationMutex_` のリードロックの内側で、スロット表の読み取りだけで済んでいる
- [ ] 停止マスクがフレームの先頭で確定し、System が動いている間に変わらない
- [ ] `RequestFreeze*` が System(ワーカースレッド)から安全に呼べる(`commandMutex_`)
- [ ] 破棄・スロット再利用で `groupBits` / `freezeRemaining` / 時限が残らない
- [ ] 時限が実時間で減る(止まったまま戻らない事故が無い)
- [ ] 描画の収集の `Foreach` がすべて `ForeachVisible` になっている(取りこぼしが無い)
- [ ] `GetGroupBits` を override しない System は、どんな停止マスクでも今までどおり動く
- [ ] ビットを当てた System は `Update` が呼ばれず、`ResumeGroups` で次のフレームから戻る。wave の順序と他の System は変わらない
- [ ] `SystemManager::Update` に渡す停止マスクが §3 の確定値と同じ(System 判定とエンティティ判定で食い違わない)

## 10. 実装の状況(2026-12-07)

| 項目 | 場所 |
|---|---|
| ビットの補助(`GroupMask` / `GroupBit` / `GroupMasksAreUnique` / `GroupRegistry`) | `aqEngine/ECS/GroupMask.h`(新規。`Engine.vcxproj` と filters に登録済み) |
| 宣言の読み取り | `TypeInfo`(`GroupBits` / `EntityGroupBits` を `requires` で読み、無ければ 0。`GetGroupBits()` / `GetEntityGroupBits()`) |
| Chunk の `entityGroupBits_` | `Chunk::Create` で 1 回求める |
| スロット(`groupBits` / `freezeRemaining`)・マスク・時限・`BeginFrame` | `Entity.h` の `EntitySlot`、`EntityManager.h/.cpp` |
| 走査 | `EntityView::ForEachActive` / `ForEachVisible`(共通は `ForEachFiltered`)と、`ECS.h` の同名の自由関数 |
| System の停止 | `SystemBase::GetGroupBits`、`SystemManager::Update(mode, pausedMask)` |
| 窓口 | `EntityContext`(`Update` が `BeginFrame` → `Update(mode, 確定した停止マスク)` → `FlushCommands`。`UpdateWithDeltaTime(dt)` は検査用。`Engine` が無いときは時間を進めない)、`Entity::GetGroupBits` / `SetGroupBits` / `RequestFreeze` |
| エンジンの System | `AnimationSystem` と `ParticleSystem::Update` を `ForeachActive`、`BuildRenderFrame` の収集 8 か所を `ForeachVisible`。`RenderSystem::Update`(メッシュの位置の反映)・Transform・Spawn は `Foreach` のまま |
| 検査 | `Tools/ECSGroupTest`(CMake。T1〜T10) |

- 確かめたこと: `Chunk.cpp` と `EntityManager.cpp` を Mac(clang)で単独にコンパイルし、エンティティ・型・個別のビット、隠す、1 体とグループの時限(長い方・切れる)、
  破棄とスロット再利用、Add / Remove への追従を実行して通した。`System.h` の変更は構文チェックだけ。
- 確かめたこと(Windows、2026-12-08): MSVC(VS 2026)でエンジンをビルドし(ゲーム側の sln と CMake)、`ECSGroupTest` の T1〜T10 が Debug で通った。
  最初の実行では 2 つの誤りで落ちていたので直した: `ThreadPool::Initialize` を呼ばずに System を更新していた(`SystemManager::Update` はスレッドプールで動く)、
  T4 の最後で停止マスクを 0 に戻したあとフレームを進めずに T5 で数えていた(停止マスクは次の `BeginFrame` で確定する)。
- **確かめていないこと(Windows 機の宿題)**: `Sample` の起動で描画が今までどおりであること、止めた箱のアニメと隠した箱の目視。`ECSGroupTest` の Release(Bullet の Release 版 `.lib` が無く未ビルド)。
- 判定の補足: 時限は `RequestFreeze*` の次の `FlushCommands` でスロット / 配列へ入り、次の `BeginFrame` から効く(命中の 1 フレーム後)。
  `BeginFrame` の減らし方が `dt` なので、反映したフレームの `dt` ぶんは先に引かれる。
