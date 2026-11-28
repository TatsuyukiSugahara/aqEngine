#pragma once
#include "IEditorCommand.h"
#include "Util/SimpleJson.h"
#include <cstdint>
#include <functional>
#include <string>


namespace editor
{
	/**
	 * 参照ノードの override の JSON を変換して丸ごと差し替えるコマンド(エディタ E12a)。
	 * 参照ノードへの操作(値の編集・元に戻す・コンポーネントの追加と削除と復元)はすべてこれで行う。
	 * Execute のたびに今の JSON を LevelEditModel::GetReferenceOverrides で取り(= 取り消し用の変更前)、
	 * その写しに変換を当てたものを SetReferenceOverrides する。変換を実行の時点の JSON に当てるので、
	 * 同じフレームに先に積まれたコマンドの結果を古い値で上書きしない。Undo は変更前の JSON をそのまま戻す
	 */
	class SetOverridesCommand final : public IEditorCommand
	{
	public:
		/** override の JSON を書き換える変換(値を写して持つ)。対象が無いなどで変えられなければ false */
		using TransformFn = std::function<bool(aq::util::JsonValue&)>;

		/** 操作ごとの名前(履歴とログに出す) */
		static constexpr const char* NAME_SET_FIELD         = "Set Field";
		static constexpr const char* NAME_REVERT_OVERRIDE   = "Revert Override";
		static constexpr const char* NAME_ADD_COMPONENT     = "Add Component";
		static constexpr const char* NAME_REMOVE_COMPONENT  = "Remove Component";
		static constexpr const char* NAME_RESTORE_COMPONENT = "Restore Component";
		static constexpr const char* NAME_ADD_CHILD         = "Add Child";
		static constexpr const char* NAME_DELETE_CHILD      = "Delete Child";
		static constexpr const char* NAME_RESTORE_CHILD     = "Restore Child";


	private:
		/** 対象の参照ノード */
		uint32_t nodeId_;

		/** 当てる変換 */
		TransformFn transform_;

		/** 履歴とログに出す名前 */
		std::string name_;

		/** 実行の直前の override(Execute で取り直す) */
		aq::util::JsonValue before_;


	public:
		SetOverridesCommand(const uint32_t nodeId, TransformFn transform, const std::string& name);

		bool        Execute(aq::level::LevelEditModel& model) override;
		bool        Undo(aq::level::LevelEditModel& model) override;
		const char* GetName() const override { return name_.c_str(); }
	};
}
