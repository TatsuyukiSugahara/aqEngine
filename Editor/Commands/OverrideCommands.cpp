#include "aq.h"
#include "OverrideCommands.h"
#include "Level/LevelEditModel.h"
#include <utility>


namespace editor
{
	SetOverridesCommand::SetOverridesCommand(const uint32_t nodeId, TransformFn transform, const std::string& name)
		: nodeId_(nodeId)
		, transform_(std::move(transform))
		, name_(name)
	{
	}


	bool SetOverridesCommand::Execute(aq::level::LevelEditModel& model)
	{
		// 変更前は積んだ時点ではなく実行の時点のモデルから取る(同じフレームの先の操作の結果に変換を当てる)
		before_ = aq::util::JsonValue();
		if (!model.GetReferenceOverrides(nodeId_, before_)) return false;
		if (!transform_) return false;

		// 写しに当てる。変換が false(対象が無いなど)ならモデルを変えない
		aq::util::JsonValue after = before_;
		if (!transform_(after)) return false;
		return model.SetReferenceOverrides(nodeId_, after);
	}


	bool SetOverridesCommand::Undo(aq::level::LevelEditModel& model)
	{
		// 操作の前の JSON をそのまま戻す(付け替えの状態をモデルに持たないので、これで元に戻る)
		return model.SetReferenceOverrides(nodeId_, before_);
	}
}
