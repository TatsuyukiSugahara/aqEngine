# aqEngine エディタ E12: Prefab 参照ノードの override の編集

> 対象コミット: ff139ec / 最終更新: 2026-11-28(E12a の実装で、フィールドの矩形を受け取る口が無いと分かり、2. に `drawEditPtr` の `outRects` を足した。ユーザー決定で設計どおりのフィールドの帯にする)
> 全体の構成・到達点・フェーズ一覧は [エディタ全体設計](../エディタ全体設計.md)。override の形式と解決の正本は [Prefab設計](../Prefab設計.md) と [Level設計](../Level設計.md) 16 章(R2)。本書はエディタ(Editor)の操作だけを書く。

E11 まで実装済み(E9〜E11 の起動・確認は後回し。ユーザー決定)。Mac 機で設計した。もとの計画の E12(override の編集 UI・アセット GUID・Python)は大きさが違うので、**override の編集を E12、アセット GUID を E13、Python を E14 に分ける**(2026-11-27。まとめのフェーズ一覧を直す)。

## 現状(調査結果。ff139ec で確認)

| 項目 | 実コード |
|---|---|
| override の形式 | `{ name, prefab, overrides: { name, components, addedComponents, removedComponents, children, removedChildren } }`。解決は `PrefabSerializer::ResolveNode`: 参照先を再帰で展開し(循環の検出、深さ 32 まで)、外側の `name` を優先し、`ApplyPatch` で override を当てる。`components` は `JsonValue::Merge`(オブジェクトは再帰、配列とスカラーは値ごと置き換え)、`addedComponents` は型ごと置き換え、`removedComponents` は型を消す(同じ patch の `components` / `addedComponents` の同じ型も無効にする)。`children` は**名前で**対応を取り、同名があればその子への patch、無ければ新しい子として末尾に足す。`removedChildren` は名前で消す(同名の兄弟はまとめて消える) |
| 名前の対応の落とし穴 | 同名の兄弟があると、patch は先頭の 1 件しか見ずに同名のすべてに当たり、`removedChildren` は同名をすべて消す。`children` に基準と同じ名前を書くと「追加」ではなく「patch」になる。`removedChildren` にある名前の `children` の項目は無視される(消して差し替えはできない)。**既存の子への patch** の `prefab` は無視されるが、基準に無い名前の項目(override で足した子)は `ResolveNode` に渡るので、`prefab` を持てば参照として展開され、解決後の名前は項目の外側の `name` になる。Prefab の根は実体でも自分の `overrides` を当てる |
| 編集モデル | `PrefabEditNode` は参照ノードで `prefabRef`・override 用の `components`・`removedComponents`・`overridesRaw`(読み込んだ overrides の生 JSON)を持つ。`PrefabNodeFromJson` は `overrides.children` / `removedChildren` を編集ノードへ読まず `overridesRaw` に残すだけ。`PrefabNodeToJson`(`BuildReferenceOverrides`)は `overridesRaw` を写して始め、変わった所だけを書き換える(読めない型・子の override も往復で保つ。E4a) |
| `LevelEditModel` の参照ノード | `ResolveReferenceComponents`(解決済みのコンポーネント)、`SetComponentField` / `GetComponentField`(初回の操作で基準を解決済みの値へ付け替える。E7b)。`AddComponent` / `RemoveComponent` は参照ノードを拒む。`InsertNode` は参照ノードの下を拒む。override 適用前の基準(参照先だけを解決した値)を返す口は無い(私的な `MakeRawReferenceJson` / `ResolveComponentsOf` はある) |
| インスペクター | 参照ノードは解決済みの値の写しを描き、確定で `SetFieldCommand`。Add / Remove Component を出さない。`removedComponents` で消えた型は解決結果に無いので出ず、戻せない。override されているかの印も、元に戻すボタンも無い。写しは `EditorContext::GetVersion` が変わると作り直す |
| ヒエラルキー | 参照ノードの子(参照先の子孫)は編集ノードに無いので出ない。名前に ` [prefab]` の印が付くだけ |
| 値の元に戻し | 今は「基準と同じ値を入れる」しかできず、基準と同じ値の override が明示的に残る。override のキーを消す操作は無い(`PrefabEditNodeOps.cpp` の無名名前空間の `EraseKey` などはある) |
| ファイルの書き込み | `JsonSerializer::WriteFile(path, json, leadingComments)`。原子的(一時ファイル → rename)に書くのは `LevelEditModel::SaveFile` だけ。`JsonParser::ParseFile` / `ReadLeadingComments` は `ResolveExistingResourcePath`(`Resource/Resource.h`)で実際のファイルを探してから読むが、`WriteFile` は渡されたパスへそのまま書く |
| 参照ノードの値の編集と Undo | Editor の `SetFieldCommand` は参照ノードで `SetComponentField` の付け替え(`loadedJson` / `rebased`)に頼り、Undo は「変更前の値を入れる」だけで差分が消える(E8)。この状態はモデルの中にしか無く、override の JSON を読み直すと失われる。E11c のギズモも参照ノードの Transform に `SetFieldCommand` を使う |
| 履歴 | `CommandHistory::Clear()` は履歴を空にし、保存の印を「どの状態とも一致しない」にする(dirty になる) |
| 既存の v1 の UI | Game.exe の Level / Prefab エディタの `PrefabNodeDrawInspector`(Level設計 16 章 R2 v1)は付け替えをせず、参照ノードの Add Component で全フィールドを書く。Editor とは別の経路で、E7 から「Game.exe の挙動は変えない」としている |

## 決定

E12 を 3 段に分ける。**E12a: 根のコンポーネントの override**(印・元に戻す・コンポーネントの追加と削除と復元)→ **E12b: 子の override**(参照先の子の表示・子の値・子の追加と削除と復元)→ **E12c: Prefab への適用(Apply)**。

