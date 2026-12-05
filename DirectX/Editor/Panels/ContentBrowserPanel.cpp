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
#include <cstring>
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

		/** ファイル操作のモーダルの名前 */
		static constexpr const char* RENAME_POPUP_NAME   = "Rename Asset";
		static constexpr const char* MOVE_POPUP_NAME     = "Move Asset";
		static constexpr const char* DELETE_POPUP_NAME   = "Delete Asset";
		static constexpr const char* FILE_OP_ERROR_POPUP_NAME = "Asset Operation Failed";

		/** 一覧の項目(サブフォルダ・種類の無いファイル)の移動の荷物の種類名(種類のあるファイルは AQ_ASSET を使う) */
		static constexpr const char* BROWSER_ITEM_DRAG_PAYLOAD = "AQ_BROWSER_ITEM";

		/** 参照の一覧に出す最大の行数(超えた分は件数だけ出す) */
		static constexpr size_t MAX_REFERENCE_LINES = 20;

		/** 名前の変更の入力欄の幅 */
		static constexpr float RENAME_INPUT_WIDTH = 300.0f;


		/** 一覧の項目の移動の荷物(ImGui が写しを持つので固定長。NUL で終わる) */
		struct BrowserItemPayload
		{
			static constexpr size_t PATH_CAPACITY = 512;
			char path[PATH_CAPACITY] = {};
		};


		/** パスの親のフォルダ(無ければ空) */
		std::string ParentFolderOf(const std::string& path)
		{
			const size_t slash = path.find_last_of('/');
			return slash == std::string::npos ? std::string() : path.substr(0, slash);
		}


		/** パスの最後の名前 */
		std::string NameOf(const std::string& path)
		{
			const size_t slash = path.find_last_of('/');
			return slash == std::string::npos ? path : path.substr(slash + 1);
		}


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

			// F2 で名前の変更(今のフォルダで選んでいるファイル、無ければ選んでいるフォルダ。根は変えない)
			if (CanOperateFiles(context) && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)
			    && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F2, false)) {
				if (!selectedFilePath_.empty() && ParentFolderOf(selectedFilePath_) == selectedFolderPath_) {
					BeginRename(context, selectedFilePath_, false);
				} else if (selectedFolderPath_ != catalog_.GetTree().path) {
					BeginRename(context, selectedFolderPath_, true);
				}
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

		// ファイル操作(E13c)。木をたどる途中では木を読み直せないので、確認の要らない操作もここで行う
		ProcessPendingFileOps(context);
		switch (std::exchange(openFileOpPopup_, FileOpKind::None)) {
		case FileOpKind::Rename: ImGui::OpenPopup(RENAME_POPUP_NAME); break;
		case FileOpKind::Move:   ImGui::OpenPopup(MOVE_POPUP_NAME);   break;
		case FileOpKind::Delete: ImGui::OpenPopup(DELETE_POPUP_NAME); break;
		default:                 break;
		}
		if (openFileOpErrorPopup_) {
			openFileOpErrorPopup_ = false;
			ImGui::OpenPopup(FILE_OP_ERROR_POPUP_NAME);
		}
		DrawRenamePopup(context);
		DrawMovePopup(context);
		DrawDeletePopup(context);
		DrawFileOpErrorPopup();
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
		// 一覧の項目をこのフォルダへ移す(E13c)と、右クリックのメニュー
		AcceptMoveDrop(context, folder.path);
		DrawFolderContextMenu(context, folder);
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
			DrawEntries(context, *folder);
		}
		// 一覧の空いた所の右クリックで、今のフォルダにフォルダを作る(項目の上では各項目のメニューを出す)
		if (CanOperateFiles(context)
		    && ImGui::BeginPopupContextWindow("EntriesContext", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
			if (ImGui::MenuItem("New Folder")) {
				pendingCreateFolder_ = selectedFolderPath_;
			}
			ImGui::EndPopup();
		}
		ImGui::EndChild();
		// 一覧の空いた所(子ウィンドウ全体)も、今のフォルダのドロップ先にする(項目はドロップ先ではないので重ならない)
		AcceptNodeDrop(context, selectedFolderPath_);
	}


	void ContentBrowserPanel::DrawEntries(EditorContext& context, const AssetFolder& folder)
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
			// 左の木のフォルダへドラッグして移す(Edit のときだけ)
			if (CanOperateFiles(context)) {
				BeginBrowserItemDrag(child.path, child.name);
			}
			DrawItemContextMenu(context, child.path, true);
			ImGui::PopID();
		}

		// ファイル
		for (const AssetEntry& entry : folder.files) {
			if (!filter_.PassFilter(entry.name.c_str())) continue;
			DrawFileEntry(context, entry);
		}
	}


	void ContentBrowserPanel::DrawFileEntry(EditorContext& context, const AssetEntry& entry)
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
		} else if (entry.kind == aq::ecs::AssetKind::None && CanOperateFiles(context)) {
			// 種類の無いファイルは、左の木のフォルダへの移動のためだけにドラッグ元にする(種類のあるファイルは上の AQ_ASSET で移せる)
			BeginBrowserItemDrag(entry.path, entry.name);
		}

		DrawItemContextMenu(context, entry.path, false);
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


	void ContentBrowserPanel::DrawItemContextMenu(EditorContext& context, const std::string& path, const bool isFolder)
	{
		if (!ImGui::BeginPopupContextItem("ContentBrowserContext")) return;

		if (ImGui::MenuItem("Copy Path")) {
			ImGui::SetClipboardText(path.c_str());
		}
		// ファイル操作は Edit のときだけ出す
		if (CanOperateFiles(context)) {
			ImGui::Separator();
			if (ImGui::MenuItem("Rename", "F2")) {
				BeginRename(context, path, isFolder);
			}
			if (ImGui::MenuItem("Delete")) {
				BeginDelete(context, path, isFolder);
			}
		}
		ImGui::EndPopup();
	}


	void ContentBrowserPanel::DrawFolderContextMenu(EditorContext& context, const AssetFolder& folder)
	{
		if (!CanOperateFiles(context)) return;
		// 木のノードの ID(直前の項目)で開く(兄弟のノードとメニューを分ける)
		if (!ImGui::BeginPopupContextItem(nullptr)) return;

		if (ImGui::MenuItem("New Folder")) {
			pendingCreateFolder_ = folder.path;
		}
		// 根は名前を変えたり消したりしない
		if (folder.path != catalog_.GetTree().path) {
			if (ImGui::MenuItem("Rename")) {
				BeginRename(context, folder.path, true);
			}
			if (ImGui::MenuItem("Delete")) {
				BeginDelete(context, folder.path, true);
			}
		}
		ImGui::EndPopup();
	}


	void ContentBrowserPanel::BeginBrowserItemDrag(const std::string& path, const std::string& label)
	{
		if (!ImGui::BeginDragDropSource(ImGuiDragDropFlags_None)) return;

		// 荷物に入らない長さのパスは置かない
		if (!path.empty() && path.size() < BrowserItemPayload::PATH_CAPACITY) {
			BrowserItemPayload payload;
			std::memcpy(payload.path, path.c_str(), path.size() + 1);
			ImGui::SetDragDropPayload(BROWSER_ITEM_DRAG_PAYLOAD, &payload, sizeof(payload));
			ImGui::TextUnformatted(label.c_str());
		}
		ImGui::EndDragDropSource();
	}


	void ContentBrowserPanel::AcceptMoveDrop(EditorContext& context, const std::string& folderPath)
	{
		if (!CanOperateFiles(context)) return;
		if (!ImGui::BeginDragDropTarget()) return;

		// 一覧の種類のあるファイル(AQ_ASSET)と、サブフォルダ・種類の無いファイル(AQ_BROWSER_ITEM)を受ける
		std::string path;
		const ImGuiPayload* peek = ImGui::GetDragDropPayload();
		if (peek != nullptr && peek->IsDataType(aq::editor::ASSET_DRAG_PAYLOAD)
		    && peek->DataSize == static_cast<int>(sizeof(aq::editor::AssetDragPayload))) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(aq::editor::ASSET_DRAG_PAYLOAD)) {
				const aq::editor::AssetDragPayload* data = static_cast<const aq::editor::AssetDragPayload*>(payload->Data);
				path.assign(data->path, strnlen(data->path, aq::editor::AssetDragPayload::PATH_CAPACITY));
			}
		} else if (peek != nullptr && peek->IsDataType(BROWSER_ITEM_DRAG_PAYLOAD)
		           && peek->DataSize == static_cast<int>(sizeof(BrowserItemPayload))) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(BROWSER_ITEM_DRAG_PAYLOAD)) {
				const BrowserItemPayload* data = static_cast<const BrowserItemPayload*>(payload->Data);
				path.assign(data->path, strnlen(data->path, BrowserItemPayload::PATH_CAPACITY));
			}
		}
		ImGui::EndDragDropTarget();

		if (!path.empty()) {
			BeginMove(context, path, folderPath);
		}
	}


	bool ContentBrowserPanel::CanOperateFiles(const EditorContext& context) const
	{
		// Play / Pause 中は出さない。Level の開く・保存の要求が残っている間は、開いているファイルが決まらないので行わない
		return aq::AppHost::Get().GetRunMode() == aq::RunMode::Edit && !context.HasPendingFileRequest();
	}


	void ContentBrowserPanel::BeginRename(EditorContext& context, const std::string& path, const bool isFolder)
	{
		if (!CanOperateFiles(context)) return;

		fileOpKind_       = FileOpKind::Rename;
		fileOpPath_       = path;
		fileOpIsFolder_   = isFolder;
		fileOpDestFolder_.clear();
		fileOpReferences_ = fileOps_.ScanReferences(path, database_);

		// ファイルは拡張子を除いた部分だけを編集させる(拡張子は変えられない)
		const std::string name = NameOf(path);
		renameExtension_ = isFolder ? std::string() : AssetFileOps::GetFixedExtension(name);
		const std::string stem = name.substr(0, name.size() - renameExtension_.size());
		const size_t length = (stem.size() < sizeof(renameBuffer_) - 1) ? stem.size() : sizeof(renameBuffer_) - 1;
		std::memcpy(renameBuffer_, stem.c_str(), length);
		renameBuffer_[length] = '\0';

		openFileOpPopup_ = FileOpKind::Rename;
	}


	void ContentBrowserPanel::BeginDelete(EditorContext& context, const std::string& path, const bool isFolder)
	{
		if (!CanOperateFiles(context)) return;

		fileOpKind_       = FileOpKind::Delete;
		fileOpPath_       = path;
		fileOpIsFolder_   = isFolder;
		fileOpDestFolder_.clear();
		fileOpReferences_ = fileOps_.ScanReferences(path, database_);
		openFileOpPopup_  = FileOpKind::Delete;
	}


	void ContentBrowserPanel::BeginMove(EditorContext& context, const std::string& path, const std::string& destFolder)
	{
		if (!CanOperateFiles(context)) return;
		// 元のフォルダ・自分自身へ落としたときは何もしない
		if (ParentFolderOf(path) == destFolder || path == destFolder) return;

		// パスで参照しているかもしれないファイルがあれば、参考として並べて確かめる(無ければそのまま移す)
		const AssetReferenceScan references = fileOps_.ScanReferences(path, database_);
		if (references.pathReferencers.empty()) {
			pendingMovePath_ = path;
			pendingMoveDest_ = destFolder;
			return;
		}

		fileOpKind_       = FileOpKind::Move;
		fileOpPath_       = path;
		fileOpIsFolder_   = false;
		fileOpDestFolder_ = destFolder;
		fileOpReferences_ = references;
		openFileOpPopup_  = FileOpKind::Move;
	}


	void ContentBrowserPanel::ProcessPendingFileOps(EditorContext& context)
	{
		const std::string createParent = std::exchange(pendingCreateFolder_, std::string());
		const std::string movePath     = std::exchange(pendingMovePath_, std::string());
		const std::string moveDest     = std::exchange(pendingMoveDest_, std::string());
		if (!CanOperateFiles(context)) return;

		if (!createParent.empty()) {
			const AssetFileOpResult result = fileOps_.CreateFolder(createParent);
			FinishFileOp(context, std::string(), result);
			if (result.IsSucceeded()) {
				// 作ったフォルダが木で見えるように、親まで開く
				revealFolderPath_ = result.newPath;
			}
		}
		if (!movePath.empty()) {
			FinishFileOp(context, movePath, fileOps_.Move(movePath, moveDest, context.GetOpenFilePaths(), AssetFileOps::MakeEngineHooks()));
		}
	}


	void ContentBrowserPanel::DrawRenamePopup(EditorContext& context)
	{
		if (!ImGui::BeginPopupModal(RENAME_POPUP_NAME, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;

		// 再生が始まったら閉じる(Edit のときだけ行う)
		if (!CanOperateFiles(context) || fileOpKind_ != FileOpKind::Rename) {
			ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
			return;
		}

		ImGui::Text("Rename: %s", fileOpPath_.c_str());
		if (ImGui::IsWindowAppearing()) {
			ImGui::SetKeyboardFocusHere();
		}
		ImGui::SetNextItemWidth(RENAME_INPUT_WIDTH);
		const bool entered = ImGui::InputText("##RenameName", renameBuffer_, sizeof(renameBuffer_), ImGuiInputTextFlags_EnterReturnsTrue);
		if (!renameExtension_.empty()) {
			ImGui::SameLine();
			ImGui::TextUnformatted(renameExtension_.c_str());
		}
		if (!fileOpIsFolder_) {
			ImGui::TextDisabled("The extension cannot be changed.");
		}
		ImGui::Spacing();

		DrawReferenceList(fileOpReferences_, false);
		ImGui::Spacing();

		if (ImGui::Button("Rename") || entered) {
			const std::string newName = std::string(renameBuffer_) + renameExtension_;
			// 名前が変わっていなければ何もしない
			if (newName != NameOf(fileOpPath_)) {
				FinishFileOp(context, fileOpPath_,
					fileOps_.Rename(fileOpPath_, newName, context.GetOpenFilePaths(), AssetFileOps::MakeEngineHooks()));
			}
			fileOpKind_ = FileOpKind::None;
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
			fileOpKind_ = FileOpKind::None;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}


	void ContentBrowserPanel::DrawMovePopup(EditorContext& context)
	{
		if (!ImGui::BeginPopupModal(MOVE_POPUP_NAME, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;

		if (!CanOperateFiles(context) || fileOpKind_ != FileOpKind::Move) {
			ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
			return;
		}

		ImGui::Text("Move: %s", fileOpPath_.c_str());
		ImGui::Text("To:   %s", fileOpDestFolder_.c_str());
		ImGui::Spacing();

		DrawReferenceList(fileOpReferences_, false);
		ImGui::Spacing();

		if (ImGui::Button("Move")) {
			FinishFileOp(context, fileOpPath_,
				fileOps_.Move(fileOpPath_, fileOpDestFolder_, context.GetOpenFilePaths(), AssetFileOps::MakeEngineHooks()));
			fileOpKind_ = FileOpKind::None;
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel")) {
			fileOpKind_ = FileOpKind::None;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}


	void ContentBrowserPanel::DrawDeletePopup(EditorContext& context)
	{
		if (!ImGui::BeginPopupModal(DELETE_POPUP_NAME, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;

		if (!CanOperateFiles(context) || fileOpKind_ != FileOpKind::Delete) {
			ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
			return;
		}

		if (fileOpIsFolder_) {
			ImGui::Text("Delete the folder and everything in it: %s", fileOpPath_.c_str());
		} else {
			ImGui::Text("Delete: %s (and its .meta)", fileOpPath_.c_str());
		}
		ImGui::TextColored(ERROR_TEXT_COLOR, "The files are deleted permanently. They are NOT moved to the Recycle Bin. This cannot be undone.");
		ImGui::Spacing();

		DrawReferenceList(fileOpReferences_, true);
		ImGui::Spacing();

		if (ImGui::Button("Delete")) {
			FinishFileOp(context, fileOpPath_, fileOps_.Delete(fileOpPath_, context.GetOpenFilePaths(), AssetFileOps::MakeEngineHooks()));
			fileOpKind_ = FileOpKind::None;
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel")) {
			fileOpKind_ = FileOpKind::None;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}


	void ContentBrowserPanel::DrawFileOpErrorPopup()
	{
		if (!ImGui::BeginPopupModal(FILE_OP_ERROR_POPUP_NAME, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;

		ImGui::TextColored(ERROR_TEXT_COLOR, "The .meta could not be moved, and the file could not be moved back.");
		ImGui::Text("File: %s", fileOpErrorBody_.c_str());
		ImGui::Text("Meta: %s", fileOpErrorMeta_.c_str());
		ImGui::TextUnformatted("Asset GUIDs were NOT refreshed (a new GUID would break references).");
		ImGui::TextUnformatted("Put the .meta next to the file by hand, then press Refresh.");
		ImGui::Spacing();
		if (ImGui::Button("OK")) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}


	void ContentBrowserPanel::DrawReferenceList(const AssetReferenceScan& references, const bool withGuid)
	{
		const auto drawList = [](const std::vector<std::string>& paths)
			{
				if (paths.empty()) {
					ImGui::TextDisabled("  (none found)");
					return;
				}
				for (size_t i = 0; i < paths.size() && i < MAX_REFERENCE_LINES; ++i) {
					ImGui::BulletText("%s", paths[i].c_str());
				}
				if (paths.size() > MAX_REFERENCE_LINES) {
					ImGui::TextDisabled("  ... and %d more", static_cast<int>(paths.size() - MAX_REFERENCE_LINES));
				}
			};

		if (withGuid) {
			ImGui::TextUnformatted("Levels / prefabs that reference this asset by GUID:");
			drawList(references.guidReferencers);
			ImGui::Spacing();
		}
		ImGui::TextUnformatted("Files that may reference it by path (.json / .particle, for reference only; they are not rewritten):");
		drawList(references.pathReferencers);
		ImGui::TextDisabled("This list is not complete: relative paths (../) and folder-relative paths in .particle files are not matched.");
	}


	void ContentBrowserPanel::FinishFileOp(EditorContext& context, const std::string& oldPath, const AssetFileOpResult& result)
	{
		if (result.changed) {
			// 動かした・消したものを選んでいたら付け替える(消したら外す。フォルダは Refresh で根に戻る)
			if (!oldPath.empty()) {
				selectedFolderPath_ = ReplacePathPrefix(selectedFolderPath_, oldPath, result.newPath);
				selectedFilePath_   = ReplacePathPrefix(selectedFilePath_, oldPath, result.newPath);
			}

			if (result.refreshDatabase) {
				// マニフェストの書き直しと Reload、木の読み直し
				Refresh();
			} else {
				// .meta を戻せなかった。本体に新しい GUID が振られて参照が切れないよう、AssetDatabase::Refresh をしない
				catalog_.Refresh();
				if (selectedFolderPath_.empty() || catalog_.FindFolder(selectedFolderPath_) == nullptr) {
					selectedFolderPath_ = catalog_.GetTree().path;
				}
			}
			// 参照ノードの木のキャッシュを捨て、プレビューを作り直す(次のフレームの先頭)
			context.NotifyAssetFilesChanged();
		}

		if (result.status == AssetFileOpStatus::RollbackFailed) {
			fileOpErrorBody_      = result.stuckBodyPath;
			fileOpErrorMeta_      = result.stuckMetaPath;
			openFileOpErrorPopup_ = true;
		}

		// 失敗の理由・注意はブラウザの上に出す(成功で注意が無ければ消す)
		errorText_ = result.message;

		const std::string line = std::string("[editor] asset file op ") + (result.IsSucceeded() ? "done: " : "refused/failed: ")
		                       + (oldPath.empty() ? std::string() : oldPath + " -> ") + (result.newPath.empty() ? std::string("(none)") : result.newPath)
		                       + (result.message.empty() ? std::string() : " (" + result.message + ")");
		aq::StartupLog(line.c_str());
	}


	std::string ContentBrowserPanel::ReplacePathPrefix(const std::string& path, const std::string& oldPrefix, const std::string& newPrefix)
	{
		if (path.empty() || !IsInsideFolder(path, oldPrefix)) return path;
		if (newPrefix.empty()) return std::string();
		return newPrefix + path.substr(oldPrefix.size());
	}


	bool ContentBrowserPanel::IsInsideFolder(const std::string& path, const std::string& folderPath)
	{
		if (path == folderPath) return true;
		return path.size() > folderPath.size()
		    && path.compare(0, folderPath.size(), folderPath) == 0
		    && path[folderPath.size()] == '/';
	}
}
