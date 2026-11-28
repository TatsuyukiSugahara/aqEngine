#pragma once
#include "Util/SimpleJson.h"
#include <cstdint>
#include <string>
#include <vector>


namespace editor
{
	/**
	 * 参照ノードの仮想の子の道筋(エディタ E12b)。参照ノードの解決結果の根から、子の名前を順に並べたもの。空なら参照ノードそのもの
	 */
	using OverrideChildPath = std::vector<std::string>;




	/**
	 * 参照ノードの override の JSON の変換(エディタ E12a / E12b)。
	 * ImGui にも編集モデルにも依らない純粋な関数の集まり。overrides は { name, components, addedComponents,
	 * removedComponents, children, removedChildren } の形(PrefabSerializer の ApplyPatch が読む形)。
	 * 変換の関数は、変えるものが無い(対象が無い・すでにその状態)ときは false を返し、overrides を変えない。
	 * キーを消して空になったオブジェクト・配列は、キーごと消す(書き出しに空の項目を残さない)
	 */
	class OverrideEdit final
	{
	public:
		/** overrides のキー */
		static constexpr const char* KEY_COMPONENTS         = "components";
		static constexpr const char* KEY_ADDED_COMPONENTS   = "addedComponents";
		static constexpr const char* KEY_REMOVED_COMPONENTS = "removedComponents";
		static constexpr const char* KEY_CHILDREN           = "children";
		static constexpr const char* KEY_REMOVED_CHILDREN   = "removedChildren";
		static constexpr const char* KEY_NAME               = "name";
		static constexpr const char* KEY_PREFAB             = "prefab";
		static constexpr const char* KEY_OVERRIDES          = "overrides";

		/** 足す子の既定の名前(兄弟と重なれば "_1" から順に番号を付ける) */
		static constexpr const char* DEFAULT_CHILD_NAME = "Node";


	public:
		/** コンポーネントの見出しの印 */
		enum class ComponentMark : uint8_t
		{
			None,         // override に書かれていない
			Overridden,   // 基準にある型で、components か addedComponents に書かれている
			Added,        // 基準に無く、override だけにある型(足した型)
		};


	public:
		/**
		 * 印の判定。「保存される override に書かれているか」で決め、値が基準と同じかどうかは見ない
		 */

		/** typeName の key が override されているか(components.<型>.<キー> がある、または addedComponents.<型> がある) */
		static bool IsFieldOverridden(const aq::util::JsonValue& overrides, const std::string& typeName, const std::string& key);

		/** typeName が components か addedComponents に書かれているか */
		static bool IsComponentOverridden(const aq::util::JsonValue& overrides, const std::string& typeName);

		/** typeName が addedComponents にあるか(型ごとの置き換えなので、フィールド単位の Revert は出さない) */
		static bool IsInAddedComponents(const aq::util::JsonValue& overrides, const std::string& typeName);

		/** typeName が removedComponents にあるか */
		static bool IsRemoved(const aq::util::JsonValue& overrides, const std::string& typeName);

		/** 見出しの印。inBase は基準(この参照ノードの override を当てる前の解決結果)にその型があるか */
		static ComponentMark GetComponentMark(const aq::util::JsonValue& overrides, const std::string& typeName, const bool inBase);

		/** components.<型> に書かれているキー(名前順。addedComponents の型でも components の分だけを返す) */
		static std::vector<std::string> GetOverriddenKeys(const aq::util::JsonValue& overrides, const std::string& typeName);

		/** removedComponents の型名(並びのまま。文字列でない要素は除く) */
		static std::vector<std::string> GetRemovedComponents(const aq::util::JsonValue& overrides);


	public:
		/**
		 * 値の書き込み。fields は { key: value, ... }(2 つ以上のキーを 1 回で書ける)。
		 * その型が addedComponents にあれば addedComponents.<型>.<キー>(型ごとの置き換えなので components に書いても効かない)、
		 * 無ければ components.<型>.<キー> に書く。fields がオブジェクトでない・空・その型が removedComponents にあるなら false
		 */
		static bool SetField(aq::util::JsonValue& overrides, const std::string& typeName, const aq::util::JsonValue& fields);

		/** 1 つのキーだけを書く SetField */
		static bool SetField(aq::util::JsonValue& overrides, const std::string& typeName, const std::string& key,
		                     const aq::util::JsonValue& value);


	public:
		/**
		 * 元に戻す
		 */