### 1. 仕組み: override の JSON を丸ごと差し替える(E12a。エンジン)

**Editor では、参照ノードに対する操作を値の編集も含めてすべて「override の JSON を変換して丸ごと差し替える」形に統一する**。参照ノードには `SetFieldCommand`(付け替えの経路)を使わない。付け替えの状態(`loadedJson` / `rebased`)はモデルの中にしか無く、JSON の差し替えと混ぜると Undo の後に元は無かった override が残る(Codex レビュー 1 回目)。JSON だけで表せば、Undo は常に操作の前の JSON をそのまま戻すだけになり、Prefab の中身が変わっても失敗しない。実体ノードは今までどおり `SetFieldCommand`。

- `LevelEditModel` に 2 つの口を足す(`AQ_DEBUG_IMGUI` の中):
  - `bool GetReferenceOverrides(uint32_t id, util::JsonValue& out) const`: 参照ノードの今の override(`PrefabNodeToJson(node)` の `overrides`。無ければ空のオブジェクト)。参照ノードでなければ false。
  - `bool SetReferenceOverrides(uint32_t id, const util::JsonValue& overrides)`: 参照ノードの override の状態を、`{ name, prefab, overrides }` を `PrefabNodeFromJson` で読み直した結果に置き換える(`overridesRaw`・override 用の `components`・`removedComponents` を入れ替え、付け替えの印は外れる。`editId` と `name` と `prefabRef` は変えない)。参照ノードでなければ false でモデルは変えない。
  - 読み直しは往復で値が変わらない(E4a の T6 で確かめている性質)ので、`Get` → 何もしない → `Set` でモデルの `ToJson` は変わらない(T17 で確かめる)。
- 基準の口: `bool ResolveReferenceBase(uint32_t id, util::JsonValue& outNode, std::string* error = nullptr) const`: **この参照ノードの override を当てる前**の解決結果(`{ name, prefab }` だけを `PrefabSerializer::FromJson` で解決した根のノード。components と children を持つ canonical な JSON)。参照先がさらに参照を持つ(入れ子)ときは、その中の override は当たった後のもの(= その Prefab が差し出す姿)。ファイルを読むので毎フレームは呼ばない。
- Editor に、汎用のコマンド `SetOverridesCommand(nodeId, transform, name)`(`Editor/Commands/OverrideCommands.h/.cpp`、新規)を足す。**`transform` は override の JSON を書き換える関数**(値を写して持つ。`bool(JsonValue&)`)で、`Execute` のたびに今の JSON を `GetReferenceOverrides` で取り(= 取り消し用の `before`)、その写しに `transform` を当てたものを `SetReferenceOverrides` する。変換を実行の時点の JSON に当てるので、同じフレームに先に積まれたコマンドの結果を古い値で上書きしない(Codex レビュー 1 回目)。`transform` が false(対象が無いなど)ならモデルを変えずに false。`Undo` は `SetReferenceOverrides(before)`。名前は操作ごと(`Set Field` / `Revert Override` / `Add Component` / `Remove Component` / `Restore Component` / `Add Child` など)。
- **参照ノードの値の編集**: インスペクターの確定と、E11c のギズモの参照ノードの確定を、`SetOverridesCommand`(変換 `OverrideEdit::SetField(type, key, value)`。2 つ以上のキーは 1 つの変換にまとめる)に変える。書く場所の規則: その型が `addedComponents` にあれば `addedComponents.<型>.<キー>`(型ごとの置き換えなので `components` に書いても効かない)、無ければ `components.<型>.<キー>`。子の項目でも同じ規則(6.)。ギズモのドラッグ開始の値と Transform の有無は、`GetComponentField` ではなく解決済みの値(`ResolveReferenceComponents`)から取る。`LevelEditModel::SetComponentField` / `GetComponentField` の参照ノードの経路はエンジンに残す(ReflectionTest が使う。Editor からは呼ばなくなる)。
- override の JSON の変換は、ImGui にもモデルにも依らない純粋な関数の集まり `editor::OverrideEdit`(`Editor/OverrideEdit.h/.cpp`、新規)に置き、T17 で単体で試す。

### 2. override の印(E12a)

- インスペクターの写しを作るとき(版番号が変わったとき)に、`GetReferenceOverrides` で override の JSON を取り、フィールドごとに「override されているか」を決める: `components.<型>.<キー>` があるか、`addedComponents.<型>` があれば(型ごと置き換え)その型のすべてのキー。
- 判定は「保存される override に書かれているか」で行い、値が基準と同じかどうかでは決めない(基準と同じ値の override も「override されている」と見える。消すには元に戻す)。
- 表示: override されているフィールドの左に細い色の帯(青)を描き、コンポーネントの見出しに `(overridden)` を付ける。override だけにある型(基準に無く、足した型)の見出しには `(added)` を付ける。帯はフィールドの矩形(`ImGuiEditEventVisitor::itemRects` と同じ記録の仕組みを使う)に合わせる。
- **フィールドの矩形を受け取る口(エンジン。2026-11-28 追記)**: `ComponentMeta::drawEditPtr` は中で `ImGuiEditEventVisitor` を作って捨てるので、今は矩形を外から受け取れない(実装で判明)。`drawEditPtr` の引数に `std::vector<FieldItemRect>* outRects` を足す(`std::function` なので省略はできず、呼び出し側が明示する。`nullptr` なら記録しない。今までと同じ)。`outRects` があれば Visitor の `recordItemRects` を立て、`itemRects` を末尾に足す。作っているのは `ComponentRegistry.cpp` の `FillReflectPtrFns` の 1 つのラムダだけで、呼んでいるのは Editor の `InspectorPanel` だけ(Game.exe の v1 の UI は `drawInspectorPtr` を使う)。`ComponentRegistry.h` には `FieldItemRect` の前方宣言を足す。各コンポーネントの登録は変えない。
- 帯の位置: 矩形の左端から `間隔 + 帯の幅` だけ左(ウィンドウの余白の中)に、矩形の高さで描く。
- フィールドのキーは `Reflect` の永続キー(トップレベル)単位。入れ子のオブジェクトの中のキー単位の印は付けない(今の Reflect の永続キーはトップレベルだけ。T17 で今の登録済みの型に入れ子のキーが無いことを確かめる)。

