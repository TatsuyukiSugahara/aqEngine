# ReflectionTest — リフレクションの検査ツール

コンポーネントの `Reflect` と、`ComponentMeta` の型消去関数(`serializePtr` / `deserializePtr`)、
編集イベント Visitor(`ImGuiEditEventVisitor`)とフィールド属性(`FieldAttr`)を、
画面もデバイスも作らずに検査するコマンドラインツール
(→ [設計書/エディタ全体設計.md](../../設計書/エディタ全体設計.md) 6.4 節「5. 検査ツール」、E6a / E6b)。
E4a で、編集ノード(`PrefabEditNode`)の JSON 往復(T6)と数値の書き出し(T7)の試験を足した
(同 7.8 節「9. 検査ツールの追加」)。E4b で、T6 に `LevelEditModel` 経由の Level 全体の往復を追加し、
`Engine`/`EntityContext` を画面無しで動かして Level の生成・取り消しを検査する T8 を足した
(同 7.8 節「9.」の T8 行と、節末尾の「T8 の実行環境」)。
E5a で、System のモード宣言(`RunMode` / `RunModeMask`)を検査する T9 を足した
(同 8.5 節「1.」)。
E7a で、`LevelEditModel` のノードの構造操作(挿入・取り外し・移動・名前・相対参照の判定)を検査する T10 を足した
(同 7.9 節「10.」)。
E7b で、`LevelEditModel` のコンポーネントの値・追加・削除と参照ノードの解決(基準の付け替え)を検査する T11 を足した
(同 7.9 節「8.」「10.」)。
E9a で、コンテンツブラウザのアセットの一覧(`AssetCatalog`)を検査する T15 を足した(同 7.10 節)。
E11a で、シーンビューの数学(`IntersectRayAABB`、`Camera` の `ScreenPointToRay` / `WorldToClip`)を検査する T16 (a) を足した(設計書/エディタ/E11_シーンビュー.md)。
E11b で、プレビューのノードとエンティティの対応表(`LevelEditModel::FindPreviewEntities` / `FindEditIdOfEntity`)を検査する T16 (b) を足した(同)。
E11c で、ギズモ(Editor の `GizmoMath` の往復、`CompositeCommand`、Transform の無い実体ノードへの `AddComponentCommand("Transform", JSON)`)を検査する T16 (c) を足した(同)。
E12a で、Prefab 参照ノードの根のコンポーネントの override の編集(Editor の `OverrideEdit`・`SetOverridesCommand`、`LevelEditModel::GetReferenceOverrides` / `SetReferenceOverrides` / `ResolveReferenceBase`)を検査する T17 (a) を足した(設計書/エディタ/E12_override編集.md)。
E12b で、Prefab 参照ノードの子の override の編集(`OverrideEdit` の仮想の子の道筋・子の値・子のコンポーネント・子の追加と削除と復元、`LevelEditModel::ResolveReferenceTree`)を検査する T17 (b) を足した(同)。
E12c で、Prefab への適用(Editor の `PrefabApply`、`JsonSerializer::WriteFileAtomic`)を検査する T17 (c) を足した(同)。`LevelEditModel::SaveFile` も `WriteFileAtomic` を使う(T6・T7・T11・T12 の保存の往復で確かめる)。
E13a で、アセット GUID の仕組み(`IsAssetGuid`、`AssetManifest`、`ResourceManager` のキーと `JoinPath` の GUID の解決、Editor の `AssetDatabase`)を検査する T18 (a) を足した(設計書/エディタ/E13_アセットGUID.md)。
E13b で、`remapAssetRefsPtr` と Editor の `AssetMigration`(参照の GUID への移行・逆変換での同値性・先頭のコメントと改行・BOM 付き)を検査する T18 (b) を足した(同)。
E13c で、Editor の `AssetFileOps`(コンテンツブラウザのフォルダ作成・名前の変更・移動・削除と `.meta`、断る条件、参照の走査、実行時のキャッシュを消す処理)を検査する T18 (c) を足した(同)。
W1 で、UI の波ゲージの JSON(`UIWaveGaugeJson` の `ReadWaveGaugeFields` / `WriteWaveGaugeFields`)と `KeyBoardType::Tab` の値を検査する T19 を足した(設計書/UI波ゲージ設計.md §6)。

E6a でエンジンを変える前に現状の出力(T3)を控え、E6b の変更の前後で既存アセットの保存結果が
変わらないことを機械的に比べるために使う。

---

## 1. 使い方

```
ReflectionTest --selftest [--assets <Game/Assets のパス>] [--dump <出力ファイル>]
```

| オプション | 意味 |
|---|---|
| `--selftest` | 試験を行う(必須) |
| `--assets <path>` | T3 で走査するディレクトリ。無ければ T3 は行わない |
| `--dump <path>` | T3 の結果を書くファイル。無ければ件数だけ出す |

Mac の例(リポジトリのルートで。`Game/Assets` はゲームのリポジトリでは `<game>/Game/Assets`):

```
cmake --build build/macos-ninja-metal --config Debug --target ReflectionTest
build/macos-ninja-metal/bin/Debug/ReflectionTest --selftest --assets Game/Assets --dump t3.txt
```

- 1 試験 1 行で `[PASS]` / `[FAIL]` / `[XFAIL]` / `[XPASS]` を出す。失敗した行には違うキーを続けて出す。
- `[XFAIL]` は既知の失敗(下の「既知の課題」)。終了コードには数えない。
- `[FAIL]` か `[XPASS]` が 1 つでもあれば終了コード 1、無ければ 0。
  `[XPASS]` は既知の失敗の印が付いた試験が通ったことを表す。直ったのに印を外し忘れないため失敗扱いにする。