		/**
		 * フィールドの Revert: components.<型>.<キー> を消す(型のキーが空になったら components.<型> も、
		 * components が空になったら components も消す)。addedComponents の型は false(コンポーネント単位で戻す)
		 */
		static bool RevertField(aq::util::JsonValue& overrides, const std::string& typeName, const std::string& key);

		/** コンポーネントの Revert: components.<型> と addedComponents.<型> を消す。基準に無い型なら、それで型が消える */
		static bool RevertComponent(aq::util::JsonValue& overrides, const std::string& typeName);

		/** 参照ノードの Revert All: components / addedComponents / removedComponents を消す。name・children・removedChildren は残す */
		static bool RevertAll(aq::util::JsonValue& overrides);


	public:
		/**
		 * コンポーネントの追加・削除・復元
		 */

		/**
		 * Add Component: components.<型> に defaultJson(その型の既定値を serializePtr した全フィールド)を書く。
		 * 同じ型が addedComponents に残っていれば消す(後から当たって上書きするため)。
		 * removedComponents にある型は false(同じ patch で消して作り直すことはできないので、先に復元する)
		 */
		static bool AddComponent(aq::util::JsonValue& overrides, const std::string& typeName, const aq::util::JsonValue& defaultJson);

		/**
		 * Remove Component: inBase(基準にある型)なら removedComponents に足し、components.<型> / addedComponents.<型> を消す。
		 * 基準に無い(足した)型なら components.<型> / addedComponents.<型> を消すだけ(無ければ false)
		 */
		static bool RemoveComponent(aq::util::JsonValue& overrides, const std::string& typeName, const bool inBase);

		/** Restore: removedComponents から typeName を外す(空になったらキーごと消す)。無ければ false */
		static bool RestoreComponent(aq::util::JsonValue& overrides, const std::string& typeName);


	public:
		/**
		 * 仮想の子(エディタ E12b)。
		 * 子は「道筋」で指す。道筋の各段は、override の項目の種類で 2 つに分かれる:
		 *  - 基準にある子(Patch): overrides.children の、名前が同じ項目(無ければ { name } で作る)が patch になる。
		 *    書き方は根と同じ(components / addedComponents / removedComponents / children / removedChildren)。
		 *  - override で足した子(Added): 項目そのものが子の実体({ name, components, children } の形)。
		 *    その子の子は項目の children の要素(これも実体)。
		 * 項目の解決後の名前は、overrides.name があればそれ、無ければ name(ResolveNode が外側の name の後に overrides.name を当てるため)。
		 * 基準の木(baseRoot)は LevelEditModel::ResolveReferenceBase の値、解決結果の木(resolvedRoot)は ResolveReferenceTree の値
		 */

		/** 道筋の先の子の状態 */
		struct ChildState
		{
			bool                found       = false;   // 解決結果の木に道筋の子がある
			bool                isAdded     = false;   // override で足した子(またはその子孫)。値は項目の components へ直接書く
			bool                readOnly    = false;   // 値・コンポーネント・子の編集をさせない
			bool                canDelete   = false;   // Delete を出す(読み取り専用でも、足した参照の子そのものは消せる)
			bool                canAddChild = false;   // Add Child を出す
			std::string         readOnlyReason;        // 読み取り専用の理由(英語。インスペクターに出す)
			aq::util::JsonValue patch;                 // Patch: その子の patch の項目(無ければ { name }。根なら overrides)/ Added: 項目そのもの
			aq::util::JsonValue baseNode;              // Patch: 基準の木のその子 / Added: Null
			aq::util::JsonValue resolvedNode;          // 解決結果の木のその子
		};

		/** 項目の解決後の名前(overrides.name があればそれ、無ければ name) */
		static std::string ResolvedItemName(const aq::util::JsonValue& item);

		/** 解決結果のノードの子のうち、名前が name のものの数(2 以上なら同名の兄弟がある) */
		static size_t CountChildrenNamed(const aq::util::JsonValue& resolvedNode, const std::string& name);

		/** 解決結果の木で道筋をたどった子(同名の兄弟があれば先頭)。無ければ nullptr */
		static const aq::util::JsonValue* FindResolvedNode(const aq::util::JsonValue& resolvedRoot, const OverrideChildPath& path);