### 3. 元に戻す(E12a)

| 操作(右クリックのメニュー) | 変換 |
|---|---|
| フィールドの `Revert` | `components.<型>.<キー>` を消す。その型のキーが空になったら `components.<型>` も消す。`addedComponents.<型>` のときは型ごとの置き換えなので、フィールド単位では出さない(コンポーネント単位だけ) |
| コンポーネントの `Revert` | `components.<型>` と `addedComponents.<型>` を消す。基準に無い型(足した型)なら、それで型が消える(= 追加の取り消し) |
| 参照ノードの `Revert All`(見出しの右クリック) | override の `components` / `addedComponents` / `removedComponents` を消す。`name`・`children`・`removedChildren` は残す(子は E12b で個別に戻す) |

- どれも `SetOverridesCommand` で、Undo で元の override に戻る。消した後の解決結果は基準の値になる。
- フィールドの `Revert` は、フィールドの矩形(2. の口で受け取ったもの)の上で右クリックしたときに出す。ImGui の項目の右クリックではなく、次の 2 段で判定する。override されていないフィールドでは開かない。
  - **押したとき**: 右ボタンを押したフレームに、インスペクターのウィンドウがホバーされていて、**操作中の項目が無く**(`ImGui::IsAnyItemActive()` が false)、マウスが矩形の中にある(`ImGui::IsMouseHoveringRect(min, max, true)`。クリップを考慮するので、スクロールで見出しやウィンドウの外へ隠れた部分では反応しない)なら、そのキーを控える。
  - **離したとき**: 控えたキーがあり、まだ同じ矩形の上なら、ポップアップを開く。どちらでも控えは捨てる。
  - ドラッグなどの操作中に右ボタンを離すと、ImGui はその操作を取り消す(`imgui_widgets.cpp` の `ShortcutsForCancel`)。押した時点で操作中の項目があれば控えないので、取り消しの右クリックでメニューは開かない(Codex レビュー 6 回目)。
  - 見出しの右クリック(`BeginPopupContextItem` の Revert・Remove Component)は見出しの項目の上だけで、フィールドの矩形と重ならない。

### 4. コンポーネントの追加・削除・復元(E12a)

- **Add Component**(参照ノードにも出す): 候補は「解決結果に無い、`addable` で `serializePtr` / `deserializePtr` を持つ型」(実体ノードの `CanAdd` と同じ条件)。追加は `components.<型>` に、その型の既定値を `serializePtr` した全フィールドを書く(基準に無い型なので Merge でも置き換えでも同じ。今の `BuildReferenceOverrides` が新しく足した型を書くのと同じ形)。`removedComponents` にある型は候補に出さない(先に復元する。同じ patch で消して作り直すことはできないため)。
- **Remove Component**: 基準にある型なら `removedComponents` に足し、`components.<型>` / `addedComponents.<型>` を消す。基準に無い(足した)型なら `components.<型>` / `addedComponents.<型>` を消すだけ。`addable == false`(Transform)は出さない(実体ノードと同じ)。
- **Restore**: インスペクターの末尾に「Removed components」の折りたたみを出し、`removedComponents` の型ごとに `Restore` ボタン。押すと `removedComponents` から外す(空になったら キーごと消す)。
- 実体ノードの Add / Remove Component(E7 の `AddComponentCommand` / `RemoveComponentCommand`)は変えない。

### 5. 子の表示と選択(E12b)

- 参照ノードの子(参照先の子孫を override を当てて解決したもの)を、ヒエラルキーで参照ノードの下に**仮想の子**として出す。字は灰色、ドラッグできない、Add Child は出さない(6. のメニューで足す)。
- 仮想の子は「参照ノードの `editId` + 名前の道筋(根からの子の名前の列)」で指す(`editor::OverrideChildPath`)。参照ノードの解決結果(`ResolveReferenceComponents` と同じく `PrefabSerializer::FromJson(PrefabNodeToJson(node), baseDir)` の canonical な木)から、版番号が変わったときだけ木を作り直して持つ(`HierarchyPanel` と `InspectorPanel` が共有する `EditorContext` の持ち物。ファイルを読むので毎フレームは作らない)。
- **同名の兄弟がある子とその子孫は読み取り専用**にする(名前の対応が一意でなく、patch が同名のすべてに当たるため)。ヒエラルキーで印(`[dup]`)を付け、インスペクターで理由を出す。
- 選択: `EditorContext` の選択に「仮想の子の道筋」を足す(ノード ID と道筋の組。道筋が空ならそのノード)。版番号が変わって道筋が解決できなくなったら選択を外す(今のノードの扱いと同じ)。シーンビューのクリックは今までどおり参照ノード全体を選ぶ(E11b)。

### 6. 子の値・追加・削除・復元(E12b)

すべて `OverrideEdit` の変換と `SetOverridesCommand` で行う。

