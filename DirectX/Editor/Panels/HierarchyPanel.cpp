#include "stdafx.h"
#include "HierarchyPanel.h"
#include "../EditorContext.h"
#include "../Commands/NodeCommands.h"
#include "../Commands/OverrideCommands.h"
#include "../OverrideEdit.h"
#include "../PrefabAuthoring.h"
#include "Core/AppHost.h"
#include "Editor/AssetDragDrop.h"
#include "ECS/ComponentRegistry.h"
#include "ECS/SceneHierarchySystem.h"
#include "Level/LevelEditModel.h"
#include "Resource/AssetManifest.h"
#include <imgui/imgui.h>
#include <string>


namespace editor
{
	namespace
	{
		/** 新しく作る実体ノードの名前 */
		static constexpr const char* NEW_ENTITY_NAME = "Entity";

		/** 木をたどる深さの上限(PrefabNodeDrawTree と同じ) */
		static constexpr int MAX_TREE_DEPTH = 64;

		/** override で足す子に付ける Transform の型名 */
		static constexpr const char* TRANSFORM_TYPE_NAME = "Transform";


		/** target が node 自身か、その子孫か(自分と子孫の下へは移さない) */
		bool IsSelfOrDescendant(const aq::ecs::PrefabEditNode* target, const aq::ecs::PrefabEditNode* node)
		{
			if (target == nullptr) return false;
			if (target == node) return true;
			for (const auto& child : target->children) {
				if (IsSelfOrDescendant(child.get(), node)) return true;
			}
			return false;
		}


		/** Transform の既定値の JSON(override で足す子に書く。登録されていなければ空のオブジェクト) */
		aq::util::JsonValue DefaultTransformJson()
		{
			const aq::ecs::ComponentRegistry& registry = aq::ecs::ComponentRegistry::Get();
			const aq::ecs::ComponentMeta*     meta     = registry.Find(TRANSFORM_TYPE_NAME);
			aq::util::JsonValue               json     = aq::util::JsonValue::MakeObject();
			if (meta != nullptr && meta->serializePtr) {
				aq::ecs::AlignedStorage storage(registry.TypeOf(TRANSFORM_TYPE_NAME));
				meta->serializePtr(storage.Get(), json);
			}
			return json;
		}
	}


	void HierarchyPanel::Draw(EditorContext& context)
	{
		if (ImGui::Begin(WINDOW_NAME)) {
			const aq::level::LevelEditModel* model = context.GetModel();
			// ImGui のフォントは ASCII のみを読み込んでいるので英語で出す
			if (aq::AppHost::Get().GetRunMode() != aq::RunMode::Edit) {
				// 再生中は実行中のワールドを出す。編集モデルの木は出さない。構造の変更は出さない
				ImGui::TextUnformatted("Playing: changes are not saved");
#ifdef AQ_DEBUG_IMGUI
				if (aq::ecs::SceneHierarchySystem::IsAvailable()) {
					aq::ecs::SceneHierarchySystem::Get().DrawHierarchyContents(false);
				}
#endif
			} else if (model == nullptr) {
				ImGui::TextUnformatted("Level editor is not available");
			} else {
				DrawModel(context, *model);
			}
		}
		ImGui::End();
	}


