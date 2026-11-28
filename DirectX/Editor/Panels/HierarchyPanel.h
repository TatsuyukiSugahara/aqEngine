#pragma once
#include "ECS/PrefabEditNodeOps.h"
#include "Util/SimpleJson.h"
#include "../EditorContext.h"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>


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
	 * ヒエラルキー(編集中の Level のノードの木)。
	 * モデルは const で読むだけで、ツリーの操作要求は同じフレームのうちにノード ID に直してコマンドとして積む。
	 * 参照ノードの下には、解決結果の子を仮想の子として灰色で出す(ドラッグできない。エディタ E12b)
	 */
	class HierarchyPanel
	{
	private:
		using NodeList = std::vector<std::unique_ptr<aq::ecs::PrefabEditNode>>;
		using PathList = std::vector<std::string>;

		/** 仮想の子への操作要求の種類(エディタ E12b) */
		enum class VirtualOpKind : uint8_t
		{
			Select,     // 仮想の子を選ぶ
			AddChild,   // path の子として override で子を足す(path が空なら参照ノードの子)
			Delete,     // path の子を消す
		};

		/** 仮想の子への操作要求(参照ノードの ID と道筋で指すので、フレームをまたいでも有効) */
		struct VirtualOp
		{
			VirtualOpKind kind   = VirtualOpKind::Select;
			uint32_t      nodeId = 0;
			PathList      path;
		};


	public:
		/** ウィンドウ名。ドッキング配置は editor_layout.ini にこの名前で保存される */
		static constexpr const char* WINDOW_NAME = "Hierarchy";


	public:
		/** ウィンドウを描く。Edit 以外では編集モデルの木を出さない */
		void Draw(EditorContext& context);


	private:
		/** 編集モデルの木(Level 名の見出し、トップレベルの entities、1 段目の subLevel) */
		void DrawModel(EditorContext& context, const aq::level::LevelEditModel& model);

		/**
		 * ルート列の見出し。ドロップ先(その列の末尾へ移す)と、右クリック / "+" の Create Entity を持つ
		 * @param subLevelIndex -1 = トップレベルの entities、0 以上 = その添字のインライン subLevel
		 */
		void DrawRootHeader(EditorContext& context, const aq::level::LevelEditModel& model, const char* label, const int subLevelIndex);

		/** ルート列の木を描き、操作要求を ops / virtualOps へ足す */
		void DrawNodeList(EditorContext& context, const NodeList& list, const aq::ecs::PrefabTreeDrawOptions& options,
		                  std::vector<aq::ecs::PrefabNodeOp>& ops, std::vector<VirtualOp>& virtualOps);

		/**
		 * ノード 1 つとその子孫を描く(PrefabNodeDrawTree と同じ描き方と操作要求)。
		 * 参照ノードは右クリックの Add Child を override の子の追加にし、開くと仮想の子を出す
		 */
		void DrawNodeTree(EditorContext& context, const aq::ecs::PrefabEditNode* node, const aq::ecs::PrefabTreeDrawOptions& options,
		                  const int depth, std::vector<aq::ecs::PrefabNodeOp>& ops, std::vector<VirtualOp>& virtualOps);

		/** 解決結果のノード resolvedNode の子を仮想の子として描く(parentPath はそのノードの道筋) */
		void DrawVirtualChildren(EditorContext& context, const uint32_t nodeId, const EditorContext::ReferenceTree& tree,
		                         const aq::util::JsonValue& resolvedNode, const PathList& parentPath, const int depth,
		                         std::vector<VirtualOp>& virtualOps);


	private:
		/** ツリーの操作要求をノード ID に直し、選択の更新かコマンドにする(要求のポインタはこのフレームのうちだけ有効) */
		static void ApplyTreeOps(EditorContext& context, const std::vector<aq::ecs::PrefabNodeOp>& ops);

		/** 仮想の子への操作要求を、選択の更新か SetOverridesCommand にする */
		static void ApplyVirtualOps(EditorContext& context, const std::vector<VirtualOp>& virtualOps);

		/**
		 * parent の子の末尾に、assetPath の Prefab の参照ノードを作るコマンドを積む
		 * @param parentNodeId 親のノード ID(0 ならルート列。そのとき subLevelIndex の列)
		 */
		static void SubmitCreateReference(EditorContext& context, const aq::level::LevelEditModel& model,
		                                  const uint32_t parentNodeId, const int subLevelIndex, const std::string& assetPath);

		/** ルート列の末尾に新しい実体ノードを作るコマンドを積む */
		static void SubmitCreateAtRoot(EditorContext& context, const int subLevelIndex);
	};
}