- **子の値**: インスペクターは仮想の子の解決済みのコンポーネントを写して描く(参照ノードの根と同じ写し方)。確定で、道筋をたどって `overrides.children` の項目を名前で探し(無ければ `{ name }` で作る)、その項目に 1. の書く場所の規則(`addedComponents` にある型ならそこ、無ければ `components`)で値を書く。道筋の途中が「override で足した子」(基準に無い子。項目そのものが子の実体)なら、その項目の `components.<型>.<キー>` を直接書く。印・`Revert`(フィールド・コンポーネント)は根と同じ規則を、その項目に当てる。項目が空(`name` だけ)になったら項目ごと消す。
- **子の Add Component / Remove Component / Restore**: 根と同じ規則を、道筋の項目の `components` / `addedComponents` / `removedComponents` に当てる。
- **子を足す**(参照ノードか仮想の子の右クリック `Add Child`): 名前は既定 `Node`、兄弟(解決結果の子と `removedChildren` の名前)と重ならないよう `Node_1` から順に空いている名前にする(基準と同じ名前だと「追加」ではなく「patch」になるため)。親の項目の `children` に `{ name, components: { Transform: 既定値 } }` を足す。
- **子を消す**(仮想の子の右クリック `Delete`): 基準にある子なら、親の項目の `removedChildren` に名前を足し、`children` のその名前の項目を消す。override で足した子なら、`children` の項目を消すだけ。
- **子を戻す**: 親(参照ノードか仮想の子)のインスペクターの末尾に「Removed children」の折りたたみを出し、名前ごとに `Restore`(`removedChildren` から外す)。
- **override で足した子が参照(項目に `prefab` がある)か、自分の `overrides` を持つ(空でない)ときは、その子とその子孫を読み取り専用にする**(**その足した子そのもの**の Delete だけは出す。子孫には Delete も出さない。参照の項目の下の `children` / `removedChildren` は `ResolveNode` が読まないので、子孫を消しても反映されないため。Codex レビュー 3 回目)。参照なら項目の直下の `components` / `children` は参照先の編集にならず、実体でも自分の `overrides` が最後に当たるので、直下の `components` を書いても上書きされるため(Codex レビュー 2 回目)。必要になったら別に決める。
- **項目と解決後の名前の対応**: 既存の子への patch の項目は、項目の `name` = 解決後の名前。override で足した子の項目の解決後の名前は、項目の `overrides.name` があればそれ、無ければ項目の `name`(`ResolveNode` が外側の `name` を付けた後に `overrides.name` で上書きするため)。`OverrideEdit` は道筋の名前で項目を探すとき、この規則で各項目の解決後の名前を求めて比べる(Delete もこれで対象を決める)。
- 子の名前の変更・並べ替え・別の親への移動はしない(名前の対応が変わり、patch が別の子へ当たるため)。

### 7. Prefab への適用(E12c)

- 参照ノードの見出しの右クリック `Apply to Prefab`。**根のコンポーネントの override だけ**を参照先のファイルへ書き、子の override は書かない(子の項目の書き込み先が参照先の入れ子の構造で変わるため。必要になったら別に決める)。
- 適用できるのは、**直接の参照先の Prefab の根が実体ノードで、根に自分の `overrides` が無い(または空)**ときだけ。根が参照のとき、根に `overrides` があるとき(実体の根でも最後に自分の override が当たるので、`components` に書いても解決結果が変わってしまう。Codex レビュー 1 回目)は、メニューを無効にして理由をツールチップに出す。
- **書き込むパス**: Level の基準ディレクトリと `prefab` を結合した論理パスを `ResolveExistingResourcePath` で実際のファイルのパスに直し、**そのパスだけを**読み込み・確認のモーダルの表示・一時ファイル・rename に使う(読む関数は候補を探して読むが、書く関数は渡されたパスへそのまま書くので、論理パスのまま書くと別の場所に書いてしまう。Codex レビュー 1 回目)。見つからなければ適用しない。
- 手順: 確認のモーダル(「`<実際のパス>` を書き換えます。同じ Prefab を参照するすべてのノードが変わります。ファイルの書き換えは Undo できず、**Undo の履歴は消えます**。Prefab エディタでこのファイルを開いているなら、そこで保存すると上書きされます。」)→ `EditorContext` へ適用の要求(ファイル操作と同じく次のフレームの先頭の `ApplyPending` で行う)→ 生の JSON と先頭のコメントを読む(`JsonParser::ParseFile` / `ReadLeadingComments`。編集モデルを通さないので、読めない型や子は壊れない)→ 根の `components` に `components` を `Merge`、`addedComponents` を型ごとに置き換え、`removedComponents` の型を消す → **一時ファイルに書いて rename**(`LevelEditModel::SaveFile` と同じ。共通の関数 `JsonSerializer::WriteFileAtomic(path, json, comments)` を足し、`SaveFile` もそれを使う)→ 成功したら、この参照ノードの override から根の `components` / `addedComponents` / `removedComponents` を `SetReferenceOverrides` で直接消し(コマンドにしない)、**`CommandHistory::Clear()` で履歴を消し**(dirty になる)、版番号を進めてプレビューを作り直す。
- **Apply は Undo できない操作として扱い、履歴を消す**: ファイルを戻さないまま前の操作を取り消すと、変わった Prefab を基準に古い override が戻り、Remove の取り消しで型が戻らないなど、操作の前の状態に戻らない(Codex レビュー 1 回目)。New / Open と同じく取り消しの対象外にする。ログに `[editor] prefab applied: <path>`。
- 他の影響: 同じ Prefab を参照する他のノードは、次のプレビューの作り直しで変わる(コマンドがプレビューを作り直す)。他のノードが同じキーの override を持つなら、そちらが勝つ。Prefab エディタがそのファイルを開いていると、そこで保存したときに上書きされる(Prefab エディタは変更の有無もファイルの監視も持たない。README の既知の課題 2026-11-25 と同じ)。確認のモーダルにその旨も書く。
- 書き込みに失敗したらモデルを変えず、ステータスに赤で出す。

## 責務