- 試験の対象外の型(`serializePtr` / `deserializePtr` が無い型)は、印を付けずに名前だけを出す。
- T4 / T5 は ImGui の Visitor(`AQ_DEBUG_IMGUI`)が要るので Debug 構成だけで行う。Release では行わない旨の 1 行だけを出す。
- T4 は、実際に出た編集イベントの列を `f<フレーム> <段階> <キー> <値>` で試験の行の前に出す(合否の確かめと記録を兼ねる)。
- 最後に `[selftest] PASS n / FAIL n / XFAIL n / XPASS n` を出す。

---

## 2. 試験

コンポーネントは `ComponentRegistry::RegisterCoreComponents()` と
`level::RegisterLevelComponents()` で登録し(`Application::Initialize` と同じ)、
実体は `AlignedStorage(TypeInfo)` で既定値のまま作る。

| 試験 | 内容 |
|---|---|
| T1 往復 | `serializePtr` を持つ全型で、既定値 → `serializePtr` → 新しい実体へ `deserializePtr` → `serializePtr` が一致する |
| T2 疎な JSON | 全型で、`{}` を `deserializePtr` しても書き出しが変わらない。数値・真偽値・数値の配列の各キーについて、そのキーだけの JSON(数値は +1、真偽値は反転、配列は先頭の要素に +1)を `deserializePtr` すると、書き出しでそのキーだけが変わり、値が一致する。パス(文字列)のキーは変えない(リソースを読ませないため)。Animation はクリップを 1 つ持たせた実体(`{"clips":[{"name":"a","path":"x.fbx"}]}` を `deserializePtr` して作る)でも `{}` と `playSpeed` だけの JSON を試す |
| T3 既存アセット | `--assets` 以下の全 `*.prefab.json` と `*.level.json` を開き、JSON 中の `components` オブジェクトを再帰で探す。各コンポーネントを既定値の実体へ `deserializePtr` してから `serializePtr` し、結果を `--dump` へ書く。最後にファイル数・コンポーネント数を出す。JSON として読めないファイルがあれば `[FAIL]` |
| T4 編集イベント | 画面を持たない ImGui のコンテキストに入力を合成し、試験用の型(float、片側だけ範囲付きの float、bool、Vector3、Quaternion、パス、文字列、readOnly、hidden)を `ImGuiEditEventVisitor` で描く。(1) float のドラッグで Begin(変更前)→ Update 1 回以上 → Commit(変更後)。(2) 押して動かさずに離すと Begin → Cancel。(3) チェックボックスで Begin → Update → Commit、値が反転する。(4) Vector3 の 1 成分のドラッグで Begin → Update → Commit が 1 組。(5) パスと文字列は、値を変えて Enter で Begin と Commit が同じフレームに 1 組、同じ値の Enter では何も出ない(`FieldPath` の戻り値も「確定し、かつ値が変わった」ときだけ true)。(6) readOnly と hidden はイベントを出さず、hidden は `itemRects` に出ない。(7) Vector3 を描く直前に `ImGuiContext::AnyIdHasBeenEditedThisFrame` を立てても Update が出る。(8) ドラッグ・Ctrl+クリックの直接入力の途中で描くのを 2 フレームやめて再び描いても、古い操作の Commit / Cancel が出ず、出るなら同じフレームの Begin と Commit の 1 組。(1)〜(7) では Begin の後に Commit か Cancel が必ず 1 つ来る。ほかに、DragFloat3 で部品を Tab で移ったときの列を記録だけする(合否に使わない) |
| T5 属性 | `ImGuiFieldVisitor` と `ImGuiEditEventVisitor` の両方で、下限付き(`Min(0.5f)`)の float を下限の外へドラッグしても、Ctrl+クリックで `-5` を入力しても 0.5 に収まる。範囲の無い float は同じ操作で制限されない |
| T6 編集ノードの往復(E4a はノード単位、E4b は Level 全体) | `TestData/` と `--assets` 以下の全 `*.level.json` の `entities` の各ノードと、全 `*.prefab.json` のルートを `PrefabNodeFromJson` → `PrefabNodeToJson` し、設計書 11.4 節の規則で元と比べる(参照ノードは `prefab` と `overrides` の生 JSON を構造で比べ、キーの有無も一致・数値は double で完全一致。実体ノードはコンポーネントを既定値で構築して比べ、子の順序と数も比べる。ノード名は実行時の名前 = 参照ノードは `overrides.name` 優先)。さらに `TestData/T6_Overrides.level.json` の参照ノード `RefFull` をプログラムで編集して書き出す: (a) override に無かったフィールド(Transform の `scale`)を変える → そのキーだけが増える、(b) 変えて元に戻す → 元と同じ、(c) override コンポーネント(Spawner)を外す → `components` から消える / 外して同じ型を足し直す → 全フィールドが `components` に入る、(d) `addedComponents` の AudioSource を変える → `addedComponents` 側が全フィールドで変わる、(e) Name を変える → 外側の `name` と `overrides.name` の両方が変わる、(f) `addedComponents` の AudioSource を外す → 書いて読み直しても復活しない、(g) 外して足し直して値を変える → 読み直すと新しい値で、`addedComponents` に古い値が残らない。**E4b で追加**: `TestData/T6_Overrides.level.json`(2 段のインライン subLevel、Inner1 の中に Inner2 を持つ)を `LevelEditModel::FromJson` → `ToJson` し、(1) 1 回目と、それを読み直してもう一度書き出した 2 回目が一致する(安定している)、(2) 入れ子の subLevel(Inner2)が捨てられずに残ることを確かめる。Debug 構成のみ(編集ノードが `AQ_DEBUG_IMGUI` のときだけある) |
| T7 数値 | `Stringify` の表記と、読み直した値を確かめる(下の表)。Debug 構成では、`TestData/T7_Numbers.level.json` を編集ノードへ読み込んで書き出したファイルを一時ディレクトリへ書いて読み直し、7 桁以上の小数を持つ通常のフィールドは float として、override の値は double として一致することも確かめる |
| T8 生成と取り消し(E4b) | 画面無しで `Engine::Create()` + `ecs::EntityContext::Initialize()` を使い(ウィンドウ・デバイス・ThreadPool・AppHost・MemoryManager は作らない)、Transform だけの試験用 Level で: (a) `Load` 直後は `IsSpawned` が false、`FlushPendingCommands` 後は true。(b) `Load` → `Unload` → Flush でエンティティが 0(同期ロードの不具合の修正確認)。(c) `LoadAsync` 中に根を `Unload` すると `IsCancelled`/`IsDone` が true になり、所属の無いエンティティが残らない。(d) `LoadAsync` 中に子だけを `Unload` すると、子は作られず親は最後まで作られる。(e) `Register` → `Unregister` → `IsRegistered` が false。(f) `RequestPreview` を 10 フレーム連続で呼んでも、エンティティ数が毎フレーム同じで、プレビューの登録が 1 つだけ(Debug 構成のみ)。Debug 構成のみ(`LevelEditModel` が `AQ_DEBUG_IMGUI` のときだけあるため (f) は Debug 限定。(a)〜(e) は Release でも動く) |
| T9 実行モード(E5a) | T8 と同じく画面無しで `Engine::Create()` + `ThreadPool::Initialize` + `ecs::EntityContext::Initialize()` を使い(T8 の後始末の後に作り直す。System は `FinalizeRegistration` の後に足せないため)、試験用の System 4 種(`GetRunModes` を上書きしない・`Play`・`All`・`Edit \| Play` の宣言)を登録して、`EntityContext::Update(RunMode::Edit / Play / Pause)` を 1 回ずつ呼ぶ。各モードで: (1) System ごとの `Update` の回数が宣言どおり(`Edit`: All と Edit\|Play の 1 回ずつ、`Play`: 4 種とも 1 回、`Pause`: All だけ)。(2) `RequestCreateEntity` で積んだ生成が、`Update` の前は反映されず、`Update` の後(= Flush の後)に 1 つ増える(Flush はモードに関係なく行う)。Release でも動く |
| T10 構造操作(E7a) | 画面も `Engine` も作らず、コード内の試験用 Level(トップレベル 3 つ(実体 2・参照ノード 1)、子と孫、インラインの subLevel 1 つ、ファイル参照の subLevel 1 つ)を `LevelEditModel` へ読み込んで試す。(a) `InsertNode`(トップ・子・subLevel のルート・範囲外の index)で ID が振られ `ToJson` の位置に出る。採番済みの ID は変えず、参照ノードの下・ファイル参照の subLevel・存在しない親への挿入は 0 を返してモデルを変えない。(b) `DetachNode` で外したサブツリーは子孫の `editId` を保ち、`FindParent` で得た元の置き場所へ戻すと `ToJson` が元と一致し、同じ ID で `FindNode` できる。(c) `MoveNode` でトップ ↔ 子 ↔ subLevel のルートへ子孫ごと移る(同じ列の中で後ろへ動かすときは取り外した後の添字)。(d) 自分・子孫・参照ノード・ファイル参照の subLevel への移動は false でモデルが変わらない。(e) `SetNodeName`。(e') `HasRelativeReferences` は、相対の `prefab` / subLevel の `path`(トップレベル・子孫・インライン subLevel・入れ子を含む)があるときだけ true で、絶対パス(`/` 始まり・`X:`)だけなら false。(f) 操作の後に `ToJson` → `FromJson` → `ToJson` が一致する。Debug 構成のみ(`LevelEditModel` が `AQ_DEBUG_IMGUI` のときだけあるため) |
| T11 値の操作(E7b) | `TestData/T6_Overrides.level.json`(参照ノード `RefFull` / `RefPlain`、基準ディレクトリは TestData)と `T6_Base.prefab.json` を `LevelEditModel` へ読み込んで試す。(a) 実体ノードの `SetComponentField`(float・Vector3・パス)で、そのキーだけが変わり、ほかのノードは変わらない。(b) 参照ノードで override の無いコンポーネント(`RefPlain` の Spawner)のキーを変えると、`overrides.components.<型>` にそのキーだけが増える。(c) override のあるコンポーネント(`RefFull` の Transform)では、そのキーだけが足され、既存の override は一字一句変わらない。(c') 基準の付け替え: Prefab で 3 のキー(`maxCount`)を既定値と同じ `-1` にするとそのキーが `-1` で書かれ、`3 → 5 → 3` は何も増えない。override の疎な JSON にあるキー(`interval`)を持つコンポーネントで別のキーを変えても既存のキーは変わらない。(d) 変えて元に戻すと(実体ノードも参照ノードも)Level 全体の `ToJson` が元と一致する。(e) `ResolveReferenceComponents` が Prefab 側の値・override の値・追加・除去・編集中の値を反映する。参照ノードでない・直接の参照先が無いと false(error に理由)、コンポーネントを持たない Prefab は true で空。(f) `AddComponent` / `RemoveComponent`(既に持つ・未登録・Transform・持たない型・参照ノードは false で、外す前の値が `outJson` に入る)。(g) 値を変えた Level(参照ノードは TestData の Prefab を絶対パスで指す)を一時ファイルへ `SaveFile` し、変えたキーだけが書かれていることを確かめてから、`LevelSerializer::Load` → `LevelRegistry::Register` → `LevelManager::Load` → Flush で、変えた値(Transform の位置・Spawner の `maxCount`)が実体のコンポーネント(`serialize`)に出る。(g) だけは T8 と同じ `Engine::Create()` + `ecs::EntityContext::Initialize()` の環境で行い、一時ファイルは終わりに消す。(h) 失敗する `SetComponentField`(未登録の型・持たない型・参照先から除かれた型・参照先に無い型・無い ID・参照先が無い参照ノード)は false で、モデルを変えない。Debug 構成のみ |
| T15 アセットの一覧(E9a) | Editor の `AssetCatalog.cpp` を直接コンパイルして試す。(a) `ClassifyAsset` の 15 例(大文字の `.DDS`・`.Prefab.JSON`、`.json` だけ、拡張子なし、フォルダ名に拡張子を含むパスなど)、`GetKindTag`、`TestData/T15_Assets/` を根にした `AssetCatalog` の木の形・フォルダとファイルの並び(大文字小文字を無視)・種類・`.` で始まるものが出ないこと・`FindFolder`・読み直し・根が無い / ファイルのとき。全構成。**E9b で追加(b)**: Editor の `PrefabAuthoring.cpp` と `NodeCommands.cpp` も直接コンパイルして試す(Debug のみ)。`SanitizeFileName`(禁止文字・制御文字・前後の空白・空)、`FindFreePrefabPath`(一時フォルダに既存ファイルを置いて `_1` `_2`)、`ReferenceNameFromPath`、`MakeReferencePath`(`baseDir` 空 / 同じフォルダ / 兄弟フォルダ `../Prefabs/X.prefab.json` / 絶対パス)、`RebaseReference`(相対・絶対)。`TestData/T15_Prefab.level.json` を読み、`Group` から `CreatePrefabFromNode` で一時フォルダの下の `sub/` へ Prefab を書く: 書いた JSON の `prefab`(`overrides.children` の中も)が `sub/` からの相対に書き換わっていること、`PrefabSerializer::Load(書いたファイル)` と元の `Group` の JSON を Level の基準ディレクトリで解決した `PrefabData` がルートから全子孫まで同じこと(参照先が欠けていないことを `Spawner` と子の有無でも確かめる)、参照ノードそのもの・無い ID は false でファイルを作らないこと、既存のファイルは上書きしないこと。`ReplaceWithReferenceCommand` の実行・取り消し・やり直しで `ToJson` と ID(子孫・参照ノード)が戻ること、参照ノードへの適用は false でモデルが変わらないこと、`CreateReferenceNodeCommand` の実行・取り消し・やり直しと、参照ノードの下・無い親への作成が false であること。一時フォルダは試験の終わりに消す(macOS の一時フォルダは `/var` が `/private/var` へのリンクなので、字句だけで作る `../` の列がずれないよう `canonical` にしてから使う) |
| T16 シーンビュー(E11a・E11b・E11c) | (a)(E11a)は画面も `Engine` も作らず、 `Math/Bounds.h` の `IntersectRayAABB`(正面・斜め・横へ外れ・始点が箱の中で距離 0・軸に平行で範囲の中 / 外・後ろ向き・箱の後ろ・上から・空の箱、外れたとき距離を変えないこと)と、`Camera` の `ScreenPointToRay` / `WorldToClip` の往復(画面の中央・四隅など 7 点で、レイの上の点を `WorldToClip` へ写して w で割ると元の正規化座標へ戻る。許容 1e-4。向きの正規化、中央のレイが前方向で始点が近平面上であること、手前の点の z が負であること)。全構成。(b)(E11b)は T8 と同じ `Engine::Create()` + `ecs::EntityContext::Initialize()` の環境(System は登録しない)で、`TestData/T6_Overrides.level.json` を `LevelEditModel::LoadFile` で読み、`RequestPreview` → `ProcessPreviewRequest` → `FlushPendingCommands` でプレビューを作ってから: Flush 前は表が空で、Flush 後は `IsSpawned`。対象(トップレベルと 1 段目のインライン subLevel)の実体ノード 3 つ(`Inline`・`InlineChild`・`Inner1Node`)にエンティティが 1 つずつある。参照ノード 2 つ(`RefFullRenamed`・`RefPlain`)は、列の先頭が親の無い根で、根から ECS の親子をたどった部分木(どちらも 3 つ)のすべてがその参照ノードの editId に引け、数が列と一致する。列のエンティティがすべて `FindEditIdOfEntity` で逆に引け、無効なハンドルは 0。`FindPreviewChildEntity`(E12b の仮想の子のドラッグ中の反映。2026-12-02 追加)は、`RefFullRenamed` の空の道筋が根、`ChildA`・`ChildNew` が根の子で editId に引け、消した `ChildB`・無い名前・実体ノード・ID 0 は無効、`ReleasePreview` の後は引けない。2 段目の subLevel のノード(`Inner2Node`)は表に無い(エンティティは作られ、全体で 10)。`ReleasePreview` で表が空になり(引けていた 9 つも 0)、その後に同じ内容を同期の `Load` で生成しても表に入らない(観測が外れている)。Debug 構成のみ。(c)(E11c)は Editor の `GizmoMath.h` と `Commands/CompositeCommand.cpp` を直接コンパイルして試す: `GizmoMath` のワールド ↔ ローカルの往復(親なし・一様の拡縮の親・非一様の拡縮の親 2 つ。どれも回転と平行移動あり。`ComposeWorld` → `WorldToLocal` と、`ComposeMatrix` → `DecomposeMatrix` → `WorldToLocal` の両方で元に戻る。許容 1e-4、回転は符号をそろえて比べる)、(b) と同じ環境で親子のエンティティを作り `HierarcicalTransformSystem::Update` を 1 回直接呼んで、子のワールドが `ComposeWorld` と一致すること。`CompositeCommand` の実行・取り消し・やり直しで `ToJson` が戻ること、2 つ目の子(存在しないノードを指す `SetFieldCommand`)が失敗すると false で `ToJson` が実行前と同じこと、取り消しの途中の子が失敗すると false で取り消し前と同じこと。Transform の無い実体ノードへの `AddComponentCommand("Transform", JSON)` の実行・取り消し・やり直し(取り消しで Transform が外れ `ToJson` が実行前と同じ、足した値が JSON のとおり)と、インスペクターと同じ `RemoveComponent`(`ignoreAddable = false`)・`RemoveComponentCommand` では Transform を外せないこと。Debug 構成のみ |
| T17 override の編集(E12a・E12b・E12c) | Editor の `OverrideEdit.cpp` と `Commands/OverrideCommands.cpp` を直接コンパイルして試す(画面も `Engine` も作らない)。(a)(E12a)`OverrideEdit` の変換: 印の判定(`components` のキーだけ・`addedComponents` の型はすべてのキー・見出しの `(overridden)` / `(added)` / 印なし・キーと `removedComponents` の一覧)、`SetField`(`components` へ足す・`addedComponents` の型はそこへ書く・2 つのキーを 1 回で・消された型と空の `fields` は false)、フィールドの Revert(1 つずつ消え、最後のキーで型ごと、最後の型で `components` ごと消える。無いキーと `addedComponents` の型は false)、コンポーネントの Revert(`components` と `addedComponents` の両方から消える)、Revert All(`name`・`children`・`removedChildren` は残る。2 回目は false)、Add(`components` に全フィールド、`addedComponents` の同じ型は消える、`removedComponents` の型は false)、Remove(基準にある型は `removedComponents` に足して `components` / `addedComponents` から消す・足した型は消すだけ)、Restore(空になったらキーごと消える)。`GetReferenceOverrides` → `SetReferenceOverrides` で `ToJson` が変わらない(`T6_Overrides.level.json`・`T17_Overrides.level.json` のすべての参照ノードと、`T6_Nested.prefab.json` の根を Level のエンティティとして読んだときの入れ子の参照ノード `NestedRef`)。`overrides.name` が違う JSON を Set しても名前・ID・参照先が変わらない。参照ノードでない・無い ID・オブジェクトでない override の Get / Set は false でモデルが変わらない。`ResolveReferenceBase` が `RefFull` の override を当てない値(Prefab の Spawner・AudioListener・子 `ChildA` / `ChildB`)を返し、参照ノードでなければ false。`SetOverridesCommand` の実行・取り消し・やり直し(override に無いキー・あるキー・Revert・Remove・Restore)と、変換が false・参照ノードでないときは false でモデルが変わらないこと。混ぜた操作の Undo(`RefPlain` で `Spawner.interval` を変える → Revert → Revert を Undo → 変更を Undo で `ToJson` が最初と同じ)、同じフレームに積んだ 2 つ(別の型のフィールドの変更と Remove Component)が両方残り、逆順の取り消しで元に戻ること。各操作の後の `ResolveReferenceComponents`(`addedComponents` の AudioSource の変更が `addedComponents` に書かれて解決結果に出る、Revert で基準の値、Remove で型が消える、Restore で戻る、Add で足した型が出てその Revert で消える、Revert All で基準のコンポーネントと同じ)。登録済みの型の Reflect の永続キーに入れ子のオブジェクトが無いこと。`drawEditPtr` の矩形の出力(T4 / T5 と同じ画面無しの ImGui で Transform の `drawEditPtr` を呼び、`outRects` を渡すと前からある要素の後ろに永続キーごとに 1 つずつ空でない矩形が足され、`nullptr` でも描けてイベントの列が同じ)。(b)(E12b)`TestData/T17_Children.level.json` の参照ノード `TreeRef`(`T17_Tree.prefab.json`)と `T6_Overrides.level.json` の `RefFull` / `RefPlain` で、`SetOverridesCommand` で変換を当てた後の `LevelEditModel::ResolveReferenceTree`(`PrefabSerializer` で解決した木)の名前の並びと値を確かめる: 子の道筋の解決(根・基準の子 `Arm`・基準の孫 `Hand`・同名の兄弟 `Twin`・override で足した子 `AddedInline` とその子・`overrides.name` を持つ足した参照の子 `AddedRefRenamed` とその子・自分の `overrides` を持つ足した子 `AddedOwn`・無い子。`found` / `isAdded` / `readOnly` / `canDelete` / `canAddChild`)、項目と基準の対応、同名の兄弟の検出、`RefFull`(`ChildA` の patch・`ChildNew` の追加・`ChildB` の削除と Removed children)。子の値(基準の子に書いて戻すと元の JSON、孫の Revert で空の項目が親の項目まで消える、項目の無い子は `{ name }` で作る、足した子と足した子の子は項目の `components` を直接書く、足した参照の子孫は false でモデルが変わらない)。子のコンポーネント(基準の子への Add / 基準にある型の Remove(`removedComponents`)/ Restore / 足した型の Remove で元に戻る、足した子は項目の `components` に足して消し、Restore は false)。子を足す(空き名が基準・`removedChildren`・足した項目と重ならない、参照ノードの子に `Node`・`Node_1`、基準の子と足した子の下、足した参照の子の下は false)。子を消す・戻す(基準の子は `removedChildren` に足して patch の項目を消す、戻すと基準の値、足した子・足した子の子・`overrides.name` を持つ足した参照の子は項目を消す、基準の孫は親の項目の `removedChildren`、足した参照の子の子孫と空の道筋は false、`RefFull` で `ChildNew` を消し `ChildB` を戻し `ChildA` を消す)。子の操作の `SetOverridesCommand` の実行・取り消し・やり直し。(c)(E12c)Editor の `PrefabApply.cpp` も直接コンパイルし、一時フォルダ(`ReflectionTest_T17_Apply`。終わりに消す)に試験用の Prefab と Level をコードから書いて試す: `WriteFileAtomic`(先頭のコメントと JSON・上書き・一時ファイルが残らない・無いフォルダの中は false でファイルを残さない)、`ApplyOverridesToRoot`(`components` の Merge・`addedComponents` の型ごとの置き換え・`removedComponents` の除去(同じ型の `components` / `addedComponents` も当てない)・根がオブジェクトでなければ false)、`StripRootComponentOverrides`(名前と子の override は残る)、`CheckTarget`(根が実体なら適用できて実際のパスが Prefab のファイル、根の `overrides` が空でも適用できる、根が参照・根に `overrides` がある Prefab・実体ノードは理由つきで拒む)、`Apply`(実際のパスに書き一時ファイルが残らない、根の `components` が期待どおり、先頭のコメント・登録されていない型・名前・子が残る、参照ノードの override が子だけになる、解決結果(根のコンポーネントと子)が適用の前と同じ、拒む Prefab はファイルもモデルも変えない)、適用の後に `EditorContext` が呼ぶ `CommandHistory::Clear` の後で履歴が空で dirty(`EditorContext` は試験で作れないので、その中の手順は試さない)。Debug 構成のみ |
| T18 アセット GUID(E13a・E13b・E13c) | (a)(E13a)一時フォルダ(`ReflectionTest_T18`。終わりに消す)に試験用のマニフェストとファイルをコードから書いて試す。表に無い GUID の解決はコンテンツ基点を引くので、T8 と同じく `Engine::Create()` だけする。`IsAssetGuid` / `IsAssetGuidReference`(小文字の 16 進 32 文字だけが GUID。31 / 33 文字・大文字・16 進でない文字・パス・`.` を含む 32 文字・空は偽、`"<guid>#Idle"` は参照としてだけ真、GUID の後が `#` でなければ偽)。`AssetManifest`: `LoadFromFile` で GUID・`"<guid>#Idle"`(→ `"<パス>#Idle"`)・パス(そのまま)・表に無い GUID(そのまま。2 回呼んでも同じ)を解決し、GUID でないキー・文字列でない値は読み飛ばす。別のファイルの `LoadFromFile` で表が差し替わり(前の項目は残らない)、読めないファイルは false で空の表、`Reload` で既定のマニフェスト(`Assets/AssetManifest.json`)に戻る。`ResourceManager`: ここだけ `ResourceManager` と `ThreadPool` を作り、画面無しで読める `ParticleSystemData`(`.particle` は JSON)を GUID とパスで `Load` して同じ実体になる、GUID で `Unload` するとパスのエントリが外れる、GUID で読み込みが完了する(完了は `ResourceManager::Finalize` が待つ)。`JoinPath`: GUID で参照する Prefab(その子も GUID で別のフォルダの Prefab を参照する)とサブ Level を持つ Level を、関係の無い基準フォルダで `LevelSerializer::FromJson` すると、パスで参照した Level と同じ `PrefabNodeData` とサブ Level のパスになる。`PrefabSerializer::FromJson` も同じ。表に無い GUID は基準フォルダと結合しない(基準フォルダに GUID の名前のファイルを置いても読まない)。`AssetDatabase`(Editor の `AssetDatabase.cpp` を直接コンパイルする): 根のフォルダ名が `Assets` でなくても、`.meta` が対象のファイルにだけ作られ(`.` で始まる名前とマニフェストは対象外)、`.meta` は `{ "guid", "version": 1 }`、`FindGuid` / `FindPath`、マニフェストのパスは `Assets/` から始まる。書いたマニフェストを `LoadFromFile` して解決できる。2 回目の `Refresh` と別の実体の `Refresh` で GUID が変わらず、マニフェストを書き直さない(`manifestWritten` が false)。孤立した `.meta` は `orphanMetas` に数えて消さない。`.meta` を写した重複は、パスの辞書順で後のほう(`c.txt`)が振り直される。`Register` で `.meta` とマニフェストの項目ができ、2 回目は同じ GUID。`GenerateGuid`。(b)(E13b)`remapAssetRefsPtr`: 登録済みの全型(LevelStream を含む。専用のシリアライズの Animation だけは持たない)で、文字列のキーに試験用のパスを入れた実体に印を付ける書き換え関数を当て、変わったキーが「印 + 前の値」でほかのキーが変わらない・書き換え関数の呼ばれた回数と変わったキーの数が同じ・種類が None で呼ばれない・変わったキーが設計書の 10 型 18 フィールドと一致する。`AssetMigration`(Editor の `AssetMigration.cpp` を直接コンパイルする): 一時フォルダ(`MigrateRoot`)にコードで Level / Prefab とアセットを書き、`AssetDatabase` で GUID を作ってから `MigrateFolder` する。`Main.level.json`(CRLF・先頭のコメント)の SkeletalMesh の `model`・Animation のクリップ 2 つ(`#Idle` 付きと `.tka`)・参照ノード・override のコンポーネント・足した子・サブ Level・インラインのサブ Level の参照ノードの 8 つが GUID になり、壊れたテクスチャと壊れた Prefab の参照の 2 つが残って報告される。既定値のキーは増えず(override の部分的な JSON のまま)、登録されていない型と Transform はそのまま。`Box.prefab.json`(LF・先頭のコメント)はコンポーネントと子の参照の 2 つ。直すものが無いファイルは書かない。BOM 付きは移行せずバイト列が変わらない。先頭のコメントと改行(CRLF / LF)が残る。同値性: 移行後の JSON を同じ `RemapReferences` の逆向きの置き換え(GUID → パス。参照ノードとサブ Level は基準からの相対)で戻すと元の JSON と一致し、`LevelSerializer::FromJson` / `PrefabSerializer::FromJson` の結果が移行前と同じ(ディスクの Prefab も移行済みなので、試験の表を絶対パスにして実行時のマニフェストにし、コンポーネントの値は GUID をパスに直して比べる)。2 回目の移行は何も書かない。Debug 構成では `PrefabAuthoring::MakeReference`(GUID があれば GUID、無ければ相対パス)と `RebaseReference` が GUID を付け替えないこと。(c)(E13c)Editor の `AssetFileOps.cpp` を直接コンパイルし、同じ一時フォルダの下で試す。`OpsRoot`: フォルダ作成(`New Folder`・`New Folder 1`、根の外は断る)。ファイルの名前の変更で本体と `.meta` が動き GUID が変わらず、古いパスについてキャッシュを消す関数が呼ばれ、`AssetDatabase::Refresh` の後のマニフェストで GUID が新しいパスに解決される。拡張子の変更・区切り文字・`.` で始まる名前・`.meta` の名前は断る。同名の本体・同名の `.meta` だけがある名前は断る。移動で本体と `.meta` が動き、根の外・`..` で根の外・移す先に同名は断る。フォルダの名前の変更・移動で中身と `.meta` が動き、中のすべてのファイルについてキャッシュを消す。フォルダを自分の中へは移さない。開いているファイル(と、書き方の違う同じファイル)とそれを含むフォルダの名前の変更・移動・削除は断る。読み込み中(判定の関数を差し替える)のファイルとそれを含むフォルダの操作は断る。`.meta` の移動の失敗(試験用の `beforeMetaMove` で移す先の `.meta` の名前を空でないフォルダでふさぐ)で本体が元に戻り、元の場所もふさぐと `RollbackFailed` で `refreshDatabase` が偽、本体と `.meta` の今のパスを返す。削除で本体と `.meta`、フォルダは中身ごと消え、消したファイルのキャッシュを消す。根・`.meta`・マニフェストは消さない。`ScanRoot`: 参照の走査(GUID で参照している `.level.json` / `.prefab.json`、`Assets/…` のパスかファイル名を含む `.json` / `.particle`。GUID を含む普通の `.json` とマニフェストは数えない。フォルダは中のすべて)、`CollectFiles`・`ToAssetPath`・`GetFixedExtension`。`CacheRoot`: T18 (a) と同じく `ResourceManager` と `ThreadPool` を作り、`MakeEngineHooks` で Prefab・Level・`.particle` の名前を変えて古いパスに別の内容を書くと、`PrefabRegistry::Resolve`・`LevelRegistry::Load` が新しい内容を返し、`ResourceManager` のパスと `#Sub` のエントリが別の実体になる。読み込み中の `.particle` は本物の `IsLoadingPath` が真で操作を断る(画面無しでは読み込みを終わらせられないので、その後は状態だけを完了にして試す)。最後にグローバルのマニフェストを `Reload` で元に戻す。全構成 |
| T19 波ゲージ(W1) | 画面も `Engine` も作らない(`UIDocumentLoader::Load` は `UIContext`(GPU のパイプラインを作る)が要るので使わず、`UIWaveGaugeJson` を直接試す)。全構成。(a) `TestData/T19_WaveGauge.json` の `waveGauge`(§3.1 の全キーを既定と違う値で書いたもの。`time` は JSON に書かないので除く)を `ReadWaveGaugeFields` で読むと全フィールドが書いた値になる。空の `{}` では部品の既定のまま。部品の既定値が設計書 §3.1 の表と同じ。`streakWidth: 0` は 0.005(`MIN_STREAK_WIDTH`)になる。(b) (a) の部品(`time` を 12.5 にしたもの)を `WriteWaveGaugeFields` で書くと `time` のキーが無く、`Stringify` して `ReadWaveGaugeFields` で読み直すと `time` 以外の全フィールドが同じ(`time` は既定の 0 のまま)。(c) `KeyBoardType` の既存の値(`Left` = 0 … `Shift` = 16)が変わらず、`Tab` が `Shift` の次。描画部品の排他は `kIsUIRenderComponent<UIWaveGaugeComponent>` の `static_assert`(`Main.cpp`)で確かめる |

T7 の表記の期待値(設計書 7.8 節「1. 数値」の 3 分岐: 整数で絶対値が 2^53 未満 → 小数点なし、
float に狭めても同じ値 → float の最短表現、それ以外 → double の最短表現):

| 入力 | 表記 | 読み直しの比較 |
|---|---|---|
| `0.1f` を double に広げた値 | `0.1` | float |
| `1234567.5` | `1234567.5` | double |
| `16777217` | `16777217` | double |
| `2147483647` / `-2147483648` | 同じ | double |
| `9007199254740992`(2^53)/ `9007199254740993`(double では 2^53) | `9.007199e+15` | float(2^53 は「2^53 未満」に当たらず、float に狭めても同じ値なので float の最短表現になる) |
| `1e20` | `1e+20` | double |
| `1e-05` | `1e-05` | double |
| `-0.0` | `0` | double(`==` で比べる) |

### 試験用データ(`TestData/`)

| ファイル | 中身 |
|---|---|
| `T6_Base.prefab.json` | 参照ノードが指す Prefab(子 `ChildA` / `ChildB`、Spawner、AudioListener) |
| `T6_Overrides.level.json` | 実体ノード(子付き)、`overrides` の `name` / `components` / `addedComponents` / `removedComponents` / `children` / `removedChildren` をすべて持つ参照ノード `RefFull`、overrides の無い参照ノード、2 段のインライン subLevel(E4b 用) |
| `T6_Nested.prefab.json` | 入れ子の参照ノード(子の override を持つ)を持つ Prefab(Prefab エディタの経路) |
| `T7_Numbers.level.json` | 7 桁以上の小数を持つ float のフィールドと、float に狭めると変わる override の値 |
| `T15_Assets/` | T15 の `AssetCatalog` の根にする小さな木(フォルダ 2 段、各種類のファイル、`.` で始まるファイルとフォルダ)。中身は空か `{}`。T6 の往復の対象からは外す |
| `T15_Prefab.level.json` | T15 (b) の Prefab 作成の試験用 Level。実体ノード `Group`(Transform あり)の子に、`T6_Base.prefab.json` の参照ノード `RefPlain`、`overrides.children` に `T6_Base.prefab.json` を参照する子 `Extra` を足した参照ノード `RefExtra`、実体の子 `Solid`(孫 `SolidChild` 付き)。T6 の往復の対象にも入る |
| `T17_Tree.prefab.json` | T17 (b) の参照ノードが指す Prefab。孫 `Hand` を持つ子 `Arm`、同名の兄弟 `Twin` が 2 つ。T6 の往復の対象からは外す |
| `T17_Children.level.json` | T17 (b) の試験用 Level。`T17_Tree.prefab.json` の参照ノード `TreeRef` の `overrides.children` に、孫への patch を持つ `Arm`、足した実体の子 `AddedInline`(子 `AddedGrand`)、`overrides.name` を持つ足した参照の子 `AddedRef`(解決後は `AddedRefRenamed`)、自分の `overrides` を持つ足した子 `AddedOwn`。T6 の往復の対象からは外す |
| `T17_Overrides.level.json` | T17 (a) の試験用 Level。`T6_Base.prefab.json` の参照ノードで、外側の `name` と `overrides.name` を別にした `RenamedOverride`(外側は `RenamedOuter`)、外側の `name` だけを変えた `RenamedPlain`、登録されていない型を `components` / `addedComponents` / `removedComponents` に持つ `RefUnknown`。T6 の件数を変えないよう、名前が `T17_` で始まるファイルは T6 の往復の対象から外す |
| `T19_WaveGauge.json` | T19 (a) の波ゲージの JSON。`waveGauge` に §3.1 の全キー(`time` を除く)を既定と違う値(float で正確に表せる 2 進の小数)で書いたもの。`.level.json` / `.prefab.json` ではないので T6 の往復の対象にならない |

場所は `CMakeLists.txt` がソースの位置(`REFLECTION_TEST_DATA_DIR`)を埋め込むので、カレントディレクトリに依らない。

- 数値は float に丸めて比べる。
- T2 の試験名は `T2 <型名> <キー>`(`{}` の試験は `T2 <型名> {}`)。
- T4 / T5 の入力は 1 種類ずつ 1 フレームに入れる(ImGui の入力キューは、同じフレームの押下と移動などを
  フレームをまたいで細切れにするため)。項目の位置は `ImGuiEditEventVisitor::itemRects` から取る。
  試験の区切りでは 30 フレーム(0.5 秒)空ける。前の試験と同じ位置を続けてクリックすると
  ダブルクリック(= 直接入力)になるため。
- 画面無しの ImGui はレンダラーを持たないので、`ImFontAtlas::GetTexDataAsAlpha8` で
  フォントアトラスを自分で作る(`ImGuiBackendFlags_RendererHasTextures` を立てない旧来の経路)。
  `io.ConfigMacOSXBehaviors` は false にして、Ctrl を Mac でも Ctrl として扱う。

### T3 の出力形式

1 コンポーネント 1 行、タブ区切り。

```
<--assets からの相対パス>	<JSON の位置>	<型名>	<書き出し結果>
```

- JSON の位置はキーの道筋(例: `entities[0].children[1].components`)。
- 書き出し結果は `JsonSerializer::Stringify` の改行と字下げを詰めて 1 行にしたもの。
- 登録されていない型は `(未登録)`、`serializePtr` が無い型は `(serializePtr なし)` とだけ書く。
- ファイルは相対パス順、オブジェクトのキーは名前順に並べる(出力を決定的にし、`diff` できるようにする)。

---

## 3. 既知の課題

現在、既知の失敗(`[XFAIL]`)は無い。`Main.cpp` の `KNOWN_FAILURES` は空。

新しく見つけた不具合をすぐに直さないときは、`KNOWN_FAILURES` に試験名を足して `[XFAIL]` にし、
ここに表で記録する(直して通ると `[XPASS]` で終了コード 1 になるので、そのとき印と行を消す)。

E6a で記録していた 5 件(`T2 Animation(クリップ付き) {}`、`T2 Animation(クリップ付き) playSpeed`、
`T2 Terrain resolution`、`T2 Terrain heightScale`、`T2 Terrain terrainSize`)は E6b で直した
(Animation の疎な JSON、Terrain の型消去の経路での往復。
[エディタ全体設計](../../設計書/エディタ全体設計.md) 6.4 節の例外 1・例外 3 と「0. 既存の不具合の修正」)。

E4a の前に T6 / T7 を今のコードで足し、次の 18 件を `[XFAIL]` として控えてから直した
([エディタ全体設計](../../設計書/エディタ全体設計.md) 7.8 節「1. 数値」「2. override の保持」):

| 試験 | 直す前の不具合 |
|---|---|
| `T6 TestData/T6_Overrides.level.json entities[1]`、`T6 TestData/T6_Nested.prefab.json ルート`、`T6 TestData/T7_Numbers.level.json entities[1]` | `PrefabNodeFromJson` が `overrides` の `name` / `addedComponents` / `children` / `removedChildren` を捨て、`PrefabNodeToJson` が override のコンポーネントを全フィールド書く(既定値のキーが増え、子の override が消える) |
| `T6 (a)`〜`T6 (g)` の 8 件 | 同上(`addedComponents` のコンポーネントが読み込まれない、Name が `overrides.name` に効かない) |
| `T7 Stringify 1234567.5`、`16777217`、`2147483647`、`9007199254740992`、`9007199254740993` | `Stringify` が数値を float に狭めてから `%g`(有効 6 桁)で書く |
| `T7 ファイル往復 float のフィールド`、`T7 ファイル往復 override の double` | 同上(7 桁以上の小数が変わる。override の double が float に狭まる) |

---

## 4. ビルド

CMake 専用(`CMakeLists.txt`(リポジトリのルート)の開発用ツールの節。Android / iOS では配線しない)。
vcxproj は用意していない。`aqEngine` にリンクする(試験のためにエンジンのコードを変えない)。
