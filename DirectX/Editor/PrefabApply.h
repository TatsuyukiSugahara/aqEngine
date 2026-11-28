#pragma once
#include "Util/SimpleJson.h"
#include <cstdint>
#include <string>


namespace aq
{
	namespace level
	{
		class LevelEditModel;
	}
}


namespace editor
{
	/**
	 * 参照ノードの根のコンポーネントの override を、参照先の Prefab のファイルへ書く(エディタ E12c の Apply to Prefab)。
	 * ImGui に依らない。子の override は書かない。
	 * 書くのは、Level の基準ディレクトリと prefab を結合した論理パスを ResolveExistingResourcePath で直した実際のパスだけ
	 * (読む関数は候補を探して読むが、書く関数は渡されたパスへそのまま書くため)。
	 * ファイルは編集モデルを通さずに生の JSON と先頭のコメントで読み書きするので、読めない型や子は壊れない
	 */
	class PrefabApply final
	{
	public:
		/** 適用できるかの判定 */
		struct Target
		{
			bool        canApply = false;
			std::string reason;        // 適用できない理由(英語。ツールチップとステータスに出す)
			std::string logicalPath;   // 基準ディレクトリと prefab を結合したパス
			std::string realPath;      // 実際のファイルのパス(見つからなければ空)
		};


	public:
		/**
		 * nodeId の参照ノードを適用できるか。参照ノードで、直接の参照先のファイルが見つかり、
		 * その根が実体ノード(prefab を持たない)で、根に空でない overrides が無いときだけ適用できる。
		 * ファイルを読むので、毎フレームは呼ばない
		 */
		static Target CheckTarget(const aq::level::LevelEditModel& model, const uint32_t nodeId);

		/**
		 * Prefab の根(生の JSON)の components へ、override の根のコンポーネントを当てる
		 * (PrefabSerializer の解決と同じ規則: removedComponents の型を消し、components を Merge し、addedComponents を型ごとに置き換える。
		 * removedComponents の型は components / addedComponents にあっても当てない)。prefabRoot がオブジェクトでなければ false
		 */
		static bool ApplyOverridesToRoot(aq::util::JsonValue& prefabRoot, const aq::util::JsonValue& overrides);

		/** override から根のコンポーネントの override(components / addedComponents / removedComponents)を除いたもの。name・children・removedChildren は残す */
		static aq::util::JsonValue StripRootComponentOverrides(const aq::util::JsonValue& overrides);

		/**
		 * 適用する。CheckTarget が通れば、実際のパスの生の JSON と先頭のコメントを読み、ApplyOverridesToRoot を当てて
		 * JsonSerializer::WriteFileAtomic で書き、書けたら参照ノードの override を StripRootComponentOverrides の値にする
		 * (SetReferenceOverrides。コマンドにしない)。失敗したら false で error に理由(英語)を入れ、ファイルもモデルも変えない。
		 * 履歴を消すこと・版番号を進めることは呼び出し側(EditorContext)が行う
		 */
		static bool Apply(aq::level::LevelEditModel& model, const uint32_t nodeId, std::string& outRealPath, std::string& error);
	};
}