| ファイル | 新規 / 変更 | 責務 | 段 |
|---|---|---|---|
| `aqEngine/Level/LevelEditModel.h/.cpp` | 変更 | `GetReferenceOverrides` / `SetReferenceOverrides` / `ResolveReferenceBase` | E12a |
| `aqEngine/ECS/ComponentRegistry.h/.cpp` | 変更 | `drawEditPtr` にフィールドの矩形の出力(`outRects`。要らなければ `nullptr` を渡す)を足す(2026-11-28 追記) | E12a |
| `Editor/OverrideEdit.h/.cpp` | 新規 | override の JSON の変換(印の判定、元に戻す、追加・削除・復元、子の道筋、子の追加・削除・復元、空き名) | E12a / E12b |
| `Editor/Commands/OverrideCommands.h/.cpp` | 新規 | `SetOverridesCommand` | E12a |
| `Editor/SceneGizmo.cpp` | 変更 | 参照ノードの確定を `SetOverridesCommand` に、開始の値を解決済みの値から | E12a |
| `Editor/Panels/InspectorPanel.h/.cpp` | 変更 | 印、右クリックの Revert、参照ノードの Add / Remove Component、Removed components(E12a)。仮想の子の写しと編集、Removed children(E12b)。Apply to Prefab(E12c) | E12a〜c |
| `Editor/EditorContext.h/.cpp` | 変更 | 仮想の子の木の持ち物と、選択の道筋 | E12b |
| `Editor/EditorContext.h/.cpp` | 変更 | 適用の要求(ファイル操作と同じく `ApplyPending` で行い、履歴を消す) | E12c |
| `Editor/Panels/HierarchyPanel.h/.cpp` | 変更 | 仮想の子の表示、Add Child / Delete | E12b |
| `aqEngine/Util/SimpleJson.h/.cpp` | 変更 | `JsonSerializer::WriteFileAtomic` | E12c |
| `Editor/PrefabApply.h/.cpp` | 新規 | 参照先のファイルへの適用 | E12c |
| `Tools/ReflectionTest` | 変更 | T17 | E12a〜c |
| VS のプロジェクトとフィルター | 変更 | 新規ファイルの登録(実装の前にフィルターをユーザーへ確認する) | E12a〜c |

`PrefabEditNodeOps.cpp`(`PrefabNodeFromJson` / `PrefabNodeToJson` / `BuildReferenceOverrides`)と Game.exe の Level / Prefab エディタ(v1 の UI)は変えない。

## このフェーズで作らないもの

- 子の override の Prefab への適用、入れ子の参照の根への適用。
- 子の名前の変更・並べ替え・移動、同名の兄弟がある子の編集。
- シーンビューで仮想の子を選ぶこと・ギズモで仮想の子を動かすこと(E11 の対応表は参照ノード全体に結んでいる)。
- 参照ノードの Prefab パスの差し替え。
- Game.exe の v1 の UI の作り直し(Level設計 16 章 R2 の v1 はそのまま)。

## テスト方針

**T17(ReflectionTest。Editor の `OverrideEdit.cpp`・`OverrideCommands.cpp`・`PrefabApply.cpp` を直接コンパイルする。Debug)**

- (a)(E12a)`OverrideEdit` の変換: 印の判定(`components` のキー、`addedComponents` の型)、フィールドの Revert(最後のキーで型ごと消える)、コンポーネントの Revert、Revert All(子の項目は残る)、Add / Remove / Restore Component(基準にある型・無い型・`removedComponents` の空になったらキーごと消える)。`GetReferenceOverrides` → `SetReferenceOverrides` で `ToJson` が変わらない(T6 の試験データのすべての参照ノード。名前を変えた参照ノード(`overrides.name` あり・無し)と、登録されていない型を override に持つ参照ノード(試験データに足す)を含む)。**混ぜた操作の Undo**: `RefPlain` で `Spawner.interval` を変える(`SetOverridesCommand`)→ Revert → Revert を Undo → 変更を Undo で、`ToJson` が最初と一字一句同じ。同じフレームに 2 つの `SetOverridesCommand`(別の型のフィールドの変更と Remove Component)を積んで、両方が残る。`addedComponents` の型のフィールドの変更が `addedComponents` に書かれ、解決結果に出る。`SetOverridesCommand` の実行・取り消し・やり直し。各操作の後の解決結果(`ResolveReferenceComponents`)が期待どおり(Revert で基準の値に戻る、Remove で型が消える、Restore で戻る)。`ResolveReferenceBase` が override を当てない値を返す。登録済みの型の Reflect の永続キーに入れ子のキーが無い。**`drawEditPtr` の矩形の出力**(T4 / T5 の画面無しの ImGui で、Transform の `drawEditPtr` に `outRects` を渡すと永続キーごとに 1 つずつ矩形が出て、`nullptr` なら今までどおり何も記録しない。イベントは両方で同じ)。
- (b)(E12b)子の道筋の解決(基準の子・override で足した子・孫・`overrides.name` を持つ足した参照の子の Delete)、足した子が `prefab` か自分の `overrides` を持つときの読み取り専用の判定、子の値の書き込みと Revert(項目が空なら消える)、子の Add / Delete / Restore(基準にある子は `removedChildren`、足した子は項目を消す)、空き名(基準・`removedChildren` と重ならない)、同名の兄弟の検出。各操作の後に `PrefabSerializer` で解決した木が期待どおり。`T6_Overrides` の `RefFull`(`ChildA` の patch・`ChildNew` の追加・`ChildB` の削除)で往復。
- (c)(E12c)`WriteFileAtomic` に替えた `LevelEditModel::SaveFile` を使う既存の試験(T6・T7・T11・T12 の保存の往復)が同じ件数で PASS。一時フォルダの Prefab へ適用: 根の `components` に Merge・`addedComponents` の置き換え・`removedComponents` の除去、先頭のコメントと読めない型と子が残る、根が参照の Prefab・根に `overrides` がある Prefab は拒む、適用の後に履歴が空で dirty、適用後の override が消えて解決結果が適用前と同じ、`WriteFileAtomic` の書き込み。

**段ごとの確認**