	void HierarchyPanel::DrawModel(EditorContext& context, const aq::level::LevelEditModel& model)
	{
		aq::ecs::PrefabTreeDrawOptions options;
		// 仮想の子を選んでいるときは、親の参照ノードを選択の色にしない(仮想の子のほうを強調する)
		options.selected      = (context.GetSelectedId() != 0 && !context.IsVirtualChildSelected()) ? model.FindNode(context.GetSelectedId()) : nullptr;
		options.root          = nullptr;   // どのノードも削除できる(ルート列の要素も消してよい)
		options.enableMove    = true;
		options.allowRefChild = false;     // 参照ノードの下には作らない・移さない(override の編集は別に作る)
		options.markReference = true;
		options.acceptPrefabDrop = true;   // コンテンツブラウザの Prefab を落とすと、そのノードの子の末尾に参照ノードを作る

		std::vector<aq::ecs::PrefabNodeOp> ops;
		std::vector<VirtualOp>             virtualOps;

		// トップレベルの entities
		ImGui::PushID("TopLevel");
		DrawRootHeader(context, model, model.GetName().c_str(), -1);
		DrawNodeList(context, model.GetEntities(), options, ops, virtualOps);
		ImGui::PopID();

		// 1 段目の subLevel。インラインはその entities の木、ファイル参照はパスだけを無効表示する
		const std::vector<aq::level::SubLevelEdit>& subLevels = model.GetSubLevels();
		if (!subLevels.empty()) {
			ImGui::Spacing();
			ImGui::SeparatorText("Sub Levels");
			for (size_t i = 0; i < subLevels.size(); ++i) {
				const aq::level::SubLevelEdit& subLevel = subLevels[i];
				ImGui::PushID(static_cast<int>(i));
				if (subLevel.isInline) {
					DrawRootHeader(context, model, subLevel.name.c_str(), static_cast<int>(i));
					DrawNodeList(context, subLevel.entities, options, ops, virtualOps);
				} else {
					ImGui::TextDisabled("%s (file)", subLevel.path.c_str());
				}
				ImGui::PopID();
			}
		}

		// 要求のポインタは次にモデルが変わるまでしか有効でないので、このフレームのうちに ID に直す
		ApplyTreeOps(context, ops);
		ApplyVirtualOps(context, virtualOps);
	}


	void HierarchyPanel::DrawRootHeader(EditorContext& context, const aq::level::LevelEditModel& model, const char* label,
	                                    const int subLevelIndex)
	{
		// 横の "+" の分だけ幅を空ける
		const ImGuiStyle& style = ImGui::GetStyle();
		const float buttonWidth = ImGui::CalcTextSize("+").x + style.FramePadding.x * 2.0f;
		const float headerWidth = std::max(ImGui::GetContentRegionAvail().x - buttonWidth - style.ItemSpacing.x, 1.0f);

		// 名前が空でも ID が決まるように、見えない接尾辞を付ける
		const std::string headerLabel = std::string(label) + "##RootHeader";
		ImGui::Selectable(headerLabel.c_str(), false, ImGuiSelectableFlags_None, ImVec2(headerWidth, 0.0f));

		// 見出しへ落としたノードは、その列の末尾へ移す
		if (ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(aq::ecs::PREFAB_NODE_DRAG_PAYLOAD)) {
				if (payload->DataSize == static_cast<int>(sizeof(const aq::ecs::PrefabEditNode*))) {
					// 荷物はドラッグを始めたフレームのポインタなので、今のモデルにあるノードかを確かめてから読む
					const aq::ecs::PrefabEditNode* node = *static_cast<const aq::ecs::PrefabEditNode* const*>(payload->Data);
					if (EditorContext::ContainsNode(model, node) && node->editId != 0) {
						NodeParent parent;
						parent.nodeId        = 0;
						parent.subLevelIndex = subLevelIndex;
						context.Submit(std::make_unique<MoveNodeCommand>(node->editId, parent, NODE_INDEX_APPEND));
					}
				}
			}
			// コンテンツブラウザの Prefab は、その列の末尾に参照ノードとして作る
			std::string assetPath;
			if (aq::editor::AcceptAssetDragPayload(aq::ecs::AssetKind::Prefab, assetPath)) {
				SubmitCreateReference(context, model, 0, subLevelIndex, assetPath);
			}
			ImGui::EndDragDropTarget();
		}

		if (ImGui::BeginPopupContextItem("RootHeaderContext")) {
			if (ImGui::MenuItem("Create Entity")) {
				SubmitCreateAtRoot(context, subLevelIndex);
			}
			ImGui::EndPopup();
		}

