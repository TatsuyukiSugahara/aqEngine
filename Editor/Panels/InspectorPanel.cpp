#include "stdafx.h"
#include "InspectorPanel.h"
#include "../EditorContext.h"
#include "../Commands/ComponentCommands.h"
#include "../Commands/OverrideCommands.h"
#include "../OverrideEdit.h"
#include "../PrefabApply.h"
#include "Core/AppHost.h"
#include "ECS/ComponentRegistry.h"
#include "ECS/EntityContext.h"
#include "ECS/ImGuiEditEventVisitor.h"   // FieldEditEvent / FieldItemRect
#include "ECS/SceneHierarchySystem.h"
#include "Level/LevelEditModel.h"
#include "Resource/AssetManifest.h"
#include <imgui/imgui.h>
#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>


namespace editor
{
	namespace
	{
		/** category を持たない型の分類 */
		static constexpr const char* OTHER_CATEGORY = "Other";

		/** 失敗の表示色 */
		static constexpr ImVec4 ERROR_TEXT_COLOR = ImVec4(1.0f, 0.4f, 0.4f, 1.0f);

		/** 読み取り専用の仮想の子の表示色(エディタ E12b) */
		static constexpr ImVec4 READ_ONLY_TEXT_COLOR = ImVec4(1.0f, 0.8f, 0.3f, 1.0f);

		/** override の印の色(青)と、印の帯の幅・帯とフィールドの矩形の間(エディタ E12a) */
		static constexpr ImVec4 OVERRIDE_MARK_COLOR   = ImVec4(0.30f, 0.60f, 1.0f, 1.0f);
		static constexpr float  OVERRIDE_STRIPE_WIDTH = 3.0f;
		static constexpr float  OVERRIDE_STRIPE_GAP   = 2.0f;

		/** Prefab への適用の確認のモーダルの名前(エディタ E12c) */
		static constexpr const char* APPLY_CONFIRM_POPUP = "Apply to Prefab";

		/** フィールドの Revert のポップアップの ID(コンポーネントごとの PushID の下) */
		static constexpr const char* FIELD_REVERT_POPUP = "FieldRevertPopup";

		/** 参照ノードのコンポーネントの見出しの印 */
		static constexpr const char* OVERRIDDEN_SUFFIX = " (overridden)";
		static constexpr const char* ADDED_SUFFIX      = " (added)";


		/** Add Component のパレットでの分類 */
		const char* CategoryOf(const aq::ecs::ComponentMeta& meta)
		{
			return (meta.category != nullptr) ? meta.category : OTHER_CATEGORY;
		}


		/** 見出しに出す名前 */
		const char* LabelOf(const aq::ecs::ComponentMeta* meta, const std::string& typeName)
		{
			if (meta != nullptr && meta->displayName != nullptr) return meta->displayName;
			return typeName.empty() ? "Component" : typeName.c_str();
		}


		/** node が type のコンポーネントを持つか */
		bool HasComponent(const aq::ecs::PrefabEditNode& node, const aq::ecs::TypeInfo& type)
		{
			for (const aq::ecs::PrefabEditComponent& component : node.components) {
				if (component.data.Type() == type) return true;
			}
			return false;
		}


		/** Add Component に出す型か(持っている型は出さない。写しと保存のために型消去の関数が要る) */
		bool CanAdd(const aq::ecs::PrefabEditNode& node, const aq::ecs::TypeInfo& type, const aq::ecs::ComponentMeta& meta)
		{
			if (!meta.addable || meta.typeName == nullptr) return false;
			if (!meta.serializePtr || !meta.deserializePtr) return false;
			return !HasComponent(node, type);
		}


