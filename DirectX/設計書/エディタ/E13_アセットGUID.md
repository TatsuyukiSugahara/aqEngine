# aqEngine エディタ E13: アセット GUID とファイル操作

> 対象コミット: 26a2542 / 最終更新: 2026-12-05(E13a の実装と結果)
> 全体の構成・到達点・フェーズ一覧は [エディタ全体設計](../エディタ全体設計.md)。本書は 14 章「アセット GUID(将来案)」を詳細化したもの。パスの解決(コンテンツ基点・候補の探し方)の正本は [07 リソース管理設計](../07_リソース管理設計.md) 7 章、Prefab の参照と override の正本は [Prefab設計](../Prefab設計.md)、サブ Level は [Level設計](../Level設計.md)。

E12 まで完了(2026-12-02)。Windows 機で設計した。2026-12-05 ユーザー承認(新規ファイルの VS のフィルターは既存に合わせる: `AssetManifest` は Engine の `Resource`、`AssetDatabase` は Editor のルート)。

## 目的

アセットの名前を変えたり、フォルダを移したりしても、それを参照している Level・Prefab が壊れないようにする。あわせて、E9 で先送りしたコンテンツブラウザのファイル操作(名前の変更・移動・削除・フォルダ作成)を作る。

## ユーザー決定(2026-12-02)

| 論点 | 決定 |
|---|---|
| 参照の書き方 | **GUID だけを書く(Unity 式)**。実行時は GUID → パスの対応表(マニフェスト)を全プラットフォームで読む |
| ファイル操作 | E13 に含める(仕組みを先に作り、その上でファイル操作) |
| 対象の範囲 | **まずエディタで編集する参照だけ**。UI の画面 JSON・`.particle`・ステージの JSON・AudioBank・C++ に直書きのパスは後で広げる(それまではパスのまま動く) |

## 現状(調査結果。425acba で確認)