		ImGui::SameLine();
		if (ImGui::SmallButton("+")) {
			SubmitCreateAtRoot(context, subLevelIndex);
		}
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("Create Entity");
		}
	}


	void HierarchyPanel::DrawNodeList(EditorContext& context, const NodeList& list, const aq::ecs::PrefabTreeDrawOptions& options,
	                                  std::vector<aq::ecs::PrefabNodeOp>& ops, std::vector<VirtualOp>& virtualOps)
	{
		for (const std::unique_ptr<aq::ecs::PrefabEditNode>& node : list) {
			DrawNodeTree(context, node.get(), options, 0, ops, virtualOps);
		}
	}


	void HierarchyPanel::DrawNodeTree(EditorContext& context, const aq::ecs::PrefabEditNode* node, const aq::ecs::PrefabTreeDrawOptions& options,
	                                  const int depth, std::vector<aq::ecs::PrefabNodeOp>& ops, std::vector<VirtualOp>& virtualOps)
	{
		// 描き方と操作要求は PrefabNodeDrawTree(Game.exe の Level / Prefab エディタと共有)と同じにする。
		// エンジンの関数には参照ノードの下へ描く口が無いので、Editor ではここで描き、参照ノードの下に仮想の子を足す
		if (node == nullptr || depth >= MAX_TREE_DEPTH) return;

		// 要求のポインタは非 const(呼び出し側が同じフレームで ID に直すため)。ここでは書き換えない
		aq::ecs::PrefabEditNode* mutableNode = const_cast<aq::ecs::PrefabEditNode*>(node);
		const bool               isRef       = !node->prefabRef.empty();

		// 参照ノードの仮想の子の木(版番号が変わったときだけ解決する。ファイルを毎フレーム読まない)
		const EditorContext::ReferenceTree* tree = isRef ? context.GetReferenceTree(node->editId) : nullptr;
		const bool hasVirtualChildren = (tree != nullptr) && tree->ok && tree->resolved["children"].Size() > 0;

		ImGui::PushID(node);

		ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow
		                         | ImGuiTreeNodeFlags_SpanAvailWidth
		                         | ImGuiTreeNodeFlags_DefaultOpen;
		if (options.selected == node)                    { flags |= ImGuiTreeNodeFlags_Selected; }
		if (node->children.empty() && !hasVirtualChildren) { flags |= ImGuiTreeNodeFlags_Leaf; }

		const char* mark   = (options.markReference && isRef) ? " [prefab]" : "";
		const bool  opened = ImGui::TreeNodeEx("##node", flags, "%s%s", node->name.c_str(), mark);
		if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
			ops.push_back(aq::ecs::PrefabNodeOp{ aq::ecs::PrefabNodeOpKind::Select, mutableNode, nullptr });
		}

		// ドラッグアンドドロップ: ノードを別のノードの子の末尾へ移す要求を返す
		if (options.enableMove) {
			if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_None)) {
				ImGui::SetDragDropPayload(aq::ecs::PREFAB_NODE_DRAG_PAYLOAD, &node, sizeof(node));
				ImGui::TextUnformatted(node->name.c_str());
				ImGui::EndDragDropSource();
			}
		}
		// ドロップ先(ImGui は 1 項目に 1 回の BeginDragDropTarget なので、ノードと Prefab の荷物を同じ中で扱う)
		if ((options.enableMove || options.acceptPrefabDrop) && ImGui::BeginDragDropTarget()) {
			if (options.enableMove) {
				const ImGuiPayload* peek = ImGui::GetDragDropPayload();
				bool acceptable = peek && peek->IsDataType(aq::ecs::PREFAB_NODE_DRAG_PAYLOAD) && peek->DataSize == sizeof(node);
				if (acceptable) {
					const aq::ecs::PrefabEditNode* dragged = *static_cast<const aq::ecs::PrefabEditNode* const*>(peek->Data);
					if (IsSelfOrDescendant(dragged, node))      { acceptable = false; }   // 自分と子孫の下へは移さない
					if (isRef && !options.allowRefChild)        { acceptable = false; }
				}
				if (acceptable) {
					if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(aq::ecs::PREFAB_NODE_DRAG_PAYLOAD)) {
						aq::ecs::PrefabEditNode* dragged = *static_cast<aq::ecs::PrefabEditNode* const*>(payload->Data);
						ops.push_back(aq::ecs::PrefabNodeOp{ aq::ecs::PrefabNodeOpKind::Move, dragged, mutableNode });
					}
				}
			}
			if (options.acceptPrefabDrop && (!isRef || options.allowRefChild)) {
				std::string assetPath;
				if (aq::editor::AcceptAssetDragPayload(aq::ecs::AssetKind::Prefab, assetPath)) {
					aq::ecs::PrefabNodeOp op{ aq::ecs::PrefabNodeOpKind::DropPrefab, mutableNode, nullptr };
					op.assetPath = std::move(assetPath);
					ops.push_back(std::move(op));
				}
			}
			ImGui::EndDragDropTarget();
		}

		// 右クリック: 子追加 / 削除(どちらも要求を返すだけ)。
		// 参照ノードの Add Child は override の子の追加(参照先の子として足す。エディタ E12b)
		if (ImGui::BeginPopupContextItem()) {
			if ((!isRef || options.allowRefChild) && ImGui::MenuItem("Add Child")) {
				ops.push_back(aq::ecs::PrefabNodeOp{ aq::ecs::PrefabNodeOpKind::AddChild, mutableNode, nullptr });
			}
			if (isRef && !options.allowRefChild && tree != nullptr && tree->ok) {
				const OverrideEdit::ChildState state = OverrideEdit::GetChildState(tree->overrides, tree->base, tree->resolved, PathList());
				if (ImGui::MenuItem("Add Child", nullptr, false, state.canAddChild)) {
					virtualOps.push_back(VirtualOp{ VirtualOpKind::AddChild, node->editId, PathList() });
				}
			}
			if (node != options.root && ImGui::MenuItem("Delete")) {
				ops.push_back(aq::ecs::PrefabNodeOp{ aq::ecs::PrefabNodeOpKind::Delete, mutableNode, nullptr });
			}
			ImGui::EndPopup();
		}

		if (opened) {
			for (const auto& child : node->children) {
				DrawNodeTree(context, child.get(), options, depth + 1, ops, virtualOps);
			}
			if (hasVirtualChildren) {
				DrawVirtualChildren(context, node->editId, *tree, tree->resolved, PathList(), depth + 1, virtualOps);
			}
			ImGui::TreePop();
		}

		ImGui::PopID();
	}


	void HierarchyPanel::DrawVirtualChildren(EditorContext& context, const uint32_t nodeId, const EditorContext::ReferenceTree& tree,
	                                         const aq::util::JsonValue& resolvedNode, const PathList& parentPath, const int depth,
	                                         std::vector<VirtualOp>& virtualOps)
	{
		if (depth >= MAX_TREE_DEPTH) return;

		const aq::util::JsonValue& children = resolvedNode["children"];
		for (size_t i = 0; i < children.Size(); ++i) {
			const aq::util::JsonValue& child = children[i];
			const std::string          name  = child["name"].IsString() ? child["name"].AsString() : std::string();
			PathList path = parentPath;
			path.push_back(name);

			// 同名の兄弟がある子は名前で一意に指せないので、印を付ける(インスペクターでは読み取り専用)
			const bool isDuplicate = OverrideEdit::CountChildrenNamed(resolvedNode, name) > 1;
			const bool isSelected  = context.IsVirtualChildSelected() && context.GetSelectedId() == nodeId
			                      && context.GetSelectedChildPath() == path;

			ImGui::PushID(static_cast<int>(i));
			ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow
			                         | ImGuiTreeNodeFlags_SpanAvailWidth
			                         | ImGuiTreeNodeFlags_DefaultOpen;
			if (isSelected)                     { flags |= ImGuiTreeNodeFlags_Selected; }
			if (child["children"].Size() == 0) { flags |= ImGuiTreeNodeFlags_Leaf; }

			// 仮想の子は灰色で出す。ドラッグの元にも先にもしない
			ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
			const bool opened = ImGui::TreeNodeEx("##virtual", flags, "%s%s", name.c_str(), isDuplicate ? " [dup]" : "");
			ImGui::PopStyleColor();
			if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
				virtualOps.push_back(VirtualOp{ VirtualOpKind::Select, nodeId, path });
			}

			// 右クリック: Add Child / Delete(読み取り専用の子では出せるものだけを有効にする)
			if (ImGui::BeginPopupContextItem()) {
				const OverrideEdit::ChildState state = OverrideEdit::GetChildState(tree.overrides, tree.base, tree.resolved, path);
				if (ImGui::MenuItem("Add Child", nullptr, false, state.canAddChild)) {
					virtualOps.push_back(VirtualOp{ VirtualOpKind::AddChild, nodeId, path });
				}
				if (ImGui::MenuItem("Delete", nullptr, false, state.canDelete)) {
					virtualOps.push_back(VirtualOp{ VirtualOpKind::Delete, nodeId, path });
				}
				ImGui::EndPopup();
			}

			if (opened) {
				DrawVirtualChildren(context, nodeId, tree, child, path, depth + 1, virtualOps);
				ImGui::TreePop();
			}
			ImGui::PopID();
		}
	}


	void HierarchyPanel::ApplyTreeOps(EditorContext& context, const std::vector<aq::ecs::PrefabNodeOp>& ops)
	{
		for (const aq::ecs::PrefabNodeOp& op : ops) {
			if (op.target == nullptr || op.target->editId == 0) continue;
			const uint32_t targetId = op.target->editId;

			switch (op.kind) {
			case aq::ecs::PrefabNodeOpKind::Select:
				context.SetSelectedId(targetId);
				break;

			case aq::ecs::PrefabNodeOpKind::AddChild:
			{
				NodeParent parent;
				parent.nodeId = targetId;
				context.Submit(std::make_unique<CreateNodeCommand>(parent, NODE_INDEX_APPEND, NEW_ENTITY_NAME));
				break;
			}

			case aq::ecs::PrefabNodeOpKind::Delete:
				// 選択が消えるノードの中にあれば、実行後に EditorContext が外す
				context.Submit(std::make_unique<DeleteNodeCommand>(targetId));
				break;

			case aq::ecs::PrefabNodeOpKind::DropPrefab:
			{
				const aq::level::LevelEditModel* model = context.GetModel();
				if (model == nullptr) break;
				SubmitCreateReference(context, *model, targetId, -1, op.assetPath);
				break;
			}

			case aq::ecs::PrefabNodeOpKind::Move:
			{
				if (op.newParent == nullptr || op.newParent->editId == 0) break;
				NodeParent parent;
				parent.nodeId = op.newParent->editId;
				context.Submit(std::make_unique<MoveNodeCommand>(targetId, parent, NODE_INDEX_APPEND));
				break;
			}
			}
		}
	}


	void HierarchyPanel::ApplyVirtualOps(EditorContext& context, const std::vector<VirtualOp>& virtualOps)
	{
		for (const VirtualOp& op : virtualOps) {
			if (op.kind == VirtualOpKind::Select) {
				context.SetSelectedChild(op.nodeId, op.path);
				continue;
			}

			// 道筋の段の種類(基準にある子か、override で足した子か)は基準の木で決めるので、変換に写して持たせる
			const EditorContext::ReferenceTree* tree = context.GetReferenceTree(op.nodeId);
			if (tree == nullptr || !tree->ok) continue;
			const aq::util::JsonValue base = tree->base;
			const PathList            path = op.path;

			if (op.kind == VirtualOpKind::AddChild) {
				const aq::util::JsonValue transformJson = DefaultTransformJson();
				context.Submit(std::make_unique<SetOverridesCommand>(op.nodeId, [base, path, transformJson](aq::util::JsonValue& overrides)
					{
						return OverrideEdit::AddChild(overrides, base, path, transformJson);
					}, SetOverridesCommand::NAME_ADD_CHILD));
			} else {
				// 選択が消える子の中にあれば、実行後に EditorContext が外す(道筋がたどれなくなる)
				context.Submit(std::make_unique<SetOverridesCommand>(op.nodeId, [base, path](aq::util::JsonValue& overrides)
					{
						return OverrideEdit::DeleteChild(overrides, base, path);
					}, SetOverridesCommand::NAME_DELETE_CHILD));
			}
		}
	}


	void HierarchyPanel::SubmitCreateReference(EditorContext& context, const aq::level::LevelEditModel& model,
	                                           const uint32_t parentNodeId, const int subLevelIndex, const std::string& assetPath)
	{
		if (assetPath.empty()) return;
		NodeParent parent;
		parent.nodeId        = parentNodeId;
		parent.subLevelIndex = subLevelIndex;
		// 荷物のパスはパスのまま来る。マニフェストに GUID があれば参照は GUID で書く(無ければ相対パス。設計書/エディタ/E13_アセットGUID.md 4.)
		const std::string guid = aq::res::AssetManifest::FindGuid(assetPath);
		context.Submit(std::make_unique<CreateReferenceNodeCommand>(
			parent, NODE_INDEX_APPEND, PrefabAuthoring::ReferenceNameFromPath(assetPath),
			PrefabAuthoring::MakeReference(model.GetBaseDir(), assetPath, guid)));
	}


	void HierarchyPanel::SubmitCreateAtRoot(EditorContext& context, const int subLevelIndex)
	{
		NodeParent parent;
		parent.nodeId        = 0;
		parent.subLevelIndex = subLevelIndex;
		context.Submit(std::make_unique<CreateNodeCommand>(parent, NODE_INDEX_APPEND, NEW_ENTITY_NAME));
	}
}