		/**
		 * 参照ノードの Prefab の行(読み取り専用)。GUID なら解決したパスを出し、ツールチップに GUID。
		 * マニフェストに無い GUID は赤で Missing (<guid>)。パスならそのまま(設計書/エディタ/E13_アセットGUID.md 4.)
		 */
		void DrawPrefabReferenceRow(const std::string& prefabRef)
		{
			if (!aq::res::IsAssetGuidReference(prefabRef)) {
				ImGui::LabelText("Prefab", "%s", prefabRef.c_str());
				return;
			}

			const std::string resolved = aq::res::ResolveAssetReference(prefabRef);
			if (resolved == prefabRef) {
				ImGui::PushStyleColor(ImGuiCol_Text, ERROR_TEXT_COLOR);
				ImGui::LabelText("Prefab", "Missing (%s)", prefabRef.c_str());
				ImGui::PopStyleColor();
			} else {
				ImGui::LabelText("Prefab", "%s", resolved.c_str());
			}
			if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
				ImGui::SetTooltip("GUID: %s", prefabRef.c_str());
			}
		}
	}


	void InspectorPanel::Draw(EditorContext& context)
	{
		// 描いたものの記録はフレームごとに取り直す
		drawnNodeId_ = 0;
		drawnTypes_.clear();
		isNameDrawn_ = false;

		// 右ボタンを押し直したら、前の控えは捨てる(控えるかどうかはフィールドの矩形を描くときに決める)
		if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
			pressedField_ = FieldTarget();
		}

		if (ImGui::Begin(WINDOW_NAME)) {
			const aq::level::LevelEditModel* model = context.GetModel();
			// ImGui のフォントは ASCII のみを読み込んでいるので英語で出す
			if (aq::AppHost::Get().GetRunMode() != aq::RunMode::Edit) {
				// 再生中は実行中のワールドを出す。編集モデルは出さない。構造の変更は出さない
				ImGui::TextUnformatted("Playing: changes are not saved");
#ifdef AQ_DEBUG_IMGUI
				if (aq::ecs::SceneHierarchySystem::IsAvailable()) {
					aq::ecs::SceneHierarchySystem::Get().DrawInspectorContents(false);
				}
#endif
			} else if (model == nullptr) {
				ImGui::TextUnformatted("Level editor is not available");
			} else {
				// 仮想の子を選んでいるときは、親の参照ノードと道筋で指す(エディタ E12b)
				const uint32_t                 nodeId = context.GetSelectedId();
				const aq::ecs::PrefabEditNode* node   = (nodeId != 0) ? model->FindNode(nodeId) : nullptr;
				if (node == nullptr) {
					ImGui::TextUnformatted("No selection");
				} else {
					DrawNode(context, *model, *node, nodeId, context.GetSelectedChildPath());
				}
			}

			// 確認のモーダルは OpenPopup と同じ ID の階層(ウィンドウの直下)で描く
			DrawApplyConfirmPopup(context);
		}
		ImGui::End();

		// 名前の入力が描かれなかった(選択を外した・ウィンドウが閉じた・隠れた)ら、入力中の名前を確定する
		if (!isNameDrawn_) {
			FinishNameEdit(context);
			nameNodeId_ = 0;
		}

		// 開いている操作のフィールドが描かれなかったら、控えと写しを捨てる
		DiscardUndrawnEdits(context);

		// 右ボタンを離したら、ポップアップを開いたかどうかに関わらず控えは捨てる
		if (ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
			pressedField_ = FieldTarget();
		}
	}


	void InspectorPanel::DrawNode(EditorContext& context, const aq::level::LevelEditModel& model, const aq::ecs::PrefabEditNode& node,
	                              const uint32_t nodeId, const std::vector<std::string>& childPath)
	{
		drawnNodeId_ = nodeId;

		// 同じ参照ノードの別の仮想の子へ選択が移ったら、前の子の開いている操作はもう描かれない。写しを作り直す前に捨てる
		if (!openEdits_.empty() && copiesNodeId_ == nodeId && copiesPath_ != childPath) {
			// 確定していない操作でプレビューへ書いた値は、Begin の値へ戻してから捨てる
			for (const OpenEdit& edit : openEdits_) {
				RestoreLivePreview(context, edit);
			}
			openEdits_.clear();
			copiesValid_ = false;
		}

		// 選択が変わったら、前のノードの開いている操作はもう描かれない。写しを作り直す前に捨てる
		const bool hasOtherNodeEdit = std::any_of(openEdits_.begin(), openEdits_.end(), [nodeId](const OpenEdit& edit)
			{
				return edit.nodeId != nodeId;
			});
		if (hasOtherNodeEdit) {
			// 確定していない操作でプレビューへ書いた値は、Begin の値へ戻してから捨てる
			for (const OpenEdit& edit : openEdits_) {
				if (edit.nodeId != nodeId) RestoreLivePreview(context, edit);
			}
			openEdits_.erase(std::remove_if(openEdits_.begin(), openEdits_.end(), [nodeId](const OpenEdit& edit)
				{
					return edit.nodeId != nodeId;
				}), openEdits_.end());
			copiesValid_ = false;
		}

		// 写しは選択が変わった・モデルが変わったときだけ作り直す(参照ノードはファイルを読むので毎フレームは解決しない)。
		// 操作が開いている間は作り直さない(写しを書き換えている最中なので、作り直すと操作の途中の値と控えが食い違う)
		const bool needsRebuild = !copiesValid_ || copiesNodeId_ != nodeId || copiesPath_ != childPath || copiesVersion_ != context.GetVersion();
		if (needsRebuild && openEdits_.empty()) {
			RebuildCopies(context, model, node, nodeId, childPath);
		}

		const bool isReference = !node.prefabRef.empty();
		const bool isVirtual   = !childPath.empty();
		const bool isCurrent   = copiesNodeId_ == nodeId && copiesPath_ == childPath;

		// 別のノードの同じフィールドと ID が重ならないように、ノード ID(仮想の子は道筋も)の下で描く
		ImGui::PushID(static_cast<int>(nodeId));
		for (const std::string& name : childPath) {
			ImGui::PushID(name.c_str());
		}

		if (!isVirtual) {
			DrawName(context, node, nodeId);
		} else {
			// 仮想の子の名前は変えさせない(名前で override の項目と結ぶので、変えると patch が別の子へ当たる)
			ImGui::LabelText("Name", "%s", childPath.back().c_str());
			ImGui::LabelText("Child of", "%s", node.name.c_str());
		}
		if (isReference) {
			// 参照先の差し替えはまだ作っていないので、読み取り専用で出す
			DrawPrefabReferenceRow(node.prefabRef);
			// 参照ノード全体の Revert All は、この見出しの右クリックに出す(写しが今のノードのものになってから。仮想の子には出さない)
			if (!isVirtual && isCurrent && !resolveFailed_) {
				DrawReferenceContext(context, nodeId);
			}
		}
		if (isCurrent && !resolveFailed_ && targetReadOnly_) {
			ImGui::TextColored(READ_ONLY_TEXT_COLOR, "Read only");
			ImGui::TextWrapped("%s", readOnlyReason_.c_str());
		}
		ImGui::Separator();

		if (!isCurrent) {
			// 写しが別のノードのもの(作り直しを待っている)なら中身を出さない
			ImGui::TextDisabled("Loading...");
		} else if (isReference && resolveFailed_) {
			ImGui::TextColored(ERROR_TEXT_COLOR, "Cannot read referenced prefab");
			if (!resolveError_.empty()) {
				ImGui::TextWrapped("%s", resolveError_.c_str());
			}
		} else {
			DrawComponents(context, node, nodeId);
			// 参照ノードのコンポーネントの追加・削除・復元は override の編集になる(SetOverridesCommand。エディタ E12a / E12b)
			if (!targetReadOnly_) {
				ImGui::Separator();
				DrawAddComponent(context, node, nodeId);
			}
			if (isReference) {
				DrawRemovedComponents(context, nodeId);
				DrawRemovedChildren(context, nodeId);
			}
		}

		for (size_t i = 0; i < childPath.size(); ++i) {
			ImGui::PopID();
		}
		ImGui::PopID();
	}


	void InspectorPanel::DrawName(EditorContext& context, const aq::ecs::PrefabEditNode& node, const uint32_t nodeId)
	{
		if (nameNodeId_ != nodeId) {
			// 対象が変わった。前のノードの入力中の名前を確定してから、新しいノードの名前を入れる
			FinishNameEdit(context);
			nameNodeId_ = nodeId;
			std::snprintf(nameBuffer_, sizeof(nameBuffer_), "%s", node.name.c_str());
		} else if (!isNameActive_) {
			// 入力中でなければモデルの名前に合わせる(コマンドの反映を表示に出す)
			std::snprintf(nameBuffer_, sizeof(nameBuffer_), "%s", node.name.c_str());
		}

		ImGui::InputText("Name", nameBuffer_, sizeof(nameBuffer_));
		isNameActive_ = ImGui::IsItemActive();
		isNameDrawn_  = true;

		// Enter か項目から外れたとき(Escape では入力前の文字に戻るので、変わっていない扱いになる)
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			const std::string newName = nameBuffer_;
			if (!newName.empty() && newName != node.name) {
				context.Submit(std::make_unique<RenameNodeCommand>(nodeId, node.name, newName));
			}
		}
	}


	void InspectorPanel::FinishNameEdit(EditorContext& context)
	{
		if (!isNameActive_) return;
		isNameActive_ = false;

		// 入力中に描かれなくなると ImGui は外れたことを知らせないので、ここで確定する
		const aq::level::LevelEditModel* model = context.GetModel();
		if (model == nullptr || nameNodeId_ == 0) return;
		const aq::ecs::PrefabEditNode* node = model->FindNode(nameNodeId_);
		if (node == nullptr) return;

		const std::string newName = nameBuffer_;
		if (!newName.empty() && newName != node->name) {
			context.Submit(std::make_unique<RenameNodeCommand>(nameNodeId_, node->name, newName));
		}
	}


	void InspectorPanel::DrawComponents(EditorContext& context, const aq::ecs::PrefabEditNode& node, const uint32_t nodeId)
	{
		const aq::ecs::ComponentRegistry& registry = aq::ecs::ComponentRegistry::Get();
		const bool isReference = !node.prefabRef.empty();

		if (copies_.empty()) {
			ImGui::TextDisabled("No components");
		}

		std::vector<aq::ecs::FieldEditEvent> events;
		for (ComponentCopy& copy : copies_) {
			// 型の情報は描くたびに引き直す(写しには持たない)
			const aq::ecs::ComponentMeta* meta = copy.typeName.empty() ? nullptr : registry.Find(copy.typeName);

			ImGui::PushID(copy.typeName.c_str());
			bool isOpen = false;
			if (!isReference) {
				isOpen = ImGui::CollapsingHeader(LabelOf(meta, copy.typeName), ImGuiTreeNodeFlags_DefaultOpen);
			} else {
				// 参照ノードは見出しに override の印を付ける。印が変わっても開閉の状態が変わらないよう、ID は印を除いた固定の名前で取る
				std::string label = LabelOf(meta, copy.typeName);
				switch (OverrideEdit::GetComponentMark(overrides_, copy.typeName, IsInBase(copy.typeName))) {
				case OverrideEdit::ComponentMark::Overridden: label += OVERRIDDEN_SUFFIX; break;
				case OverrideEdit::ComponentMark::Added:      label += ADDED_SUFFIX;      break;
				case OverrideEdit::ComponentMark::None:       break;
				}
				label += "###ComponentHeader";
				isOpen = ImGui::CollapsingHeader(label.c_str(), ImGuiTreeNodeFlags_DefaultOpen);
			}

			if (isReference) {
				// 参照ノード: 見出しの右クリックで Revert・Remove Component(override の編集)
				DrawReferenceComponentContext(context, nodeId, copy.typeName, meta);
			} else if (meta != nullptr && meta->addable && ImGui::BeginPopupContextItem("ComponentContext")) {
				// 取り外し(ヘッダの右クリック)。自動で付く型(addable == false)では出さない
				if (ImGui::MenuItem("Remove Component")) {
					context.Submit(std::make_unique<RemoveComponentCommand>(nodeId, copy.typeName));
				}
				ImGui::EndPopup();
			}

			if (isOpen) {
				if (meta != nullptr && meta->drawEditPtr && copy.data.IsValid()) {
					// 参照ノードはフィールドの矩形も受け取り、override の印と右クリックの Revert に使う。実体ノードは受け取らない
					events.clear();
					std::vector<aq::ecs::FieldItemRect> rects;
					// 読み取り専用の仮想の子は無効の状態で描く(操作にならないので編集イベントは出ない)
					ImGui::BeginDisabled(targetReadOnly_);
					meta->drawEditPtr(copy.data.Get(), events, isReference ? &rects : nullptr);
					ImGui::EndDisabled();
					drawnTypes_.push_back(copy.typeName);
					if (isReference) {
						DrawFieldMarks(context, nodeId, copy.typeName, rects);
					}
					HandleEditEvents(context, nodeId, isReference, copy.typeName, events);
				} else if (!copy.readOnlyText.empty()) {
					// 編集イベントを出せない型は、写しの値を読み取り専用で出す
					ImGui::TextDisabled("Read only");
					ImGui::TextUnformatted(copy.readOnlyText.c_str());
				} else {
					ImGui::TextDisabled("Cannot be edited");
				}
			}
			ImGui::PopID();
		}
	}


	void InspectorPanel::DrawAddComponent(EditorContext& context, const aq::ecs::PrefabEditNode& node, const uint32_t nodeId)
	{
		if (ImGui::Button("Add Component")) {
			ImGui::OpenPopup("AddComponentPopup");
		}
		if (!ImGui::BeginPopup("AddComponentPopup")) return;

		const aq::ecs::ComponentRegistry& registry = aq::ecs::ComponentRegistry::Get();
		const bool isReference = !node.prefabRef.empty();

		// 足せる型の分類を登録順に集める("Other" は最後)
		std::vector<std::string> categories;
		bool hasOther = false;
		for (const auto& [type, meta] : registry.GetAll()) {
			if (!CanAddComponent(node, type, meta)) continue;
			const std::string category = CategoryOf(meta);
			if (category == OTHER_CATEGORY) {
				hasOther = true;
			} else if (std::find(categories.begin(), categories.end(), category) == categories.end()) {
				categories.push_back(category);
			}
		}
		if (hasOther) {
			categories.push_back(OTHER_CATEGORY);
		}

		if (categories.empty()) {
			ImGui::TextDisabled("No components to add");
		}
		for (const std::string& category : categories) {
			if (!ImGui::BeginMenu(category.c_str())) continue;
			for (const auto& [type, meta] : registry.GetAll()) {
				if (!CanAddComponent(node, type, meta) || category != CategoryOf(meta)) continue;
				if (!ImGui::MenuItem(LabelOf(&meta, meta.typeName))) continue;
				if (!isReference) {
					context.Submit(std::make_unique<AddComponentCommand>(nodeId, meta.typeName));
					continue;
				}
				// 参照ノード: 既定値を serializePtr した全フィールドを override の components に書く(基準に無い型なので Merge でも置き換えでも同じ)。
				// 仮想の子は道筋の先の項目に書く(override で足した子は項目の components へ直接)
				aq::util::JsonValue defaults;
				{
					aq::ecs::AlignedStorage storage(type);
					meta.serializePtr(storage.Get(), defaults);
				}
				const std::string typeName = meta.typeName;
				SubmitOverrideEdit(context, nodeId, SetOverridesCommand::NAME_ADD_COMPONENT,
					[typeName, defaults](aq::util::JsonValue& overrides, const aq::util::JsonValue& base, const std::vector<std::string>& path)
					{
						return OverrideEdit::AddChildComponent(overrides, base, path, typeName, defaults);
					});
			}
			ImGui::EndMenu();
		}

		ImGui::EndPopup();
	}


	void InspectorPanel::DrawApplyConfirmPopup(EditorContext& context)
	{
		if (openApplyConfirm_) {
			openApplyConfirm_ = false;
			ImGui::OpenPopup(APPLY_CONFIRM_POPUP);
		}
		if (!ImGui::BeginPopupModal(APPLY_CONFIRM_POPUP, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;

		// 書くのは実際のファイルのパス(読むときに候補を探して見つけたもの)だけ
		ImGui::TextUnformatted("This will overwrite:");
		ImGui::TextUnformatted(applyConfirmPath_.c_str());
		ImGui::Spacing();
		ImGui::TextUnformatted("Every node that references this prefab will change.");
		ImGui::TextUnformatted("Rewriting the file cannot be undone, and the undo history will be cleared.");
		ImGui::TextUnformatted("If this file is open in the Prefab Editor, saving there will overwrite these changes.");
		ImGui::Spacing();

		if (ImGui::Button("Apply")) {
			// 実行は次のフレームの先頭の ApplyPending(ファイル操作と同じ)
			context.RequestApplyPrefab(applyConfirmNodeId_);
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel")) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}


	bool InspectorPanel::CanAddComponent(const aq::ecs::PrefabEditNode& node, const aq::ecs::TypeInfo& type,
	                                     const aq::ecs::ComponentMeta& meta) const
	{
		if (node.prefabRef.empty()) return CanAdd(node, type, meta);

		// 参照ノード: 実体ノードの CanAdd と同じ型の条件で、解決結果に無い型。
		// removedComponents にある型は出さない(同じ patch で消して作り直すことはできないので、先に復元する)
		if (!meta.addable || meta.typeName == nullptr) return false;
		if (!meta.serializePtr || !meta.deserializePtr) return false;
		const std::string typeName = meta.typeName;
		if (OverrideEdit::IsRemoved(overrides_, typeName)) return false;
		return std::none_of(copies_.begin(), copies_.end(), [&typeName](const ComponentCopy& copy)
			{
				return copy.typeName == typeName;
			});
	}


	void InspectorPanel::DrawReferenceContext(EditorContext& context, const uint32_t nodeId)
	{
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("Right-click to revert all component overrides or apply them to the prefab");
		}
		if (!ImGui::BeginPopupContextItem("ReferenceContext")) return;

		// 子の override(children / removedChildren)と名前は残す
		const bool hasComponentOverrides = overrides_.Contains(OverrideEdit::KEY_COMPONENTS)
			|| overrides_.Contains(OverrideEdit::KEY_ADDED_COMPONENTS)
			|| overrides_.Contains(OverrideEdit::KEY_REMOVED_COMPONENTS);
		if (ImGui::MenuItem("Revert All", nullptr, false, hasComponentOverrides)) {
			context.Submit(std::make_unique<SetOverridesCommand>(nodeId, [](aq::util::JsonValue& overrides)
				{
					return OverrideEdit::RevertAll(overrides);
				}, SetOverridesCommand::NAME_REVERT_OVERRIDE));
		}

		// Prefab への適用(エディタ E12c)。根のコンポーネントの override だけを書く。書くものが無ければ出さない(無効にする)
		const bool canApply = applyCanApply_ && hasComponentOverrides;
		if (ImGui::MenuItem("Apply to Prefab", nullptr, false, canApply)) {
			// 確認のモーダルは次に Draw の直下で開く(このメニューの中では ID の階層が違う)
			openApplyConfirm_   = true;
			applyConfirmNodeId_ = nodeId;
			applyConfirmPath_   = applyRealPath_;
		}
		if (!canApply && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
			ImGui::SetTooltip("%s", applyCanApply_ ? "No component overrides to apply" : applyReason_.c_str());
		}
		ImGui::EndPopup();
	}


	void InspectorPanel::DrawReferenceComponentContext(EditorContext& context, const uint32_t nodeId, const std::string& typeName,
	                                                   const aq::ecs::ComponentMeta* meta)
	{
		// 読み取り専用の仮想の子には出さない
		if (targetReadOnly_) return;

		// Transform などの自動で付く型(addable == false)と登録されていない型は、実体ノードと同じく取り外しを出さない。
		// override で足した子(項目そのものが実体)には戻す先が無いので Revert を出さない
		const bool isOverridden = !targetIsAdded_ && OverrideEdit::IsComponentOverridden(overrides_, typeName);
		const bool canRemove    = (meta != nullptr) && meta->addable;
		if (!isOverridden && !canRemove) return;
		if (!ImGui::BeginPopupContextItem("ComponentContext")) return;

		if (ImGui::MenuItem("Revert", nullptr, false, isOverridden)) {
			SubmitOverrideEdit(context, nodeId, SetOverridesCommand::NAME_REVERT_OVERRIDE,
				[typeName](aq::util::JsonValue& overrides, const aq::util::JsonValue& base, const std::vector<std::string>& path)
				{
					return OverrideEdit::RevertChildComponent(overrides, base, path, typeName);
				});
		}
		if (canRemove && ImGui::MenuItem("Remove Component")) {
			// 基準にある型は removedComponents に足す。足した型は override から消すだけ(基準にあるかは変換が基準の木で決める)
			SubmitOverrideEdit(context, nodeId, SetOverridesCommand::NAME_REMOVE_COMPONENT,
				[typeName](aq::util::JsonValue& overrides, const aq::util::JsonValue& base, const std::vector<std::string>& path)
				{
					return OverrideEdit::RemoveChildComponent(overrides, base, path, typeName);
				});
		}
		ImGui::EndPopup();
	}


	void InspectorPanel::DrawFieldMarks(EditorContext& context, const uint32_t nodeId, const std::string& typeName,
	                                    const std::vector<aq::ecs::FieldItemRect>& rects)
	{
		// override で足した子は全体が override なので、フィールドの印は出さない(見出しの (added) だけ)
		if (targetIsAdded_) return;

		// addedComponents の型は型ごとの置き換えなので、すべてのキーに帯を出すが、フィールドの Revert は出さない(コンポーネント単位で戻す)。
		// 読み取り専用の仮想の子も Revert は出さない
		const bool  canRevertField = !targetReadOnly_ && !OverrideEdit::IsInAddedComponents(overrides_, typeName);
		const ImU32 stripeColor    = ImGui::GetColorU32(OVERRIDE_MARK_COLOR);
		ImDrawList* drawList       = ImGui::GetWindowDrawList();
		const bool  pressed        = ImGui::IsMouseClicked(ImGuiMouseButton_Right);
		const bool  released       = ImGui::IsMouseReleased(ImGuiMouseButton_Right);

		// 帯はウィンドウの余白の中に描くので、横だけクリップを広げる(縦は今のクリップのまま。スクロールで隠れた部分には描かない)
		const ImVec2 clipMin = drawList->GetClipRectMin();
		const ImVec2 clipMax = drawList->GetClipRectMax();
		drawList->PushClipRect(ImVec2(ImGui::GetWindowPos().x, clipMin.y), clipMax, false);

		for (const aq::ecs::FieldItemRect& rect : rects) {
			if (!OverrideEdit::IsFieldOverridden(overrides_, typeName, rect.key)) continue;

			// 矩形の左端から「間隔 + 帯の幅」だけ左に、矩形の高さで描く
			const float right = rect.min.x - OVERRIDE_STRIPE_GAP;
			drawList->AddRectFilled(ImVec2(right - OVERRIDE_STRIPE_WIDTH, rect.min.y), ImVec2(right, rect.max.y), stripeColor);

			if (!canRevertField) continue;

			// 押したとき: ウィンドウがホバーされていて、操作中の項目が無く、矩形の上(クリップを考慮)ならキーを控える。
			// 操作中に右ボタンを離すと ImGui はその操作を取り消すので、そのときはメニューを開かないよう押した時点で弾く
			if (pressed && ImGui::IsWindowHovered() && !ImGui::IsAnyItemActive() && ImGui::IsMouseHoveringRect(rect.min, rect.max, true)) {
				pressedField_.nodeId   = nodeId;
				pressedField_.typeName = typeName;
				pressedField_.key      = rect.key;
				pressedField_.valid    = true;
			}

			// 離したとき: 控えたキーがあり、まだ同じ矩形の上ならポップアップを開く(控えは Draw の終わりで捨てる)
			const bool isPressedField = pressedField_.valid && pressedField_.nodeId == nodeId
				&& pressedField_.typeName == typeName && pressedField_.key == rect.key;
			if (released && isPressedField && ImGui::IsMouseHoveringRect(rect.min, rect.max, true)) {
				popupField_ = pressedField_;
				ImGui::OpenPopup(FIELD_REVERT_POPUP);
			}
		}

		drawList->PopClipRect();

		// ポップアップはコンポーネントごとの ID の下にあるので、開いたコンポーネントでだけ出る
		if (!ImGui::BeginPopup(FIELD_REVERT_POPUP)) return;
		const bool isTarget = popupField_.valid && popupField_.nodeId == nodeId && popupField_.typeName == typeName;
		if (!isTarget) {
			ImGui::CloseCurrentPopup();
		} else {
			const std::string label = "Revert " + popupField_.key;
			if (ImGui::MenuItem(label.c_str())) {
				const std::string key = popupField_.key;
				SubmitOverrideEdit(context, nodeId, SetOverridesCommand::NAME_REVERT_OVERRIDE,
					[typeName, key](aq::util::JsonValue& overrides, const aq::util::JsonValue& base, const std::vector<std::string>& path)
					{
						return OverrideEdit::RevertChildField(overrides, base, path, typeName, key);
					});
			}
		}
		ImGui::EndPopup();
	}


	void InspectorPanel::DrawRemovedComponents(EditorContext& context, const uint32_t nodeId)
	{
		// override で足した子の項目の removedComponents は解決で読まれないので出さない
		if (targetIsAdded_) return;
		const std::vector<std::string> removed = OverrideEdit::GetRemovedComponents(overrides_);
		if (removed.empty()) return;

		ImGui::Separator();
		if (!ImGui::CollapsingHeader("Removed components")) return;

		const aq::ecs::ComponentRegistry& registry = aq::ecs::ComponentRegistry::Get();
		for (const std::string& typeName : removed) {
			ImGui::PushID(typeName.c_str());
			ImGui::TextUnformatted(LabelOf(registry.Find(typeName), typeName));
			ImGui::SameLine();
			ImGui::BeginDisabled(targetReadOnly_);
			if (ImGui::SmallButton("Restore")) {
				SubmitOverrideEdit(context, nodeId, SetOverridesCommand::NAME_RESTORE_COMPONENT,
					[typeName](aq::util::JsonValue& overrides, const aq::util::JsonValue& base, const std::vector<std::string>& path)
					{
						return OverrideEdit::RestoreChildComponent(overrides, base, path, typeName);
					});
			}
			ImGui::EndDisabled();
			ImGui::PopID();
		}
	}


	void InspectorPanel::DrawRemovedChildren(EditorContext& context, const uint32_t nodeId)
	{
		if (removedChildren_.empty()) return;

		ImGui::Separator();
		if (!ImGui::CollapsingHeader("Removed children")) return;

		for (const std::string& name : removedChildren_) {
			ImGui::PushID(name.c_str());
			ImGui::TextUnformatted(name.c_str());
			ImGui::SameLine();
			ImGui::BeginDisabled(targetReadOnly_);
			if (ImGui::SmallButton("Restore")) {
				SubmitOverrideEdit(context, nodeId, SetOverridesCommand::NAME_RESTORE_CHILD,
					[name](aq::util::JsonValue& overrides, const aq::util::JsonValue& base, const std::vector<std::string>& path)
					{
						return OverrideEdit::RestoreChild(overrides, base, path, name);
					});
			}
			ImGui::EndDisabled();
			ImGui::PopID();
		}
	}


	void InspectorPanel::SubmitOverrideEdit(EditorContext& context, const uint32_t nodeId, const char* commandName, const OverrideEditFn& edit)
	{
		// 道筋の段の種類(基準にある子か、override で足した子か)は基準の木で決めるので、写しを作ったときの基準の木と道筋を変換に持たせる
		const aq::util::JsonValue      base = baseTree_;
		const std::vector<std::string> path = copiesPath_;
		context.Submit(std::make_unique<SetOverridesCommand>(nodeId, [edit, base, path](aq::util::JsonValue& overrides)
			{
				return edit(overrides, base, path);
			}, commandName));
	}


	bool InspectorPanel::IsInBase(const std::string& typeName) const
	{
		return baseComponents_.Contains(typeName);
	}


	void InspectorPanel::RebuildCopies(EditorContext& context, const aq::level::LevelEditModel& model,
	                                   const aq::ecs::PrefabEditNode& node, const uint32_t nodeId, const std::vector<std::string>& childPath)
	{
		copies_.clear();
		copiesNodeId_  = nodeId;
		copiesPath_    = childPath;
		copiesVersion_ = context.GetVersion();
		copiesValid_   = true;
		resolveFailed_ = false;
		resolveError_.clear();
		overrides_      = aq::util::JsonValue::MakeObject();
		baseComponents_ = aq::util::JsonValue::MakeObject();
		baseTree_       = aq::util::JsonValue::MakeObject();
		targetIsAdded_  = false;
		targetReadOnly_ = false;
		readOnlyReason_.clear();
		removedChildren_.clear();
		applyCanApply_ = false;
		applyReason_.clear();
		applyRealPath_.clear();

		const aq::ecs::ComponentRegistry& registry = aq::ecs::ComponentRegistry::Get();

		// 実体ノード: モデルのコンポーネントを JSON にして、新しい実体へ読み込む(モデルの実体には書かない)
		if (node.prefabRef.empty()) {
			for (const aq::ecs::PrefabEditComponent& component : node.components) {
				const aq::ecs::ComponentMeta* meta = registry.Find(component.data.Type().GetHash());

				ComponentCopy copy;
				copy.typeName = (meta != nullptr && meta->typeName != nullptr) ? std::string(meta->typeName) : std::string();
				if (meta != nullptr && meta->serializePtr && meta->deserializePtr && component.data.IsValid()) {
					aq::util::JsonValue json;
					meta->serializePtr(component.data.Get(), json);
					copy.data = aq::ecs::AlignedStorage(component.data.Type());
					meta->deserializePtr(copy.data.Get(), json);

					if (!meta->drawEditPtr) {
						aq::util::JsonValue copyJson;
						meta->serializePtr(copy.data.Get(), copyJson);
						copy.readOnlyText = aq::util::JsonSerializer::Stringify(copyJson);
					}
				}
				copies_.push_back(std::move(copy));
			}
			return;
		}

		// 参照ノード: 参照先の展開と override の適用を済ませた木から作る。木は EditorContext が版番号ごとに 1 回だけ解決する
		// (ファイルを毎フレーム読まない。ヒエラルキーと共有する)
		const EditorContext::ReferenceTree* tree = context.GetReferenceTree(nodeId);
		if (tree == nullptr || !tree->ok) {
			resolveFailed_ = true;
			resolveError_  = (tree != nullptr) ? tree->error : std::string();
			return;
		}

		// 道筋の先の子(空なら参照ノードそのもの)の、印と元に戻すための patch の項目と、基準(override を当てる前の値)
		const OverrideEdit::ChildState state = OverrideEdit::GetChildState(tree->overrides, tree->base, tree->resolved, childPath);
		if (!state.found) {
			resolveFailed_ = true;
			resolveError_  = "The child is not in the resolved prefab";
			return;
		}
		overrides_       = state.patch.IsObject() ? state.patch : aq::util::JsonValue::MakeObject();
		baseTree_        = tree->base;
		targetIsAdded_   = state.isAdded;
		targetReadOnly_  = state.readOnly;
		readOnlyReason_  = state.readOnlyReason;
		removedChildren_ = OverrideEdit::GetRemovedChildren(state);

		// 参照ノードそのもの(仮想の子でない)なら、Prefab へ適用できるかを調べる(ファイルを読むので作り直すときだけ。エディタ E12c)
		if (childPath.empty()) {
			const PrefabApply::Target target = PrefabApply::CheckTarget(model, nodeId);
			applyCanApply_ = target.canApply;
			applyReason_   = target.reason;
			applyRealPath_ = target.realPath;
		}
		if (state.baseNode["components"].IsObject()) {
			baseComponents_ = state.baseNode["components"];
		}
		const aq::util::JsonValue resolved = state.resolvedNode["components"].IsObject()
			? state.resolvedNode["components"] : aq::util::JsonValue::MakeObject();

		// 並びは登録順にする(解決結果のオブジェクトは順序を持たないので、フレームごとに並びが変わらないように)
		std::vector<std::string> usedTypeNames;
		for (const auto& [type, meta] : registry.GetAll()) {
			if (meta.typeName == nullptr || !resolved.Contains(meta.typeName)) continue;
			const aq::util::JsonValue& json = resolved[meta.typeName];

			ComponentCopy copy;
			copy.typeName = meta.typeName;
			if (meta.serializePtr && meta.deserializePtr) {
				copy.data = aq::ecs::AlignedStorage(type);
				meta.deserializePtr(copy.data.Get(), json);
			}
			if (!meta.drawEditPtr) {
				aq::util::JsonValue copyJson;
				if (copy.data.IsValid()) {
					meta.serializePtr(copy.data.Get(), copyJson);
				} else {
					copyJson = json;
				}
				copy.readOnlyText = aq::util::JsonSerializer::Stringify(copyJson);
			}
			usedTypeNames.push_back(copy.typeName);
			copies_.push_back(std::move(copy));
		}

		// 登録されていない型は、解決した JSON をそのまま読み取り専用で出す(名前順)
		std::vector<std::string> unknownTypeNames;
		for (const auto& entry : resolved.GetObject()) {
			if (std::find(usedTypeNames.begin(), usedTypeNames.end(), entry.first) != usedTypeNames.end()) continue;
			unknownTypeNames.push_back(entry.first);
		}
		std::sort(unknownTypeNames.begin(), unknownTypeNames.end());
		for (const std::string& typeName : unknownTypeNames) {
			ComponentCopy copy;
			copy.typeName     = typeName;
			copy.readOnlyText = aq::util::JsonSerializer::Stringify(resolved[typeName]);
			copies_.push_back(std::move(copy));
		}
	}


	void InspectorPanel::HandleEditEvents(EditorContext& context, const uint32_t nodeId, const bool isReference,
	                                      const std::string& typeName, std::vector<aq::ecs::FieldEditEvent>& events)
	{
		for (aq::ecs::FieldEditEvent& event : events) {
			switch (event.phase) {
			case aq::ecs::FieldEditPhase::Begin:
			{
				// 同じフィールドの古い控えが残っていれば置き換える
				std::vector<OpenEdit>::iterator found = FindOpenEdit(nodeId, typeName, event.key);
				if (found != openEdits_.end()) {
					openEdits_.erase(found);
				}
				OpenEdit edit;
				edit.nodeId   = nodeId;
				edit.typeName = typeName;
				edit.key      = event.key;
				edit.before   = std::move(event.value);
				openEdits_.push_back(std::move(edit));
				break;
			}

			case aq::ecs::FieldEditPhase::Update:
			{
				// ドラッグ中の値はモデルへ送らない(確定したときだけコマンドにする)。見た目だけはプレビューのエンティティへ書いて、
				// 操作中も画面に出す(Unity と同じ)。確定のコマンドがプレビューを作り直すので、ここで書いた値はそこで置き換わる
				std::vector<OpenEdit>::iterator found = FindOpenEdit(nodeId, typeName, event.key);
				if (found != openEdits_.end()) {
					ApplyLivePreview(context, *found, event.value);
				}
				break;
			}

			case aq::ecs::FieldEditPhase::Commit:
			{
				// 操作を閉じてコマンドにする。変更前の値はコマンドが実行の時点のモデルから取るので、控えは渡さない
				// (控えが無い(起きないはず)ときも、値はモデルへ送る)
				std::vector<OpenEdit>::iterator found = FindOpenEdit(nodeId, typeName, event.key);
				// 操作の終わりの値が Begin の値と同じなら何も積まない。ドラッグを右クリックで取り消すと ImGui は値を元に戻すが、
				// 編集イベントは操作中に一度でも値が変わったことしか見ないので Commit になる(変化の無い履歴を残さない)
				const bool unchanged = (found != openEdits_.end())
					&& aq::util::JsonSerializer::Stringify(found->before) == aq::util::JsonSerializer::Stringify(event.value);
				if (unchanged) {
					// 値は Begin と同じなので、プレビューへ書いた途中の値も Begin の値へ戻す
					RestoreLivePreview(context, *found);
				}
				if (found != openEdits_.end()) {
					openEdits_.erase(found);
				}
				if (unchanged) {
					copiesValid_ = false;
					break;
				}
				if (!isReference) {
					context.Submit(std::make_unique<SetFieldCommand>(nodeId, typeName, event.key, event.value));
				} else {
					// 参照ノードは override の JSON を書き換える(付け替えの経路を使わないので、Undo は操作の前の JSON に戻すだけになる)。
					// 仮想の子は道筋の先の項目に書く
					aq::util::JsonValue fields = aq::util::JsonValue::MakeObject();
					fields.Set(event.key, event.value);
					SubmitOverrideEdit(context, nodeId, SetOverridesCommand::NAME_SET_FIELD,
						[typeName, fields](aq::util::JsonValue& overrides, const aq::util::JsonValue& base, const std::vector<std::string>& path)
						{
							return OverrideEdit::SetChildField(overrides, base, path, typeName, fields);
						});
				}
				// 次のフレームに反映後のモデルから作り直す(コマンドが失敗しても、写しに確定していない値を残さない)
				copiesValid_ = false;
				break;
			}

			case aq::ecs::FieldEditPhase::Cancel:
			{
				std::vector<OpenEdit>::iterator found = FindOpenEdit(nodeId, typeName, event.key);
				if (found != openEdits_.end()) {
					RestoreLivePreview(context, *found);
					openEdits_.erase(found);
				}
				break;
			}
			}
		}
	}


	void InspectorPanel::DiscardUndrawnEdits(const EditorContext& context)
	{
		const size_t before = openEdits_.size();
		openEdits_.erase(std::remove_if(openEdits_.begin(), openEdits_.end(), [this, &context](const OpenEdit& edit)
			{
				const bool undrawn = (edit.nodeId != drawnNodeId_)
					|| std::find(drawnTypes_.begin(), drawnTypes_.end(), edit.typeName) == drawnTypes_.end();
				// 確定しないまま捨てる操作でプレビューへ書いた値は、Begin の値へ戻す
				if (undrawn) RestoreLivePreview(context, edit);
				return undrawn;
			}), openEdits_.end());

		// 操作中に写しは書き換わっているので、控えだけを捨てると確定していない値が残って表示され、
		// 次の Begin もその値を変更前として控えてしまう。写しも捨てて次のフレームで作り直す
		if (openEdits_.size() != before) {
			copiesValid_ = false;
		}
	}


	void InspectorPanel::ApplyLivePreview(const EditorContext& context, OpenEdit& edit, const aq::util::JsonValue& value) const
	{
		if (aq::AppHost::Get().GetRunMode() != aq::RunMode::Edit) return;
		const aq::level::LevelEditModel* model = context.GetModel();
		if (model == nullptr) return;

		// 仮想の子は参照ノードの部分木の中の子の道筋で引く。それ以外は対応表の先頭がそのノードの根のエンティティ
		// (参照ノードは展開した部分木の根)
		aq::ecs::EntityHandle entity;
		if (context.IsVirtualChildSelected()) {
			entity = model->FindPreviewChildEntity(edit.nodeId, context.GetSelectedChildPath());
		} else {
			const std::vector<aq::ecs::EntityHandle>* entities = model->FindPreviewEntities(edit.nodeId);
			if (entities == nullptr || entities->empty()) return;
			entity = entities->front();
		}
		if (!entity.IsValid()) return;

		const aq::ecs::ComponentMeta* meta = aq::ecs::ComponentRegistry::Get().Find(edit.typeName);
		if (meta == nullptr || !meta->deserialize || !meta->has) return;
		if (!aq::ecs::EntityContext::Get().IsValid(entity) || !meta->has(entity)) return;

		// 値の書き換えは構造の変更ではないので、ECS の反復の外(UI の組み立て中)ならその場で書いてよい(ギズモと同じ)
		aq::util::JsonValue patch = aq::util::JsonValue::MakeObject();
		patch.Set(edit.key, value);
		meta->deserialize(entity, patch);

		edit.livePreviewed  = true;
		edit.previewEntity  = entity;
		edit.previewLevelId = model->GetPreviewLevelId();
	}


	void InspectorPanel::RestoreLivePreview(const EditorContext& context, const OpenEdit& edit) const
	{
		if (!edit.livePreviewed) return;
		const aq::level::LevelEditModel* model = context.GetModel();
		// プレビューが作り直されていれば、書いた先のエンティティはもう無い(新しいエンティティへ古い値を書かない)
		if (model == nullptr || model->GetPreviewLevelId() != edit.previewLevelId) return;
		if (!aq::ecs::EntityContext::Get().IsValid(edit.previewEntity)) return;

		const aq::ecs::ComponentMeta* meta = aq::ecs::ComponentRegistry::Get().Find(edit.typeName);
		if (meta == nullptr || !meta->deserialize || !meta->has || !meta->has(edit.previewEntity)) return;

		aq::util::JsonValue patch = aq::util::JsonValue::MakeObject();
		patch.Set(edit.key, edit.before);
		meta->deserialize(edit.previewEntity, patch);
	}


	std::vector<InspectorPanel::OpenEdit>::iterator InspectorPanel::FindOpenEdit(const uint32_t nodeId, const std::string& typeName,
	                                                                             const std::string& key)
	{
		return std::find_if(openEdits_.begin(), openEdits_.end(), [&](const OpenEdit& edit)
			{
				return edit.nodeId == nodeId && edit.typeName == typeName && edit.key == key;
			});
	}
}