| 段 | 自動で確認する(Claude) | ユーザーに確認する |
|---|---|---|
| E12a | 通常のツリーとエディタのツリーのビルド(Mac)、警告、T1〜T17(a)。T6(往復)・T13(Undo)の件数が変わらず PASS。`PrefabEditNodeOps.cpp` に差分が無い(`git diff` で確かめる。Game.exe の v1 の UI と T6 の往復はこのファイルの経路) | 印の見え方、Revert / Add / Remove / Restore の操作感 |
| E12b | ビルド・T17(b) | 仮想の子の表示と選択、子の追加・削除・復元の操作感 |
| E12c | ビルド・T17(c) | 確認のモーダルの文言、適用の結果 |

起動・撮影・合成入力は、E9〜E11 と同じく後回しにする(ユーザーの指示があるまで起動しない)。

## E12a の結果(2026-11-28、Windows 機)

- 確認したこと: CMake(`windows-vs2026`)の ReflectionTest が Debug 532/532、Release 185/185 で PASS(T17(a) は Debug のみで 68 件。T6 は 22 件、T13 は 64 件で前と変わらない)。MSBuild の Editor(`Editor_Debug` / `Editor_Release`)と Game(D3D12 の Debug / Release)がビルドでき、警告は基準から増えない。`PrefabEditNodeOps.cpp` に差分が無い。
- **未確認**: Editor の起動・自動操作・ユーザー確認(印の見え方、右クリックの Revert / Add / Remove / Restore の操作感)。Mac のビルド。
- 設計からの変更(ユーザー決定。Codex レビュー 6・7 回目): 実装で `drawEditPtr` がフィールドの矩形を外へ返さないと分かり、エンジンに `outRects` を足して設計どおりのフィールドの帯にした(2. と 3.)。いったん実装した「先頭の 1 行に override されたキーを並べる」代わりの形はやめた。
- 実装で決めたこと:
  - `SetReferenceOverrides` は `PrefabNodeFromJson` が `overrides.name` で変える名前を使わず、ノードの名前のままにする(書き出しでは `overrides.name` はノードの名前で書かれる)。
  - `ResolveReferenceBase` は解決した根を `{ name, components, children }` にする(`LevelEditModel.cpp` の `NodeDataToJson`)。
  - インスペクターの帯は幅 3、フィールドとの間隔 2。ウィンドウの余白に描くので、横だけクリップを広げる(縦は今のまま)。見出しの ID は `###ComponentHeader` で固定し、印が変わっても開閉の状態を保つ。参照ノード全体の Revert All は `Prefab` の行の右クリック。
  - ギズモは参照ノードの Transform の有無だけを解決済みの値から取る。ドラッグの開始の値はエンティティから取ったまま(エンティティは同じ解決済みの値から作られ、取り消しは override の JSON ごと戻すので値は使わない)。
  - T17 の試験データ(`TestData/T17_Overrides.level.json`)は、T6 の件数を変えないよう T6 の走査から外した(名前が `T17_` で始まるファイル)。

## E12b の結果(2026-11-28、Windows 機)

- 確認したこと: ReflectionTest が Debug 585/585、Release 185/185 で PASS(T17(b) は Debug のみで 53 件。T17(a) の 68 件と T6 の 22 件は変わらない)。Editor の 2 構成と Game(D3D12 Debug)がビルドでき、警告は基準から増えない(Editor_Release の差分ビルドで PDB の型レコードの破損の警告 LNK4020 が出たが、フルリビルドで消えて基準の 17 件に戻った)。`PrefabEditNodeOps.cpp` に差分が無い。
- **未確認**: Editor の起動・自動操作・ユーザー確認(仮想の子の表示と選択、子の追加・削除・復元の操作感)。Mac のビルド。
- 実装で決めたこと:
  - エンジン: `LevelEditModel::ResolveReferenceTree`(override を当てた後の木全体。`ResolveReferenceBase` と同じ `{ name, components, children }` の形)を足した。
  - `EditorContext::GetReferenceTree(nodeId)` が解決後の木・基準の木・override をノードごとに持ち、版番号が変わったらまとめて捨てる(ファイルは版ごとに 1 回だけ読む)。選択は `SetSelectedChild`・`GetSelectedChildPath`・`IsVirtualChildSelected`。`SetSelectedId` と `ClearSelection` は道筋も外す。`ApplyPending` で道筋が解決できなくなったら選択を外す。
  - ヒエラルキーは、エンジンの `PrefabNodeDrawTree` に参照ノードの下へ描く口が無いので、その描画とドラッグ&ドロップを `HierarchyPanel::DrawNodeTree` に写し、参照ノードの下に仮想の子を足した(`PrefabEditNodeOps.cpp` と Game.exe の v1 の UI は変えない)。同じ処理が 2 か所にあることは README の既知の課題に記録した。仮想の子を選んでいる間は、参照ノードの行を選択の色にしない。
  - 仮想の子を選んでいる間は、ギズモは何も選んでいない扱いにする(ドラッグ中なら元の値へ戻して終える)。シーンビューのクリックは `SetSelectedId` で参照ノード全体を選ぶ。F キーの注目と選択の枠は参照ノード全体の範囲のまま。
  - override で足した子は項目全体が override なので、見出しは `(added)`、フィールドの帯・フィールドとコンポーネントの Revert・Removed components は出さない(インラインの項目の `removedComponents` は解決で読まれない)。Remove Component は項目から型を消すだけ。
  - 同名の兄弟は道筋が先頭の一致を指すので、どちらを選んでも両方の `[dup]` の行が選択の色になる(どちらも読み取り専用)。
  - 消した基準の子を戻すと基準の値に戻る(消すときに外した patch は戻らない。Undo なら戻る)。
  - 試験データ: `TestData/T17_Tree.prefab.json`(孫を持つ `Arm`、同名の `Twin` 2 つ)と `T17_Children.level.json`(`TreeRef`。基準の子への patch、足したインラインの子と孫、`overrides.name` を持つ足した参照、自分の `overrides` を持つ足した子)。

