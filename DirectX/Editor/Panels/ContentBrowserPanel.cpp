#include "stdafx.h"
#include "ContentBrowserPanel.h"
#include "../Commands/NodeCommands.h"
#include "../AssetMigration.h"
#include "../EditorContext.h"
#include "../PrefabAuthoring.h"
#include "Core/AppHost.h"
#include "ECS/PrefabEditNodeOps.h"
#include "Level/LevelEditModel.h"
#include "Editor/AssetDragDrop.h"
#include <memory>
#include <string>
#include <utility>


namespace editor
{
	namespace
	{
		/** 浮かせて出すときの大きさ(メインビューポートの作業領域に対する割合) */
		static constexpr float FLOATING_WIDTH_RATIO  = 0.60f;
		static constexpr float FLOATING_HEIGHT_RATIO = 0.25f;

		/** 左の列(フォルダの木)の初期の幅 */
		static constexpr float TREE_COLUMN_WIDTH = 180.0f;

		/** 絞り込みの入力欄の幅 */
		static constexpr float FILTER_INPUT_WIDTH = 200.0f;

		/** サブフォルダの印 */
		static constexpr const char* FOLDER_TAG = "[D]";

		/** Level のファイルの末尾 */
		static constexpr const char* LEVEL_SUFFIX = ".level.json";

		/** 参照の GUID への移行の確認のモーダルの名前 */
		static constexpr const char* CONVERT_POPUP_NAME = "Convert References to GUID";

		/** 失敗・拒否の表示色(LevelFileMenu と同じ) */
		static constexpr ImVec4 ERROR_TEXT_COLOR = ImVec4(1.0f, 0.4f, 0.4f, 1.0f);


		/** text が suffix で終わるか(大文字小文字を無視する) */
		bool EndsWithIgnoreCase(const std::string& text, const std::string& suffix)
		{
			if (text.size() < suffix.size()) return false;
			const size_t offset = text.size() - suffix.size();
			for (size_t i = 0; i < suffix.size(); ++i) {
				char a = text[offset + i];
				char b = suffix[i];
				if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
				if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
				if (a != b) return false;
			}
			return true;
		}
	}