		/**
		 * 道筋の先の子の状態。同名の兄弟がある子とその子孫は読み取り専用で Delete も出さない。
		 * override で足した子が参照(prefab)か空でない overrides を持つときは、その子とその子孫を読み取り専用にし、
		 * その足した子そのものにだけ Delete を出す
		 */
		static ChildState GetChildState(const aq::util::JsonValue& overrides, const aq::util::JsonValue& baseRoot,
		                                const aq::util::JsonValue& resolvedRoot, const OverrideChildPath& path);

		/** 子の Removed children(Patch の項目の removedChildren。Added なら空) */
		static std::vector<std::string> GetRemovedChildren(const ChildState& state);

		/**
		 * parentPath の子として足すときの空いている名前(baseName、重なれば baseName_1 から順に)。
		 * 兄弟(基準の子・removedChildren・override の項目の名前と解決後の名前)と重ならない。道筋をたどれなければ空
		 */
		static std::string FindFreeChildName(const aq::util::JsonValue& overrides, const aq::util::JsonValue& baseRoot,
		                                     const OverrideChildPath& parentPath, const std::string& baseName = DEFAULT_CHILD_NAME);


	public:
		/**
		 * 仮想の子の変換(エディタ E12b)。path が空なら根(参照ノードそのもの)への操作で、根の関数と同じ結果になる。
		 * Patch の子は根と同じ規則をその項目に当て、項目が空(name だけ)になったら項目ごと消す(親の項目も空になれば消す)。
		 * Added の子は項目の components を直接書く(フィールド・コンポーネントの Revert と Restore は無い)。
		 * 足した子が参照か空でない overrides を持つとき、その子孫には何もできない(false)
		 */

		/** 値の書き込み(fields は { key: value, ... }) */
		static bool SetChildField(aq::util::JsonValue& overrides, const aq::util::JsonValue& baseRoot, const OverrideChildPath& path,
		                          const std::string& typeName, const aq::util::JsonValue& fields);

		/** フィールドの Revert(Patch だけ) */
		static bool RevertChildField(aq::util::JsonValue& overrides, const aq::util::JsonValue& baseRoot, const OverrideChildPath& path,
		                             const std::string& typeName, const std::string& key);

		/** コンポーネントの Revert(Patch だけ) */
		static bool RevertChildComponent(aq::util::JsonValue& overrides, const aq::util::JsonValue& baseRoot, const OverrideChildPath& path,
		                                 const std::string& typeName);

		/** Add Component(Patch は根と同じ。Added は項目の components に既定値を書く。すでにあれば false) */
		static bool AddChildComponent(aq::util::JsonValue& overrides, const aq::util::JsonValue& baseRoot, const OverrideChildPath& path,
		                              const std::string& typeName, const aq::util::JsonValue& defaultJson);

		/** Remove Component(Patch は基準の木のその子にある型かで根と同じ規則。Added は項目の components から消す) */
		static bool RemoveChildComponent(aq::util::JsonValue& overrides, const aq::util::JsonValue& baseRoot, const OverrideChildPath& path,
		                                 const std::string& typeName);

		/** Restore Component(Patch だけ) */
		static bool RestoreChildComponent(aq::util::JsonValue& overrides, const aq::util::JsonValue& baseRoot, const OverrideChildPath& path,
		                                  const std::string& typeName);

		/**
		 * 子を足す: parentPath の子として { name: 空いている名前, components: { Transform: transformJson } } を足す
		 * (Patch の親は項目の children、Added の親は項目の children)。足した名前を outName へ返す
		 */
		static bool AddChild(aq::util::JsonValue& overrides, const aq::util::JsonValue& baseRoot, const OverrideChildPath& parentPath,
		                     const aq::util::JsonValue& transformJson, std::string* outName = nullptr);

		/**
		 * 子を消す: 基準にある子なら親の項目の removedChildren に名前を足し、children のその名前の項目を消す。
		 * override で足した子なら、その項目(解決後の名前で探す)を消すだけ。path が空・消し済みなら false
		 */
		static bool DeleteChild(aq::util::JsonValue& overrides, const aq::util::JsonValue& baseRoot, const OverrideChildPath& path);

		/** 子を戻す: parentPath の項目の removedChildren から name を外す(空になったらキーごと消す)。無ければ false */
		static bool RestoreChild(aq::util::JsonValue& overrides, const aq::util::JsonValue& baseRoot, const OverrideChildPath& parentPath,
		                         const std::string& name);
	};
}