## E12c の結果(2026-11-28、Windows 機)

- 確認したこと: ReflectionTest が Debug 600/600、Release 185/185 で PASS(T17(c) は Debug のみで 15 件)。`SaveFile` を `WriteFileAtomic` に替えた後も、保存の往復の T6 22 件・T7 12 件・T11 33 件・T12 15 件・T13 64 件は前と同じ。Editor の 2 構成と Game(D3D12 の Debug / Release)がビルドでき、警告は基準から増えない。`PrefabEditNodeOps.cpp` に差分が無い。
- **未確認**: Editor の起動・ユーザー確認(確認のモーダルの文言、適用の結果)。試験で確かめていないもの: `EditorContext` の適用の要求の処理そのもの(`EditorContext` は Level エディタのパネルと `AppHost` の実行モードに依るので試験で作れない。履歴を消す・版番号・ログ・ステータスの赤字は未確認で、`CommandHistory::Clear` の後に空で dirty になることだけを確かめた)、論理パスと実際のパスが違う場合(試験のファイルは一時フォルダの絶対パス)、Prefab のファイルが見つからない場合。
- 実装で決めたこと:
  - `PrefabApply`(`Editor/PrefabApply.h/.cpp`): `CheckTarget`(適用できるかと理由。参照ノードでない・ファイルが見つからない・読めない・根が参照・根に空でない `overrides`)、`ApplyOverridesToRoot`(実行時の解決と同じ順: 消された型を除き、`components` を Merge、`addedComponents` で型ごとに置き換える。消された型は `components` / `addedComponents` にあっても書かない)、`StripRootComponentOverrides`、`Apply`(書き込みに成功してから `SetReferenceOverrides`)。ReflectionTest には Debug だけで入れる(`LevelEditModel` を使うため)。
  - `EditorContext::RequestApplyPrefab` は Edit のときだけ受け、`ApplyPending` で Undo / Redo の後、ファイル操作の前に行う(同じフレームの Open でノード ID が別のノードを指さないように)。失敗は `Apply to Prefab failed: <理由>` を既存のステータスに赤で出す。
  - インスペクターの `Apply to Prefab` は、根のコンポーネントの override が無いときも無効にする(ツールチップ `No component overrides to apply`)。適用できるかの判定は写しを作り直すとき(版番号ごと)だけ行う。
  - `LevelEditModel.cpp` の使わなくなった `<filesystem>` / `<system_error>` の include を外した。

## Editor での確認(2026-11-28、Windows 機、Editor_Debug・D3D12)