	void ContentBrowserPanel::Draw(EditorContext& context, const bool placeFloatingIfNew)
	{
		if (!isOpen_) return;

		// 初めて描くときと、前のフレームに読み直しを頼まれたときに読む
		// (Prefab を作った直後は木をたどる途中なので、その場では読み直さずに次のフレームのここで読む)
		if (!catalog_.IsLoaded() || isRefreshRequested_) {
			isRefreshRequested_ = false;
			Refresh();
		}

		// 配置の保存が無いときだけ効く(ImGuiCond_FirstUseEver)。ドッキングすれば以後は ini に残る
		if (placeFloatingIfNew) {
			const ImGuiViewport* viewport = ImGui::GetMainViewport();
			ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f, viewport->WorkPos.y + viewport->WorkSize.y),
			                        ImGuiCond_FirstUseEver, ImVec2(0.5f, 1.0f));
			ImGui::SetNextWindowSize(ImVec2(viewport->WorkSize.x * FLOATING_WIDTH_RATIO, viewport->WorkSize.y * FLOATING_HEIGHT_RATIO),
			                         ImGuiCond_FirstUseEver);
		}

		if (ImGui::Begin(WINDOW_NAME, &isOpen_)) {
			if (!errorText_.empty()) {
				ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s", errorText_.c_str());
			}
			if (ImGui::BeginTable("ContentBrowserTable", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV)) {
				ImGui::TableSetupColumn("Folders", ImGuiTableColumnFlags_WidthFixed, TREE_COLUMN_WIDTH);
				ImGui::TableSetupColumn("Contents", ImGuiTableColumnFlags_WidthStretch);
				ImGui::TableNextRow();

				ImGui::TableSetColumnIndex(0);
				DrawFolderTree(context);

				ImGui::TableSetColumnIndex(1);
				DrawContents(context);

				ImGui::EndTable();
			}
		}
		ImGui::End();

		// 開く指示は 1 フレームだけ有効
		revealFolderPath_.clear();
	}


	std::string ContentBrowserPanel::TakeOpenLevelRequest()
	{
		return std::exchange(pendingOpenLevel_, std::string());
	}


	void ContentBrowserPanel::DrawAssetsMenu()
	{
		// ImGui のフォントは ASCII のみを読み込んでいるので英語で出す。Play / Pause 中は出さない(Edit のときだけ)
		const bool isEdit = aq::AppHost::Get().GetRunMode() == aq::RunMode::Edit;
		if (!ImGui::BeginMenu("Assets", isEdit)) return;

		if (ImGui::MenuItem("Convert References to GUID")) {
			openConvertPopup_ = true;
		}
		ImGui::EndMenu();
	}


	void ContentBrowserPanel::DrawPopups(EditorContext& context)
	{
		// OpenPopup と BeginPopupModal は同じ ID の階層で呼ぶ必要があるので、メニューの中ではなくここで開く
		if (openConvertPopup_) {
			openConvertPopup_ = false;
			ImGui::OpenPopup(CONVERT_POPUP_NAME);
		}
		DrawConvertPopup(context);
	}


	void ContentBrowserPanel::Refresh()
	{
		// .meta とマニフェストを先に整える(AssetCatalog は .meta を一覧に出さないので順は結果に影響しない)
		const bool isFirstRefresh = !catalog_.IsLoaded();
		const AssetDatabaseRefreshResult databaseResult = database_.Refresh();
		catalog_.Refresh();
		errorText_.clear();

		// 起動時(最初の Refresh)だけ結果を Console へ 1 行出す
		if (isFirstRefresh) {
			char line[256];
			snprintf(line, sizeof(line), "[editor] asset database: %d meta created, %d guid reassigned, %d orphan meta, manifest %s",
				databaseResult.createdMetas, databaseResult.reassignedGuids, databaseResult.orphanMetas,
				databaseResult.manifestWritten ? "written" : "unchanged");
			aq::StartupLog(line);
		}

		// 選んでいたフォルダが無くなっていたら根に戻す
		if (selectedFolderPath_.empty() || catalog_.FindFolder(selectedFolderPath_) == nullptr) {
			selectedFolderPath_ = catalog_.GetTree().path;
		}
	}


	void ContentBrowserPanel::DrawFolderTree(EditorContext& context)
	{
		ImGui::BeginChild("FolderTree");
		DrawFolderNode(context, catalog_.GetTree());
		ImGui::EndChild();
	}


	void ContentBrowserPanel::DrawFolderNode(EditorContext& context, const AssetFolder& folder)
	{
		ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_SpanAvailWidth;
		if (folder.folders.empty()) {
			flags |= ImGuiTreeNodeFlags_Leaf;
		}
		if (folder.path == selectedFolderPath_) {
			flags |= ImGuiTreeNodeFlags_Selected;
		}

		// サブフォルダへ移った直後は、そこまでの親を開いて見えるようにする。根は初期状態でも開く
		if (!revealFolderPath_.empty() && IsInsideFolder(revealFolderPath_, folder.path)) {
			ImGui::SetNextItemOpen(true);
		} else if (folder.path == catalog_.GetTree().path) {
			ImGui::SetNextItemOpen(true, ImGuiCond_Once);
		}

		const bool isOpenNode = ImGui::TreeNodeEx(folder.path.c_str(), flags, "%s", folder.name.c_str());
		if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
			selectedFolderPath_ = folder.path;
		}
		AcceptNodeDrop(context, folder.path);
		if (isOpenNode) {
			for (const AssetFolder& child : folder.folders) {
				DrawFolderNode(context, child);
			}
			ImGui::TreePop();
		}
	}


	void ContentBrowserPanel::DrawContents(EditorContext& context)
	{
		// ImGui のフォントは ASCII のみを読み込んでいるので英語で出す
		ImGui::TextUnformatted(selectedFolderPath_.c_str());
		ImGui::SameLine();
		if (ImGui::Button("Refresh")) {
			Refresh();
		}
		ImGui::SameLine();
		filter_.Draw("Filter", FILTER_INPUT_WIDTH);
		ImGui::Separator();

		ImGui::BeginChild("Entries");
		const AssetFolder* folder = catalog_.FindFolder(selectedFolderPath_);
		if (folder != nullptr) {
			DrawEntries(*folder);
		}
		ImGui::EndChild();
		// 一覧の空いた所(子ウィンドウ全体)も、今のフォルダのドロップ先にする(項目はドロップ先ではないので重ならない)
		AcceptNodeDrop(context, selectedFolderPath_);
	}


	void ContentBrowserPanel::DrawEntries(const AssetFolder& folder)
	{
		// サブフォルダ
		for (const AssetFolder& child : folder.folders) {
			if (!filter_.PassFilter(child.name.c_str())) continue;

			ImGui::PushID(child.path.c_str());
			const std::string label = std::string(FOLDER_TAG) + " " + child.name;
			ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick);
			if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
				selectedFolderPath_ = child.path;
				revealFolderPath_   = child.path;
			}
			DrawCopyPathMenu(child.path);
			ImGui::PopID();
		}

		// ファイル
		for (const AssetEntry& entry : folder.files) {
			if (!filter_.PassFilter(entry.name.c_str())) continue;
			DrawFileEntry(entry);
		}
	}


	void ContentBrowserPanel::DrawFileEntry(const AssetEntry& entry)
	{
		ImGui::PushID(entry.path.c_str());

		// 種類の印は種類の無いファイルでは空なので、そのときは名前だけにする
		const char* tag = AssetCatalog::GetKindTag(entry.kind);
		const std::string label = (tag != nullptr && tag[0] != '\0') ? (std::string(tag) + " " + entry.name) : entry.name;

		const bool isSelected = (entry.path == selectedFilePath_);
		if (ImGui::Selectable(label.c_str(), isSelected, ImGuiSelectableFlags_AllowDoubleClick)) {
			selectedFilePath_ = entry.path;
		}

		if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
			ImGui::SetTooltip("%s", entry.path.c_str());
		}

		if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
			OnFileDoubleClicked(entry);
		}

		// 種類のあるファイルだけドラッグ元にする。荷物を置けなかったら(パスが長すぎるなど)何も出さない
		if (entry.kind != aq::ecs::AssetKind::None && ImGui::BeginDragDropSource(ImGuiDragDropFlags_None)) {
			// GUID のあるアセットは荷物に GUID も入れる(ドロップ先は GUID を値にする。無ければパスのまま)
			if (aq::editor::SetAssetDragPayload(entry.kind, entry.path, database_.FindGuid(entry.path))) {
				ImGui::TextUnformatted(entry.name.c_str());
			}
			ImGui::EndDragDropSource();
		}

		DrawCopyPathMenu(entry.path);
		ImGui::PopID();
	}


	void ContentBrowserPanel::OnFileDoubleClicked(const AssetEntry& entry)
	{
		// Level を開けるのは Edit のときだけ(再生中はモデルを変えない)
		if (entry.kind == aq::ecs::AssetKind::Level && EndsWithIgnoreCase(entry.name, LEVEL_SUFFIX)) {
			if (aq::AppHost::Get().GetRunMode() == aq::RunMode::Edit) {
				pendingOpenLevel_ = entry.path;
			}
		}

		// Prefab エディタで開く(モデルは変えないので、再生中でもよい)
		if (entry.kind == aq::ecs::AssetKind::Prefab) {
			if (aq::AppHost::Get().OpenPrefabEditor(entry.path)) {
				errorText_.clear();
			} else {
				errorText_ = "Failed to open prefab: " + entry.path;
			}
		}
	}


	void ContentBrowserPanel::AcceptNodeDrop(EditorContext& context, const std::string& folderPath)
	{
		if (!ImGui::BeginDragDropTarget()) return;

		// 受ける前に、荷物が今のモデルの実体ノードか確かめる(ポインタは比べるだけで、確かめるまで読まない)
		const ImGuiPayload* peek = ImGui::GetDragDropPayload();
		const aq::level::LevelEditModel* model = context.GetModel();
		bool acceptable = peek != nullptr
		               && peek->IsDataType(aq::ecs::PREFAB_NODE_DRAG_PAYLOAD)
		               && peek->DataSize == static_cast<int>(sizeof(const aq::ecs::PrefabEditNode*))
		               && model != nullptr
		               && aq::AppHost::Get().GetRunMode() == aq::RunMode::Edit;
		if (acceptable) {
			const aq::ecs::PrefabEditNode* node = *static_cast<const aq::ecs::PrefabEditNode* const*>(peek->Data);
			acceptable = EditorContext::ContainsNode(*model, node) && node->prefabRef.empty() && node->editId != 0;
		}

		if (acceptable) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(aq::ecs::PREFAB_NODE_DRAG_PAYLOAD)) {
				const aq::ecs::PrefabEditNode* node = *static_cast<const aq::ecs::PrefabEditNode* const*>(payload->Data);
				const uint32_t    editId   = node->editId;
				const std::string nodeName = node->name;

				std::string outPath;
				std::string outGuid;
				std::string error;
				// 書いた直後に GUID を登録し、参照は GUID で書く(登録できなければ相対パス)
				if (PrefabAuthoring::CreatePrefabFromNode(*model, editId, folderPath, outPath, &error, &database_, &outGuid)) {
					context.Submit(std::make_unique<ReplaceWithReferenceCommand>(
						editId, PrefabAuthoring::MakeReference(model->GetBaseDir(), outPath, outGuid), nodeName));

					// 作ったフォルダとファイルを選び、木は次のフレームの先頭で読み直す
					// (このドロップ先は木をたどる途中にもあるので、ここで読み直すとたどっている参照が無効になる)
					isRefreshRequested_ = true;
					errorText_.clear();
					selectedFolderPath_ = folderPath;
					revealFolderPath_   = folderPath;
					selectedFilePath_   = outPath;
				} else {
					errorText_ = "Failed to create prefab: " + error;
				}
			}
		}
		ImGui::EndDragDropTarget();
	}


	void ContentBrowserPanel::DrawConvertPopup(EditorContext& context)
	{
		if (!ImGui::BeginPopupModal(CONVERT_POPUP_NAME, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;

		// 再生が始まったら閉じる(Edit のときだけ行う)
		if (aq::AppHost::Get().GetRunMode() != aq::RunMode::Edit) {
			ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
			return;
		}

		ImGui::TextUnformatted("Rewrites the asset paths in every .level.json and .prefab.json under Assets to asset GUIDs");
		ImGui::TextUnformatted("(prefab references, sub levels, component asset fields and animation clips).");
		ImGui::TextUnformatted("Paths that cannot be converted are left as they are and listed in the Console.");
		ImGui::TextUnformatted("The files are overwritten. This cannot be undone.");
		ImGui::Spacing();

		// 未保存の Level があると、移行の後の読み直しで変更が消える(保存すると古いパスで上書きされる)ので行わない
		const bool isDirty = context.IsDirty();
		if (isDirty) {
			ImGui::TextColored(ERROR_TEXT_COLOR, "The level has unsaved changes. Save or discard them first.");
		} else if (!context.GetCurrentPath().empty()) {
			ImGui::Text("The open level is reloaded after the conversion: %s", context.GetCurrentPath().c_str());
		}

		// Prefab エディタは変更の有無を持たず、閉じても編集中の木を持ったままなので、移行の後に読み直す(未保存の内容は捨てる)。
		// 表示・非表示に関係なく、持っているファイルがあれば知らせる
		const std::string prefabEditorFile = aq::AppHost::Get().GetPrefabEditorHeldFile();
		if (!prefabEditorFile.empty()) {
			ImGui::TextColored(ERROR_TEXT_COLOR, "Unsaved changes in the Prefab Editor will be discarded.");
			ImGui::Text("It is reloaded after the conversion: %s", prefabEditorFile.c_str());
		}
		ImGui::Spacing();

		ImGui::BeginDisabled(isDirty || context.HasPendingFileRequest());
		if (ImGui::Button("Convert")) {
			ConvertReferencesToGuid(context);
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("Cancel")) {
			ImGui::CloseCurrentPopup();
		}

		ImGui::EndPopup();
	}


	void ContentBrowserPanel::ConvertReferencesToGuid(EditorContext& context)
	{
		// 確認の後に変わっていたら行わない
		if (aq::AppHost::Get().GetRunMode() != aq::RunMode::Edit || context.IsDirty() || context.HasPendingFileRequest()) return;

		// 走査の後に足したファイルにも GUID を作ってから、表(.meta とマニフェスト)で直す
		database_.Refresh();
		const AssetMigrationResult result = AssetMigration::MigrateFolder(database_.GetRoot(),
			[this](const std::string& path)
			{
				return database_.FindGuid(path);
			});
		AssetMigration::LogResult(result);

		if (result.WrittenCount() > 0) {
			// 開いている Level を読み直す(変更が無いことは上で確かめた。読み直しは次のフレームの先頭)
			if (!context.GetCurrentPath().empty()) {
				context.RequestOpen(context.GetCurrentPath());
			}
			// Prefab エディタのファイルをディスクから読み直す(古いパスの参照のまま保存されないように)
			// (表示は変えない。持っていなければ何もしない)
			const std::string prefabEditorFile = aq::AppHost::Get().GetPrefabEditorHeldFile();
			if (!prefabEditorFile.empty() && !aq::AppHost::Get().ReloadPrefabEditorHeldFile()) {
				aq::StartupLog(("[editor] asset migration: failed to reload the prefab editor: " + prefabEditorFile).c_str());
			}
		}

		// 直せなかったもの・BOM 付き・失敗があれば、ブラウザの上にも出す(詳細は Console)
		const int problems = result.UnresolvedCount() + result.SkippedBomCount() + result.FailedCount();
		if (problems > 0) {
			errorText_ = "Converted " + std::to_string(result.ConvertedCount()) + " reference(s) in " + std::to_string(result.WrittenCount())
			           + " file(s). " + std::to_string(result.UnresolvedCount()) + " unresolved, " + std::to_string(result.SkippedBomCount())
			           + " skipped (BOM), " + std::to_string(result.FailedCount()) + " failed. See the Console.";
		} else {
			errorText_.clear();
		}
		isRefreshRequested_ = true;
	}


	void ContentBrowserPanel::DrawCopyPathMenu(const std::string& path)
	{
		if (!ImGui::BeginPopupContextItem("ContentBrowserContext")) return;

		if (ImGui::MenuItem("Copy Path")) {
			ImGui::SetClipboardText(path.c_str());
		}
		ImGui::EndPopup();
	}


	bool ContentBrowserPanel::IsInsideFolder(const std::string& path, const std::string& folderPath)
	{
		if (path == folderPath) return true;
		return path.size() > folderPath.size()
		    && path.compare(0, folderPath.size(), folderPath) == 0
		    && path[folderPath.size()] == '/';
	}
}