| 項目 | 実コード |
|---|---|
| 参照の形 | すべてパスの文字列。GUID・`.meta`・マニフェスト・`AssetRef` のコードは無い。`PrefabRegistry::Resolve(pathOrGuid)` は名前だけで、文字列をそのまま `PrefabSerializer::Load` に渡す(`ECS/PrefabRegistry.cpp`)。`LevelRegistry::Load(pathOrId)` も同じ |
| コンポーネントのパスのフィールド | `FieldPath` + `FieldAttr{}.Asset(kind)` を使う 10 コンポーネント・18 フィールド: StaticMesh / SkeletalMesh の `model`・`texture`、Decal の `texture`、InstancedStaticMesh の `mesh`(名前か fbx/tkm のパス)・`texture`、Ocean の `normalMap1/2`、Terrain の `heightmap`・`splatmap`・`layer0〜2`、ParticleEmitter の `particle`、Spawner の `prefab`、LevelStream の `level`、AudioSource の `clip`。JSON の Visitor は文字列をそのまま出し入れする(`ECS/JsonFieldVisitor.h`)。ImGui 側は Enter で確定する文字列入力で、コンテンツブラウザからのドロップを受ける(`ECS/ImGuiFieldVisitor.h` の `DrawString`。E9a) |
| Animation のクリップ | `AnimationComponent` の専用のシリアライズで `clips: [{ name, path }]`。`path` は `.tka` か `"x.fbx#クリップ名|番号"`(`Component/AnimationComponentSystem.*`)。`AnimationLoader` が `#` で分ける(`Resource/Resource.cpp`) |
| Prefab / Level の中の参照 | 参照ノードの `prefab`(override で足した子の `prefab` も)は**参照元のファイルのフォルダ基準**で `PrefabSerializer::JoinPath` が結合する。Level の `subLevels[].level`(文字列)は親の `.level.json` のフォルダ基準(`LevelSerializer::JoinPath`)。コンポーネントの中のパスは基準を持たず `Assets/...`(コンテンツ基点)。同じ規則の結合が `LevelEditModel.cpp` にも複製されている。エディタは相対参照を作り直す(`Editor/PrefabAuthoring.cpp` の `MakeReferencePath` / `RebaseReference`)・相対参照があると別のフォルダへの Save As を拒む(`EditorContext::CanSaveTo`) |
| 実行時の解決 | `ResourceManager::Load` のキーは `NormalizeResourcePath`(`\`→`/`、先頭の `./` を除く)した要求パス(`Resource/Resource.h`)。ファイルは `aq::res::ResolveExistingResourcePath` → `AssetPath::ResolveExistingAssetPath` が候補(`Assets/` 始まりはゲームのルート名を挟む、拡張子の大小)から探す。JSON は `JsonParser::ParseFile` が同じ解決を通す。基点はプラットフォームごと(07 の 7.6 節の表) |
| パッケージ | UWP は `Game/Assets/**/*.*` をワイルドカードで同梱(`Game/GameUWP.vcxproj`)。Mac / iOS は `Tools/PackageApp/package_app.cmake` が `Game/Assets` 一式を同梱。Android は `Tools/PackageApk/package_apk.ps1` が同梱し、初回起動で内部ストレージへ展開する。展開済みかは APK の `asset_stamp.txt` と展開先の写しの一致で判定し、印の中身は**ファイル数と合計バイト数**だけ(`package_apk.ps1`、`PlatformAndroid.cpp`)。同じ大きさのまま中身が変わると(同じ長さの名前の変更でマニフェストが変わるなど)、更新した APK を入れても古いファイルが残る(Codex レビュー 1 回目) |
| パスを直接ファイル読み込みへ渡す経路 | `ResourceManager` を通らない読み込みがある: Terrain の `heightmap` / `splatmap` は `HeightmapChunk` が `LoadImageFile` に渡す(`Terrain/HeightmapChunk.cpp`)。ParticleEmitter は `.particle` の中の `Textures/…` を `assetPath_` のフォルダ基準で結合する(`ResolveBundlePath`)。Prefab の Apply は Level の基準フォルダと結合して実際のパスを探す(`Editor/PrefabApply.cpp` の `JoinReference`)。FBX のクリップの候補は SkeletalMesh の `model` の文字列の拡張子で判定する(`AnimationComponentSystem.cpp`)。`LevelManager::Load` / `LoadAsync` は Registry に渡す前の文字列をスロットのキーと自動リロードのキーにする(`Level/LevelManager.cpp`) |
| LevelStream の登録 | `RegisterLevelComponents`(`Level/LevelComponentRegistry.cpp`)が自前で登録し、`FillReflectPtrFns` を通らない(型消去の `serializePtr` / `deserializePtr` が無い) |
| キャッシュ | `PrefabRegistry` / `LevelRegistry` は文字列のキーのキャッシュで、エントリを消す口は `Clear()` だけ(`UnloadUnused` は無い)。InstancedStaticMesh の名前のレジストリは `mesh` の元の文字列をキーに強参照を持つ |
| エディタの参照ツリー | `EditorContext` の参照ノードの木のキャッシュ(E12b)は版番号が変わったときだけ捨てる |
| 改行 | `Game/Assets/Levels/Main.level.json` は CRLF、`Playground.level.json` は LF。`JsonSerializer::WriteFile` は LF で書き、先頭のコメントを取り出すときに BOM を落とす |
| エディタのアセット | `Editor/AssetCatalog` が作業ディレクトリの `Assets` を走査して木を作る(手動の `Refresh`、監視なし)。種別は拡張子で決める(`ClassifyAsset`)。荷物 `AQ_ASSET` はパスの文字列(`aqEngine/Editor/AssetDragDrop.h`)。**名前の変更・移動・削除・フォルダ作成は無い** |
| データ | `Game/Assets` に 81 ファイル。`.level.json` 3 つ(`Main`・`Playground`・`Stage01`)、`.prefab.json` 0。壊れた参照が 4 つある(UI の `Button.json`・`TitleScreen.json` の `.dds`。どちらも E13 の対象外の UI JSON) |

## 決定

E13 を 3 段に分ける。**E13a: GUID の仕組み**(`.meta`・マニフェスト・実行時の解決。データはまだ変えない)→ **E13b: エディタが GUID で書く**(フィールド・参照ノード・クリップ、既存データの移行)→ **E13c: コンテンツブラウザのファイル操作**。

### 1. GUID と `.meta`(E13a)

- GUID は 128 ビットの乱数を**小文字の 16 進 32 文字**で表す(例 `3f2a…`)。パスと見分けられるように、`/`・`.` を含まない 32 文字の 16 進だけを GUID とみなす(`aq::res::IsAssetGuid`)。
- 各アセットのファイルの隣に `<ファイル名>.meta`(例 `Character.fbx.meta`)を置く。中身は JSON `{ "guid": "…", "version": 1 }`。git で管理する(GUID の正本はこのファイル)。フォルダには `.meta` を置かない(フォルダの移動は中のファイルの `.meta` が一緒に動くので足りる)。
- 対象は `Game/Assets` の下の**すべてのファイル**(`.tka`・`.pmx` など、エディタが種別を判定できないファイルも含む。Animation の `.tka` の参照を GUID にするため。Codex レビュー 2 回目)。`.meta` 自身・`.` で始まる名前・マニフェストは対象外。`aqEngine/Assets`(エンジンのアセット)は対象外(パスのまま)。
- `.meta` を作るのはエディタだけ(`AssetDatabase`、下の 3.)。ゲームは `.meta` を読まない。

### 2. マニフェストと実行時の解決(E13a。エンジン)

- マニフェスト `Game/Assets/AssetManifest.json`: `{ "version": 1, "assets": { "<guid>": "Assets/…/X.fbx", … } }`。パスは `Assets/` から始まる要求パス(今のコンポーネントの値と同じ形)。エディタが書き、git で管理する。`Game/Assets` の下なので、どのプラットフォームでも今のパッケージにそのまま入る。
- エンジンに `aq::res::AssetManifest`(`Resource/AssetManifest.h/.cpp`、新規)を足す。
  - 初めて使うときに `JsonParser::ParseFile("Assets/AssetManifest.json")` で読む(無ければ空の表。ログを 1 回出す)。読み込みは複数のスレッド(非同期ロードのワーカー)から呼ばれうるので、表は**作ったら変えない**写しとして持ち、`std::shared_ptr<const 表>` を mutex で守って差し替える(読む側は写しを取ってから引く)。
  - `Reload()`: エディタがマニフェストを書き直した後に呼ぶ。
  - `ResolveAssetReference(std::string_view ref) -> std::string`: **GUID ならマニフェストのパス**に、`"<guid>#<サブアセット>"` なら `"<パス>#<サブアセット>"` に、GUID でなければ**そのまま**返す(パスのままの参照=対象外の JSON・C++ の直書きが今までどおり動く)。表に無い GUID はそのまま返し、警告を 1 回ずつ出す(呼び出し側は見つからない扱いになる)。
- 解決を差し込む場所(参照を受け取る入口で 1 回だけ。キャッシュのキーは**解決後のパス**にする):

| 入口 | 変更 |
|---|---|
| `ResourceManager::Load` / `Unload` | `NormalizeResourcePath` の前に `ResolveAssetReference`。キーは今までどおり正規化したパスなので、同じアセットを GUID とパスの両方で呼んでもキャッシュは 1 つ |
| `PrefabRegistry::Resolve` / `LevelRegistry::Load` | `Normalize` の前に `ResolveAssetReference` |
| `LevelManager::Load` / `LoadAsync` / `Find` | 入口で `ResolveAssetReference` してからキーを作る(スロットのキーと、ファイル時刻による自動リロードの対象が解決後のパスになる) |
| `PrefabSerializer::JoinPath` / `LevelSerializer::JoinPath`(と `LevelEditModel` の複製) | `rel` が GUID なら基準のフォルダを使わずマニフェストのパスを返す(GUID は絶対の参照として扱う)。パスなら今までどおり |
| `AnimationLoader`(`#` の分割) | 分割の前に `ResolveAssetReference`(`"<guid>#Idle"` → `"Assets/…/X.fbx#Idle"`) |
| `ParticleEmitterComponent` | `.particle` の中の `Textures/…` を結合する `ResolveBundlePath` が、`assetPath_` を解決したパスのフォルダを基準にする(`assetPath_` は保存される値そのものなので書き換えない。書き換えると GUID が保存でパスに戻る。E13a の実装で変更) |
| FBX のクリップの候補(`AnimationComponent` のインスペクター) | SkeletalMesh の `model` を解決してから拡張子の判定と `GetFbxAnimationClipNames` に渡す |
| `LoadImageFile`(`Resource/ImageLoader.cpp`) | 入口で解決してから拡張子で DDS / TGA / そのほかを分ける(Terrain の `heightmap` / `splatmap` はここを直接呼ぶ。安全網だけでは拡張子の判定が GUID の文字列に対して行われる) |
| InstancedStaticMesh の名前のレジストリ(`GetMesh`) | `mesh` / `texture` が GUID なら解決後のパスをキーにする(名前の登録は今までどおり名前がキー) |
| `Editor/PrefabApply.cpp` の `JoinReference` | GUID ならマニフェストのパス(基準フォルダと結合しない) |
| **安全網**: `AssetPath::ResolveExistingAssetPath`(と `OpenBinaryReadWithFallback` の候補作り) | 入力が GUID(か `"<guid>#…"`)ならマニフェストのパスにしてから候補を作る。上の入口を通らずに直接ファイルを開く経路(Terrain の `LoadImageFile` など)もこれで GUID を読める |

- これで、GUID を書いた JSON は全プラットフォームで今と同じファイルを開く。FBX / tkm の兄弟のテクスチャ(ファイル名の規則で探す)は、解決後のパスから探すので変わらない。
- 入口の洗い出しは E13a の実装の最初に、`FieldPath` の 18 フィールドそれぞれの値が最終的にどの関数でファイルになるかを追って確かめ、漏れは上の表に足す(安全網があるので、漏れても GUID は読めるが、基準フォルダや兄弟の探し方・拡張子による分岐が GUID の文字列に対して行われる経路は個別に直す必要がある)。
- **Android の展開の判定**: `package_apk.ps1` が作る `asset_stamp.txt` に、同梱するファイルの**内容のハッシュ**(各ファイルの FNV-1a 64 を、相対パスの順に連ねたものの FNV-1a 64)を足す。中身が変わればどの大きさでも作り直される。iOS / Mac / UWP はパッケージをそのまま読むので変更は要らない。

### 3. エディタのアセットデータベース(E13a。Editor)

- `Editor/AssetDatabase.h/.cpp`(新規)。`AssetCatalog` の走査と同じ根(`Assets`)を見て、GUID ⇔ パスの表を持つ。
  - `Refresh()`: 対象のファイルを走査し、`.meta` が無いファイルには GUID を作って `.meta` を書く。`.meta` があるのに本体が無いもの(孤立した `.meta`)はログに出す(消さない)。同じ GUID が 2 つのファイルにある(`.meta` を写した)ときは、パスの辞書順で後のほうに新しい GUID を振り直してログに出す。
  - 走査の後、マニフェストを作り、内容が変わっていれば一時ファイル → rename で書き、`AssetManifest::Reload()` を呼ぶ。
  - `FindGuid(path)` / `FindPath(guid)`。
- 呼ぶ時: Editor の起動時と、コンテンツブラウザの `Refresh`(`AssetCatalog::Refresh` と一緒に)。Game.exe は呼ばない(git のマニフェストを読むだけ)。
- `Register(path) -> guid`: エディタがファイルを作ったその場で 1 つだけ登録する(`.meta` を作り、マニフェストを書き直して `Reload`)。Prefab の作成(`PrefabAuthoring::CreatePrefabFromNode`)はファイルを書いた直後にこれを呼び、返った GUID で参照を作る(次のフレームの Refresh を待たない。Codex レビュー 1 回目)。
- `.meta` とマニフェストは `AssetCatalog` の一覧に出さない(ブラウザから名前を変えたり消したりできないように)。
- **アセットを足したら、エディタを開くかブラウザで Refresh するまで GUID が無い**。その間はパスの参照で動く(2. の「GUID でなければそのまま」)。

### 4. エディタが GUID で書く(E13b)

- **パスのフィールド**(`FieldPath` + `Asset(kind)`。エンジンの ImGui の Visitor):
  - 表示は、値が GUID なら**解決したパス**(読みやすい形)を出し、ツールチップに GUID。マニフェストに無い GUID は赤で `Missing (<guid>)`。値がパスなら今までどおりパス。
  - コンテンツブラウザからのドロップは、荷物の GUID を値にする(荷物 `AQ_ASSET` に `guid` を足す。GUID が無いアセットはパスのまま)。
  - 手で入力したパスは、Enter で確定したときにマニフェストで GUID に直せれば GUID を値にする(直せなければパスのまま)。
  - 対象外のフィールド(`attr.asset == None`)は今までどおり。
- **Prefab 参照ノード・サブ Level**: `PrefabAuthoring`(Prefab を作って置き換える・Prefab を置く)と Level エディタは、参照に**GUID**を書く(`MakeReferencePath` の相対化は GUID が無いときだけ)。GUID の参照は基準のフォルダに依らないので、`HasRelativeReferences` / Save As の制限は**パスの相対参照が残っているときだけ**に効く。インスペクターの `Prefab` の行は解決したパスを出す。
- **Animation のクリップ**: `clips[].path` に `"<guid>#<クリップ>"` を書く(FBX のクリップの候補から足すとき・手入力のパスを確定したとき。直せなければパスのまま)。表示は解決したパス。
- **既存データの移行**: Editor のメニュー `Assets → Convert References to GUID`。`Game/Assets` の下の `.level.json` と `.prefab.json` を読み、上の 3 種の参照(コンポーネントのパスのフィールド、参照ノード / 足した子の `prefab` と `subLevels[].level`、Animation の `clips[].path`)のうち、マニフェストで GUID に直せるパスを GUID に書き換えて保存する(先頭のコメントを保つ・一時ファイル → rename)。直せないパス(壊れた参照など)は残し、件数とファイル名を Console に出す。
  - コンポーネントのパスのフィールドを JSON のまま見つけるために、**Reflect の Visitor で `FieldPath` だけを書き換える** `AssetRefRemapVisitor` をエンジンに足し、`ComponentMeta` に型消去の `remapAssetRefsPtr(void*, 関数)` を足す(`FillReflectPtrFns` で作る。`drawEditPtr` と同じ場所)。移行は「JSON → 既定値の写し → remap → serialize」で、**登録されていない型と、パス以外のキーはそのまま残す**(写しを経由すると既定値のキーが増えるので、書き戻すのは書き換えたキーだけにする)。
  - LevelStream は `FillReflectPtrFns` を通らないので、`RegisterLevelComponents` で `FillReflectPtrFns` を呼ぶ形に直す(`serializePtr` / `deserializePtr` / `drawEditPtr` / `remapAssetRefsPtr` がそろう。インスペクターでも型消去の経路で編集できるようになる)。
  - 移行は Level エディタの dirty なモデルを持っているときは行わない(開いている Level は保存するか破棄してから)。移行の後、開いている Level を読み直す。**Prefab エディタ**は変更の有無を持たず、ウィンドウを閉じても編集中の木を持ったままなので(閉じるのは表示を消すだけ)、移行の後に Save されると古いパスの参照で上書きされる。そこで、Prefab エディタがファイルを持っているとき(**表示・非表示に関係なく**)は、移行の確認のモーダルに「Prefab エディタの未保存の内容は捨てられる」と書き、移行の後にそのファイルをディスクから読み直す(`PrefabEditorPanel::OpenFile`。E9b)。Codex レビュー 2・3 回目。
  - **改行を保つ**: 移行で書き直すファイルは、読んだときの改行(CRLF / LF)を控え、書いた後にそれに合わせる(`JsonSerializer::WriteFileAtomic` に改行の指定を足す。`Main.level.json` は CRLF)。BOM 付きの JSON は今の `JsonParser::ParseFile` が読めないので対象に無い前提とし、見つけたら移行せずに報告する。エディタの通常の保存(LF。2026-11-22 のユーザー決定)は変えない。
  - 移行の置き換えは 1 つの関数(`AssetMigration::RemapReferences(json, 置き換えの関数)`)にまとめ、3 種の参照(コンポーネントのパスのフィールド・参照ノード / 足した子 / サブ Level・Animation のクリップ)をすべてこの関数が書き換える。試験の逆変換(GUID → パス)にも同じ関数を使う。
- 移行は、E13b の確認の後に `Game/Assets` の 3 つの Level に対して実行し、コミットする(ユーザー確認の後)。

### 5. コンテンツブラウザのファイル操作(E13c)

| 操作 | 内容 |
|---|---|
| フォルダ作成 | 右の一覧の空き / 左の木のフォルダの右クリック `New Folder`。名前は `New Folder`、`New Folder 1`…の空き |
| 名前の変更 | 右クリック `Rename`(F2)。拡張子は変えられない(種別が変わるため)。本体と `.meta` を一緒に rename。フォルダは中身ごと |
| 移動 | 一覧の項目を左の木のフォルダへドラッグ。本体と `.meta` を一緒に移す。フォルダも可 |
| 削除 | 右クリック `Delete`。確認のモーダルに、**このアセットを GUID で参照しているファイル**(`Game/Assets` の `.level.json` / `.prefab.json` を走査して GUID の文字列を含むもの)を並べる。本体と `.meta` を消す。フォルダは中身ごと。**ごみ箱ではなく完全に消す**ので、確認で明記する |

- どの操作も、終わった後に `AssetDatabase::Refresh()`(マニフェストの書き直しと `Reload`)と `AssetCatalog::Refresh()` を行う。GUID の参照は名前の変更・移動で変わらないので、**Level / Prefab の JSON は書き換えない**。
- 同じ名前があるとき(本体か `.meta` のどちらか)は操作を断り、ステータスに理由を出す。`Assets` の外へは移せない。`.meta` とマニフェストは一覧に出ないので操作の対象にならない。
- **開いているファイルへの操作は断る**: 開いている Level(`EditorContext` の今のパス)、Prefab エディタが持っているファイル(ウィンドウの表示・非表示に関係なく)、それらを含むフォルダの名前の変更・移動・削除は断り、理由を出す(保存先のパスと参照の基準フォルダがずれるのを防ぐ。閉じてから操作する。Codex レビュー 1 回目)。
- **本体と `.meta` の片方だけが失敗したとき**: 名前の変更・移動は「移す先に本体も `.meta` も無いことを確かめる → 本体を移す → `.meta` を移す」の順で、`.meta` で失敗したら本体を元に戻す。戻すのにも失敗したら、エラーのモーダルで両方のパスを出し、**その回の `AssetDatabase::Refresh` を行わない**(本体に新しい GUID が振られて参照が切れるのを防ぐ。手で直してから Refresh する)。削除は本体 → `.meta` の順で、`.meta` が消せなければ孤立した `.meta` として残す(次の Refresh でログに出る)。フォルダの名前の変更・移動は 1 回の rename で中身ごと動くので、この問題は起きない。
- 操作は Undo の対象外(ファイル操作のため)。削除だけはモーダルで確認する。
- 実行時のキャッシュ: `ResourceManager` / `PrefabRegistry` / `LevelRegistry` のキーは解決後のパスなので、名前を変えたアセットは次に読むときに新しいパスで読まれる。古いパスのエントリが同じパスの別のファイル(後から同じ名前で作ったもの)を指さないよう、`PrefabRegistry` / `LevelRegistry` に `Invalidate(path)`(そのパスのエントリを消す)を足し、操作した古いパス(フォルダなら中のすべて)に対して呼ぶ。`ResourceManager` には `InvalidatePath(path)`(すべてのバンクから、キーがそのパスのものと `<path>#…` のサブアセットのものを消す)を足して呼ぶ。InstancedStaticMesh の名前のレジストリにも `InvalidatePath(path)` を足して呼ぶ(解決後のパスのキーのエントリを消す。消さないと `GetMesh` が古いメッシュを返し続ける。Codex レビュー 2 回目)。
- **読み込み中は操作しない**: 操作するパス(フォルダなら中のすべて)について `ResourceManager` に読み込み中のエントリがあれば、操作を断り「読み込み中」と出す(読み込み中のエントリは消せないため)。
- 操作の後、`EditorContext` の版番号を進め(参照ノードの木のキャッシュを捨てる)、プレビューを作り直す(`RequestPreview`)。
- Play 中はファイル操作を出さない(Edit のときだけ)。

### 6. 対象外(後で広げる)

- UI の画面 JSON(`image.texture` など)・`.textstyle.json`、`.particle` の `renderer.texture` / `mesh`、ステージの JSON、`.audiobank.json`、C++ に直書きのパス。どれもパスのまま動く(2. の「GUID でなければそのまま」)。名前の変更・移動でこれらが指すアセットを動かすと、これらは壊れる。**ブラウザの名前の変更・移動・削除の確認に、「パスで参照しているかもしれないファイル」を参考として並べる**(`Game/Assets` の `.json` / `.particle` で、そのアセットの `Assets/…` のパスかファイル名を含むもの。フォルダの操作では中のすべてのアセットについて集める)。`../` の相対パスや `.particle` のフォルダ相対(`Textures/…`)は文字列が一致しないことがあるので、**完全な一覧ではない**とモーダルに書く。書き換えはしない。
- FBX / tkm の中のテクスチャ(ファイル名の規則で兄弟を探す)。名前を変えると外れるのは今と同じ。
- `aqEngine/Assets` のアセット。

## 責務

| ファイル | 新規 / 変更 | 責務 | 段 |
|---|---|---|---|
| `aqEngine/Resource/AssetManifest.h/.cpp` | 新規 | `IsAssetGuid`、マニフェストの読み込み・`Reload`・`ResolveAssetReference` | E13a |
| `aqEngine/Resource/Resource.h` | 変更 | `ResourceManager::Load` / `Unload` で解決 | E13a |
| `aqEngine/Resource/Resource.cpp` | 変更 | `AnimationLoader` の `#` の分割の前に解決 | E13a |
| `aqEngine/ECS/PrefabRegistry.cpp`、`aqEngine/Level/LevelRegistry.cpp` | 変更 | `Resolve` / `Load` で解決 | E13a |
| `aqEngine/ECS/PrefabSerializer.cpp`、`aqEngine/Level/LevelSerializer.cpp`、`aqEngine/Level/LevelEditModel.cpp` | 変更 | `JoinPath`(と複製)で GUID を絶対の参照として解決 | E13a |
| `aqEngine/Level/LevelManager.cpp` | 変更 | `Load` / `LoadAsync` / `Find` の入口で解決(スロットと自動リロードのキー) | E13a |
| `aqEngine/Resource/AssetPath.cpp`、`Resource.cpp`(`OpenBinaryReadWithFallback`) | 変更 | 安全網: GUID ならマニフェストのパスにしてから候補を作る | E13a |
| `aqEngine/Component/ParticleComponentSystem.cpp` | 変更 | `ResolveBundlePath` の基準フォルダを解決後のパスから取る | E13a |
| `aqEngine/Component/AnimationComponentSystem.cpp` | 変更 | FBX のクリップの候補の前に `model` を解決 | E13a |
| `Editor/PrefabApply.cpp` | 変更 | `JoinReference` で GUID を解決 | E13a |
| `Tools/PackageApk/package_apk.ps1` | 変更 | `asset_stamp.txt` に内容のハッシュ | E13a |
| `Editor/AssetDatabase.h/.cpp` | 新規 | `.meta` の作成・GUID ⇔ パス・マニフェストの書き出し・`Register` | E13a |
| `Editor/AssetCatalog.cpp` | 変更 | `.meta` とマニフェストを一覧に出さない | E13a |
| `Editor/EditorLayer.cpp` / `Editor/Panels/ContentBrowserPanel.cpp` | 変更 | 起動時と Refresh で `AssetDatabase::Refresh` | E13a |
| `aqEngine/Level/LevelComponentRegistry.cpp` | 変更 | LevelStream を `FillReflectPtrFns` で登録する | E13b |
| `aqEngine/Util/SimpleJson.h/.cpp` | 変更 | `WriteFileAtomic` に改行の指定 | E13b |
| `aqEngine/Resource/ImageLoader.cpp` | 変更 | `LoadImageFile` の入口で解決 | E13a |
| `aqEngine/Graphics/InstancedStaticMesh.cpp`、`Component/InstancedStaticMeshComponentSystem.h` | 変更 | GUID は解決後のパスをキーに(E13a)、`InvalidatePath`(E13c) | E13a / E13c |
| `aqEngine/ECS/PrefabRegistry.*`、`aqEngine/Level/LevelRegistry.*` | 変更 | `Invalidate(path)` | E13c |
| `aqEngine/Resource/Resource.h` | 変更 | `ResourceManager::InvalidatePath`(パスとサブアセット)、読み込み中の判定 | E13c |
| `Editor/EditorContext.*` | 変更 | ファイル操作の後に版番号を進める、開いているファイルの判定 | E13c |
| `aqEngine/Editor/AssetDragDrop.h` | 変更 | 荷物に `guid` | E13b |
| `aqEngine/ECS/ImGuiFieldVisitor.h` / `ImGuiEditEventVisitor.h` | 変更 | パスのフィールドの表示(解決したパス・Missing)、ドロップと確定で GUID | E13b |
| `aqEngine/ECS/AssetRefRemapVisitor.h`(新規)、`ComponentRegistry.h/.cpp` | 新規 / 変更 | `FieldPath` だけを書き換える Visitor と `remapAssetRefsPtr` | E13b |
| `aqEngine/Component/AnimationComponentSystem.*` | 変更 | クリップの `"<guid>#…"`、表示 | E13b |
| `Editor/PrefabAuthoring.cpp`、`Editor/EditorContext.cpp`、`Editor/Panels/InspectorPanel.cpp`、`aqEngine/Level/LevelEditor.cpp` | 変更 | 参照に GUID を書く、Save As の制限、`Prefab` の行の表示 | E13b |
| `Editor/AssetMigration.h/.cpp` | 新規 | 既存の Level / Prefab の参照を GUID に移行する | E13b |
| `Editor/Panels/ContentBrowserPanel.*`、`Editor/AssetFileOps.h/.cpp`(新規) | 変更 / 新規 | フォルダ作成・名前の変更・移動・削除、参照の走査 | E13c |
| `Tools/ReflectionTest` | 変更 | T18 | E13a〜c |
| VS のプロジェクトとフィルター、CMake | 変更 | 新規ファイルの登録(フィルターは実装の前にユーザーへ確認する) | E13a〜c |

## このフェーズで作らないもの

- 対象外の参照(6.)の GUID 化。ビルド時にマニフェストを作る専用ツール(エディタが作って git で管理する)。`.meta` のインポート設定(Unity の Importer 設定のようなもの)。アセットのファイル監視(手動の Refresh のまま)。削除のごみ箱。複数のアセットの同時選択と一括操作。

## テスト方針

**T18(ReflectionTest。Editor の `AssetDatabase.cpp` / `AssetMigration.cpp` / `AssetFileOps.cpp` を直接コンパイルする)**

- (a)(E13a)`IsAssetGuid`(32 文字の 16 進だけが真。パス・31/33 文字・大文字・`#` 付きの扱い)。`AssetManifest`: 一時フォルダのマニフェストで GUID・`"<guid>#Idle"`・パス・表に無い GUID の解決、`Reload`。`ResourceManager::Load` を GUID とパスで呼んで同じキャッシュになる(画面無しで読める型を使う)。`PrefabSerializer` / `LevelSerializer` の `JoinPath` が GUID を基準のフォルダに依らず解決する(GUID で参照する Prefab を持つ Level を `LevelSerializer::FromJson` で解決して、パスで参照したときと同じ `PrefabNodeData` になる)。`AssetDatabase::Refresh`: 一時フォルダで `.meta` が無いファイルに作られる・既存の GUID は変わらない・孤立した `.meta` は消さない・重複した GUID は振り直される・マニフェストが書かれ、内容が変わらなければ書き直さない。
- (b)(E13b)`AssetRefRemapVisitor` で、登録済みの全型(LevelStream を含む)の `FieldPath` が書き換えられ、ほかのキーは変わらない。移行: 試験データの Level / Prefab(コンポーネントのパス・参照ノード・足した子・サブ Level・Animation のクリップ・登録されていない型・壊れたパスを含む)を一時フォルダで移行し、直せるものだけが GUID になる。**同値性**: 移行後の JSON を、参照を GUID → マニフェストのパスに戻してから(移行と同じ `AssetMigration::RemapReferences` を逆向きの置き換えで当てる。3 種の参照すべて)`LevelSerializer` で作った `LevelData` が、移行前の JSON から作ったものと同じ(コンポーネントの JSON の値はパスの文字列として比べられる)。先頭のコメントと改行(CRLF / LF)が残る。BOM 付きの JSON は移行せず報告する。
- (c)(E13c)`AssetFileOps`: 一時フォルダで名前の変更・移動・削除・フォルダ作成が `.meta` と一緒に動く、同名(本体か `.meta`)で断る、`Assets` の外へは断る、開いているファイルとそれを含むフォルダへの操作を断る、`.meta` の移動に失敗したら本体が元に戻る(移す先に同名の `.meta` を置いて失敗させる)、GUID で参照しているファイルとパスで参照しているかもしれないファイルの走査。名前の変更の後もマニフェストで GUID が新しいパスに解決され、`Invalidate` / `InvalidatePath` した古いパスで Registry・`ResourceManager`(`#…` のサブアセットを含む)が古いデータを返さない。読み込み中のパスへの操作は断る。

**段ごとの確認**

| 段 | 自動で確認する(Claude) | ユーザーに確認する |
|---|---|---|
| E13a | ビルド(Game の D3D12 / D3D11 / Vulkan × Debug / Release、Editor の 2 構成、CMake の ReflectionTest)、警告、T1〜T18(a)。Editor を起動して `Game/Assets` に `.meta` とマニフェストができる(生成されたファイルの数を数える)。Game.exe と Editor の自己テストが今までどおり PASS(データはまだパスのまま) | `.meta` を git で管理することの確認 |
| E13b | ビルド・T18(b)。Editor でパスのフィールドにドロップすると GUID が書かれ、表示はパス。移行を一時フォルダの写しで行い、Game.exe(D3D12)で Playground と Stage01 の見た目が移行の前後で同じ(撮影して比べる) | 移行を `Game/Assets` に実行してよいか。フィールドの表示の見え方 |
| E13c | ビルド・T18(c)。Editor の自動操作で、アセットの名前を変える → 参照している Level を開き直しても壊れない(プレビューに出る)、削除の確認に参照元が並ぶ | ファイル操作の操作感 |

Mac / iOS / Android のビルドと実機での確認は、Mac 機で行う(マニフェストがパッケージに入って解決されること)。起動・撮影・合成入力は、ユーザーの指示があってから行う。

## E13a の結果(2026-12-05、Windows 機)

- 実装: 新規 `Resource/AssetManifest.h/.cpp`(`IsAssetGuid`・`IsAssetGuidReference`・`ResolveAssetReference`・`AssetManifest::Reload` / `LoadFromFile` / `FindPath`)と `Editor/AssetDatabase.h/.cpp`。入口の表のとおりに解決を差し込んだ。
- 入口の洗い出し(18 フィールド): どのフィールドも表のどれかの入口(`ResourceManager::Load`、`LoadImageFile`、`GetMesh`、Registry、`LevelManager`、Animation のインスペクター、Particle の `ResolveBundlePath`)で受けられ、表に足すものは無かった。
- 実装で設計から変えたこと:
  - Particle は `assetPath_` を書き換えず、`ResolveBundlePath` の中で解決する(上の表を直した)。
  - 安全網は `ResolveExistingAssetPath` と `OpenBinaryReadWithFallback` に別々に入れず、両方が通る `BuildAssetPathCandidates` の先頭に 1 か所だけ置いた。シェーダのパス解決もここを通るが、GUID でなければ何も変わらない。
  - InstancedStaticMesh は `InstancedStaticMesh.cpp` を変えず、`InstancedStaticMeshComponentSystem.h` の `GetMesh` だけを変えた。
- `AssetDatabase` は、マニフェストと `.meta` を `JsonSerializer::Stringify` で書かずに自前で組み立てる。`JsonValue` のオブジェクトは `unordered_map` でキーの順が決まらず、書くたびに差分が出るため。並びは GUID 順。不正な GUID の振り直しも `reassignedGuids` に数える。
- Android の印には、ファイルごとのハッシュを同梱の順に連ねたもののハッシュを足した。相対パスはハッシュに入れていない。名前を変えるとマニフェストの中身が変わるので、印も変わる。64 ビットの乗算は `Add-Type` の C# に任せた(PowerShell 5.1 では `[UInt64]` の乗算があふれると例外になるため)。端末側は印の全文を比べているので、変えていない。
- 確認したこと:
  - ReflectionTest は Debug 635/635、Release 219/219 で PASS(T18(a) は全構成で 34 件)。
  - ResourceManager の Unload を GUID で呼ぶ試験は外した。読み込み中のエントリは Unload されず、読み込みを終わらせるには `ResourceManager::Update`(GraphicsDevice を使う)が要るので、画面無しでは試せないため。Unload も Load と同じ `NormalizeResourcePath` でキーを作るので、キーが 1 つになることは Load の試験で確かめた。
  - MSBuild で Editor(`Editor_Debug` / `Editor_Release`)と Game(D3D12・D3D11 の Debug / Release)がビルドでき、変更したファイルに警告は無い。
  - Editor の自己テスト(`-editor-selftest`)は Debug / Release とも終了コード 0。
  - Debug の Editor の起動で `Game/Assets` の 103 ファイルすべてに `.meta` ができ、マニフェストが書かれた。続けて Release の Editor を起動しても、`.meta` とマニフェストの中身と更新時刻は変わらなかった。
  - Game.exe(D3D12 Release)は起動して 20 秒動き、起動ログに `[asset]` の警告もエラーも無かった。
- 未確認: Vulkan のビルド(この PC に SDK が無い)、Mac / iOS / Android。

## E13b の結果(2026-12-05、Windows 機)

- 実装:
  - エンジン: パスのフィールドの表示・ドロップ・確定(`fieldwidget::DrawAssetPath`)、Level エディタの Prefab Ref とサブ Level の欄(`fieldwidget::InputAssetReference`)、Animation のクリップ、`AssetRefRemapVisitor` と `ComponentMeta::remapAssetRefsPtr`、LevelStream の `FillReflectPtrFns`、`WriteFileAtomic` の改行の指定、`AssetManifest::FindGuid`(逆引き)、荷物の `guid`。
  - エディタ: `AssetMigration`、メニュー `Assets → Convert References to GUID`(Content Browser が持つ)、`PrefabAuthoring::MakeReference`、Prefab の作成での `Register`、Hierarchy の Prefab を置く操作での GUID、インスペクターの `Prefab` の行。
- 実装で設計から変えたこと・足したこと:
  - **`FillReflectPtrFns` を新しいヘッダ `ECS/ComponentReflectFns.h` に移した。** LevelComponentRegistry.cpp から呼ぶためで、これまでは ComponentRegistry.cpp の無名名前空間にあった。ImGui の Visitor を読むので、`ComponentRegistry.h` には置かず、登録する 2 つの .cpp だけが読む。
  - **Prefab エディタが持っているファイルを引く口を、エンジンに足した。** `PrefabEditorPanel::GetHeldFilePath` / `ReloadHeldFile` と、`AppHost::GetPrefabEditorHeldFile` / `ReloadPrefabEditorHeldFile`。これまで引く口が無かった。持っているファイルは「Save が書くパス」、つまり編集中の木があるときの入力欄のパスとした。移行の後は、表示を変えずに読み直す。
  - 責務表に無い `ECS/PrefabEditNodeOps.cpp` も変えた。Level エディタと Prefab エディタのインスペクターの「Prefab Ref」の欄がここにあるため。
  - **`AssetManifest` は、Engine ができる前はマニフェストを読まない**(空の表を返し、覚えない)。読み込みはコンテンツ基点を求める中で `Engine::Get()` を使うので、Engine を作る前に走る試験(T4)の Enter の確定で落ちたため。`FindContentRoot` は初回の結果を固定するので、そちらでは逃がさない。
  - **LevelStream の保存が変わった。** これまでは `serializePtr` が無く、編集モデルの保存で黙って落ちていた。いまは保存される。Add Component の一覧にも出る。`Game/Assets` に LevelStream を使うデータは無い。
  - Level エディタの Prefab Ref とサブ Level の欄は、元の欄と同じく 1 文字ごとに値が変わる。入力がマニフェストのパスと一致した時点で GUID になる。
  - 移行は、ファイルの中の名前のようなもの(InstancedStaticMesh の `mesh` に書いた名前など、`/`・`\`・`.` を含まない値)を対象にせず、「直せない」にも数えない。
  - 移行で書いたファイルは、キーが辞書順に並び直る(`JsonSerializer` の出力。今の通常の保存と同じ)。
- 確認したこと:
  - ReflectionTest は Debug 685/685、Release 266/266 で PASS。
  - T18(b) は、試験データでの移行・逆変換での同値性・改行とコメントの保持・BOM・2 回目の移行に加えて、**実データの移行**も確かめた。`--assets` の `.level.json` / `.prefab.json` を一時フォルダに写して移行し、移行の前後で解決した LevelData が同じだった。3 ファイルのうち 1 ファイルで、参照 5 つが GUID になり、直せない参照は 0。
  - 設計にあった「Game.exe の見た目を撮影して比べる」は、この実データの同値性の確認に替えた。D3D12 の Game.exe は GDI で撮るとグレーになり、撮影では比べられないため。
- ビルドは Editor(Debug / Release)と Game(D3D12・D3D11 の Debug / Release)。Editor の自己テストは Debug / Release とも終了コード 0。Editor_Release の差分ビルドで、PDB の型レコードの破損の警告(LNK4020)が出た。E12 でも同じ警告が出て、フルリビルドで消えている。コードの警告は増えていない。
- **`Game/Assets` の移行**(2026-12-05、ユーザーの指示で Claude が Editor のメニューを自動操作して実行):
  - 書き換わったのは `Levels/Playground.level.json` だけで、SkeletalMesh の `model`・クリップ 3 つ・ParticleEmitter の `particle` の 5 か所。`Main` と `Stage01` にはパスの参照が無い。
  - 先頭のコメントは残った。改行は読んだときのまま(作業ツリーの CRLF。`core.autocrlf` が効く)。
  - キーの並びと書式は、`JsonSerializer` の出力に変わった。
  - 移行の後、Editor で Playground を開くと、2 つのエンティティが出て、SkeletalMesh の Model Path は解決したパス `Assets/Character/Character.fbx` で表示された。Editor の自己テストも PASS。
  - Game.exe は Playground をタイトルのキー入力の後に読むが、キーボードの合成は届かないので、自動では確かめていない。
- **移行で見つけた不具合を直した**: Prefab エディタは起動時に新規の木(パス `Assets/Prefabs/New.prefab.json`)を作るので、何も開いていなくても「持っているファイル」として警告し、移行の後の読み直しでエラーが出ていた。木がファイルから読んだもの・ファイルへ保存したものかを `hasFile_` で持ち、その場合だけ「持っている」とした。
- **Editor のインスペクターの Animation は、前から読み取り専用の JSON 表示**なので、クリップの GUID がそのまま見える。解決したパスで見えるのは、エンジンのデバッグ UI の Animation の欄(`DrawInspectorImGui`)だけ。
- ユーザー確認(2026-12-05): パスのフィールドの表示の見え方、問題なし。

## E13c の結果(2026-12-05、Windows 機)

- 実装:
  - エンジン: `PrefabRegistry::Invalidate`、`LevelRegistry::Invalidate`、`ResourceManager::InvalidatePath` / `IsLoadingPath`、`InstancedStaticMesh::InvalidatePath`。
  - エディタ: `AssetFileOps`(ImGui に依らない操作と参照の走査)、Content Browser の右クリックのメニュー・ドラッグでの移動・確認のモーダル、`EditorContext::NotifyAssetFilesChanged` / `GetOpenFilePaths`。
- 実装で決めたこと・設計から変えたこと:
  - **PrefabRegistry の Invalidate は、キー → ID の対応だけを外し、データは残す**。`SpawnerComponent::resolved` が PrefabId を持ち続けるので、データを消すと Spawner が黙って止まるため。次の `Resolve` はファイルを読み直し、同じパスなら同じ ID で新しいデータに差し替わる。読み直すまでは、古い ID は古いデータを返す。
  - **InstancedStaticMesh の Invalidate は、外したメッシュを 8 フレーム後に解放する**(既存の `retiredBuffers_` と同じリタイア方式)。名前のレジストリが唯一の強参照で、すぐに破棄すると GPU が描画中のバッファを解放するため。メインスレッドの UI の組み立て(ECS の Foreach の外)から呼ぶ。
  - ResourceManager と Registry の照合は、パスそのものと `"<path>#…"` だけで、フォルダの前方一致はしない。フォルダの操作では、中のすべてのファイルについて呼ぶ。
  - 試験のために `AssetFileOpsHooks::beforeMetaMove` を足した。設計の手順は事前の確認で同名を断るので、「移す先に同名の `.meta` を置く」方法では `.meta` の rename まで届かない。本体を移した後に、試験だけがここで移す先をふさぐ。エディタは使わない。
  - 移動は、パスで参照しているかもしれないファイルがあるときだけ確認のモーダルを出し、無ければそのまま移す(5. の「削除だけはモーダル」と 6. の「移動の確認に並べる」の両立)。
  - 木のフォルダの右クリックにも、Rename と Delete を出した(根は New Folder だけ)。
  - フォルダと種類の無いファイルのドラッグには、新しい荷物 `AQ_BROWSER_ITEM` を使う(種類のあるファイルは既存の `AQ_ASSET`)。
  - Level を開く・保存する要求が残っている間も、ファイル操作を断る(追加の条件)。
  - 開いているファイルの判定は、`weakly_canonical` した絶対パスを小文字にして比べる(断る側に倒す)。拡張子は大文字小文字まで一致を求める。
- 確認したこと:
  - ReflectionTest は Debug 730/730、Release 311/311 で PASS(T18(c) は全構成で 45 件)。
  - **Editor の自動操作**(Editor_Debug・D3D12):
    - `Character.fbx` の Delete の確認に、GUID で参照している `Assets/Levels/Playground.level.json` が並んだ。「ごみ箱を通さず完全に消す」「完全な一覧ではない」も出た(Cancel した)。
    - Rename で `CharacterRenamed.fbx` に変えると、本体と `.meta` が一緒に動き、`.meta` の GUID は同じまま、マニフェストの値だけが新しいパスになった。Level のファイルは変わらなかった。
    - Playground を開き直すと、SkeletalMesh の Model Path は `Assets/Character/CharacterRenamed.fbx` で、モデルも読めた。
    - 名前を `Character` に戻すと、`Game/Assets` は git の差分の無い状態に戻り、プレビューも作り直された。
- ユーザー確認(2026-12-05): ファイル操作の操作感、問題なし。

## 評価チェックリスト

### E13a GUID の仕組み

- [x] `Game/Assets` の対象のファイルすべてに `.meta` ができ、既存の GUID は Refresh で変わらない
- [x] マニフェストが書かれ、GUID・`"<guid>#サブアセット"`・パスの参照がどれも今と同じファイルを開く(T18(a)。実データの GUID 化は E13b)
- [x] GUID の参照は基準のフォルダに依らずに解決される(参照ノード・サブ Level)
- [x] データを変えない状態で、Game.exe と Editor の動作が今までどおり(自己テスト PASS)
- [x] T18(a) が PASS

### E13b エディタが GUID で書く

- [x] パスのフィールド・参照ノード・Animation のクリップに GUID が書かれ、表示は解決したパス、無い GUID は Missing(書き込みは T18(b)、表示は 2026-12-05 ユーザー確認済み)
- [x] 移行で、直せる参照だけが GUID になり、解決結果が移行の前後で同じ。直せない参照は報告される
- [x] `Game/Assets` の Level を移行した後も、Game.exe の見た目が同じ(写しでの同値性は T18(b)、移行後の Playground は Editor の表示と自己テストで確認。Game.exe はキー入力の後に読むので未確認)
- [x] T18(b) が PASS

### E13c ファイル操作

- [x] フォルダ作成・名前の変更・移動・削除が `.meta` と一緒に動き、マニフェストが更新される(4 つとも T18(c)。名前の変更は Editor でも確認)
- [x] 名前の変更・移動の後も、GUID で参照している Level / Prefab が壊れない(T18(c) と、Editor で Playground の名前の変更)
- [x] 削除の確認に、GUID で参照しているファイルと、パスで参照している対象外のファイルが並ぶ(GUID の参照は Editor で確認。パスの参照の走査は T18(c))
- [x] T18(c) が PASS