- 自己テスト(`-editor-selftest`)は Debug / Release とも 5 回一致で PASS、終了コード 0。
- 確認用の Prefab(`Assets/Prefabs/E12Check.prefab.json`。根に SkeletalMesh、子に孫を持つ `Arm` と同名の `Twin` 2 つ)と Level(`Assets/Levels/E12Check.level.json`。参照ノード `Ref` と実体ノード `Solid`)を一時的に作り、Claude の自動操作(`PrintWindow` で撮影、`SetCursorPos` + `mouse_event` / `keybd_event`)で確かめた。確認の後に両方を消した。
- E12a: `Ref` のインスペクターで `Transform (overridden)` と、override している `position` / `scale` の左にだけ青い帯が出る。`scale` の上の右クリックで `Revert scale` が出て、押すと基準の 1.0 に戻って帯が消え、Ctrl+Z で 10 に戻り `*` も消える。`Skeletal Mesh` の見出しの右クリックは、override していないので `Revert` が無効、`Remove Component` で外れて「Removed components」に出て、`Restore` で戻る。
- E12b: ヒエラルキーに仮想の子(灰色の `Arm` / `Hand`、`[dup]` 付きの `Twin` 2 つ)が出て、プレビューの木と同じ形。`Arm` を選ぶと名前が読み取り専用・`Child of Ref` で解決済みの値が出る。`position` の Y をドラッグすると `Transform (overridden)` と帯が付く。`Arm` の右クリックの `Add Child` で `Node` が足され(見出しは `(added)`)、`Hand` の `Delete` で消えて `Arm` の「Removed children」に出て、`Restore` で戻る。`[dup]` の `Twin` は読み取り専用で理由が黄色で出て、右クリックの `Add Child` / `Delete` が無効。
- 写したヒエラルキーの描画: 実体ノードのドラッグ(新しい `Entity` を `Solid` の上へ)で子になり、コンテンツブラウザの Prefab を `Solid` の上へドロップすると参照ノードが置かれて、その下にも仮想の子が出る(どちらも今までどおり)。
- E12c: `Prefab` の行の右クリックに `Revert All` と `Apply to Prefab`。確認のモーダルの文言は設計どおり。Apply で根の `Transform` が Prefab のファイルへ書かれ(`.tmp` は残らない)、`(overridden)` と帯が消えて値は同じ、子の override(`Arm` の値、足した `Node`)は残る。ログに `[editor] prefab applied:`、タイトルは `*`、Edit メニューの Undo / Redo が無効(履歴が消えた)。
- 気づいたこと: 確認のモーダルとログのパスが `Assets/Levels/../Prefabs/E12Check.prefab.json` と `..` を含んだまま出る(指す先は正しい)。README の既知の課題に記録した。
- 閉じる: `CloseMainWindow` で 15 秒以内に終わり、`[crash]` のログは無い(自分で起動したプロセスではないので終了コードは取れていない)。
- 追加の確認(2026-11-30、Editor_Release・D3D12。同じ確認用のファイルを作り直して確認し、後で消した): 参照ノードをギズモの X 軸でドラッグすると `position` の X が変わって `command: Set Field` が 1 件だけ積まれ(`SetOverridesCommand`)、Ctrl+Z で戻る。参照ノードの Add Component(Gameplay → Spawner)で `Spawner (added)` が付き、既定値が全フィールドの override として書かれる(全フィールドに帯)。帯のある `Interval` を左ドラッグ中に右ボタンを押して離すと、ImGui がドラッグを取り消し、Revert のメニューは開かない(取り消しの直後と左ボタンを離した後の 2 枚で確認)。Revert All で `Transform` が基準の値に戻り、足した `Spawner` が消えて印が無くなり、Ctrl+Z で両方が戻る。閉じると 15 秒以内に終わり `[crash]` は無い。
- 気づいたこと(E12 の前からある): 右クリックでドラッグを取り消すと、値は元のままなのに `command: Set Field` が積まれる。実体ノード(`SetFieldCommand`)でも同じなので、編集イベントの Visitor(E6)の挙動。README の既知の課題に記録した。
- 追加の確認(2026-12-02、Editor_Debug・D3D12。Level と 2 つの Prefab を `Assets/Prefabs` に一時的に置いて確認し、後で消した): override で足した参照の子 `AddedRef`(別の Prefab を指す)とその子 `SubChild` がヒエラルキーに出る。`AddedRef` は読み取り専用で理由が出て、右クリックは `Delete` だけが有効(`Add Child` は無効)。`SubChild` も読み取り専用で、`Add Child` と `Delete` の両方が無効。`AddedRef` の `Delete` で子孫ごと消え(足した子なので「Removed children」には入らない)、選択が外れ、Ctrl+Z で戻る。基準の子 `Arm` の Add Component(Spawner)で `Spawner (added)` が付き、見出しの右クリックの `Remove Component` で外れる(足した型なので「Removed components」には入らない)。閉じると `[crash]` は無い。基準の子が持つコンポーネントの Remove と Restore は、確認用の Prefab の子に外せる型が無かったので Editor では行っていない(T17(b) で確認)。
- 修正(2026-12-02): 上の「気づいたこと」の 2 件を直した。Apply のパスは `PrefabApply::CheckTarget` で `..` を畳み(同じファイルを指すときだけ)、モーダルとログが `Assets/Prefabs/E12Check.prefab.json` になった。ドラッグの取り消しは `InspectorPanel` で Commit の値が Begin の値と同じなら何も積まないようにし、取り消しでコマンドが 0 件、普通のドラッグは 1 件のままであることを Editor_Debug で確かめた。ReflectionTest は Debug 600/600、Release 185/185 で変わらない。
- 分かったこと(2026-12-02、ユーザー確認の準備): override で足した子の `prefab` のパスは、Prefab のファイルではなく **Level のファイルの場所を基準に**解決される(`Assets/Levels/X.level.json` の参照ノードに足した子なら `../Prefabs/Y.prefab.json`)。`E12Sub.prefab.json` と書くと解決できず、プレビューの木に `(unnamed)` と出た。既存の解決規則([Prefab設計](../Prefab設計.md) の override)どおりの挙動で、E12 では変えない。
- 対応(2026-12-02、ユーザー確認での指摘): インスペクターでドラッグしている間も値をプレビューへ反映するようにした(仮想の子を含む。[E7 の「ドラッグ中の値のプレビュー反映」](E7_ヒエラルキーとインスペクター.md))。
- ユーザー確認(2026-12-02): Editor で E12a〜c の操作感を確かめてもらい、ドラッグ中の値のプレビュー反映の要望(対応済み)のほかに指摘なし。**E12 完了**。

## 評価チェックリスト

### E12a 根のコンポーネントの override

- [x] override されているフィールドとコンポーネントに印が付く(T17(a) と Editor での確認)
- [x] フィールド・コンポーネント・参照ノード全体の Revert で override が消え、Undo で戻る(変換とコマンドは T17(a)。Editor ではフィールドの Revert・Revert All と Undo を操作で確認)
- [x] 参照ノードでコンポーネントを足す・消す・戻すことができ、Undo で戻る(同上)
- [x] `GetReferenceOverrides` → `SetReferenceOverrides` の往復でモデルが変わらない(名前の変更・登録されていない型を含む)
- [x] 参照ノードの値の編集(インスペクター・ギズモ)が `SetOverridesCommand` になり、編集と Revert を混ぜた Undo で元の JSON に戻る(混ぜた Undo は T17(a)。Editor ではインスペクターの値の編集とギズモの確定を確認)
- [x] T17(a) が PASS

### E12b 子の override

- [x] 参照ノードの下に仮想の子が出て、選ぶとインスペクターに解決済みの値が出る(Editor での確認)
- [x] 子の値を変える・戻す、子のコンポーネントを足す・消す・戻す、子を足す・消す・戻すことができ、Undo で戻る(変換とコマンドは T17(b)。Editor では子の値の変更・子の追加・削除・復元、子へのコンポーネントの追加と取り外しを操作で確認。基準の子のコンポーネントの Restore は T17(b) だけ)
- [x] 同名の兄弟がある子と、override で足した参照の子は読み取り専用になる(判定は T17(b)。Editor で `[dup]` の子と、足した参照の子とその子孫の読み取り専用と理由・メニューを確認)
- [x] T17(b) が PASS

### E12c Prefab への適用

- [x] 根のコンポーネントの override を参照先へ書き、override が消え、解決結果が変わらない(T17(c))
- [x] 根が参照の Prefab・根に `overrides` がある Prefab では適用できず、理由が出る(判定と理由は T17(c)。ツールチップの表示は未確認)
- [x] 適用は実際のファイルのパスに書き、履歴が消えて dirty になる(書き込みは T17(c)、履歴が消えて dirty になることは Editor での確認)
- [x] 書き込みは一時ファイル → rename で、先頭のコメントと読めない型と子が残る(T17(c))
- [x] T17(c) が PASS
