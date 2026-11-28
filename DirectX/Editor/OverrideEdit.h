#pragma once
#include "Util/SimpleJson.h"
#include <cstdint>
#include <string>
#include <vector>


namespace editor
{
	/**
	 * 参照ノードの override の JSON の変換(エディタ E12a)。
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
	};
}
