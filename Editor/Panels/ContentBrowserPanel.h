#pragma once
#include "../AssetCatalog.h"
#include "../AssetDatabase.h"
#include "../AssetFileOps.h"
#include <imgui/imgui.h>
#include <cstdint>
#include <string>


namespace editor
{
	struct AssetFolder;
	struct AssetEntry;
	class EditorContext;




	/**
	 * コンテンツブラウザ(アセットのフォルダの木と一覧)。
	 * 左にフォルダの木、右に今のフォルダのパス・絞り込み・サブフォルダとファイルの列を出す。
	 * 種類のあるファイルはインスペクターのパスのフィールドへドラッグできる。
	 * ヒエラルキーのノードをフォルダへ落とすと Prefab を作って参照ノードに置き換える(コマンドは EditorContext へ Submit する)。
	 * Edit のときは右クリックで New Folder / Rename(F2)/ Delete、一覧の項目を左の木のフォルダへドラッグして移動できる
	 * (設計書/エディタ/E13_アセットGUID.md 5. 6.。ファイル操作そのものは AssetFileOps)。
	 * Level を開く要求は持つだけで、LevelFileMenu へ渡すのは EditorLayer が行う(パネルは他のパネルを呼ばない)
	 */
	class ContentBrowserPanel
	{
	public:
		/** ウィンドウ名。ドッキング配置は editor_layout.ini にこの名前で保存される */
		static constexpr const char* WINDOW_NAME = "Content Browser";


	private:
		/** 確認・入力のモーダルを出すファイル操作 */
		enum class FileOpKind : uint8_t
		{
			None,
			Rename,
			Move,
			Delete,
		};


	private:
		/** アセットの木。初めて描くときに読む */
		AssetCatalog catalog_;

		/** GUID と .meta、マニフェスト(catalog_ と同じ根。Refresh のたびに整える) */
		AssetDatabase database_;

		/** 選んでいるフォルダのパス(Refresh の後は FindFolder で確かめ、無ければ根に戻す) */
		std::string selectedFolderPath_;

		/** 左の木で、このパスまでのフォルダを次のフレームに開く(サブフォルダへ移った直後に使う。空なら何もしない) */
		std::string revealFolderPath_;

		/** 選んでいるファイルのパス */
		std::string selectedFilePath_;

		/** 取り出されていない Level を開く要求(パス。空なら無い) */
		std::string pendingOpenLevel_;

		/** ブラウザの上に赤で出す失敗の理由(空なら出さない)。次の成功・Refresh で消す */
		std::string errorText_;

		/** 名前の絞り込み(部分一致、大文字小文字を無視) */
		ImGuiTextFilter filter_;

		/** 次のフレームの先頭で木を読み直す */
		bool isRefreshRequested_ = false;

		/** 次の DrawPopups で参照の GUID への移行の確認を開く */
		bool openConvertPopup_ = false;

		/** ファイル操作(フォルダ作成・名前の変更・移動・削除。根は catalog_ と同じ) */
		AssetFileOps fileOps_;

		/** 次の DrawPopups で開くファイル操作のモーダル(None なら開かない) */
		FileOpKind openFileOpPopup_ = FileOpKind::None;

		/** モーダルで確認中の操作の対象・移す先(Move)・参照の走査の結果 */
		FileOpKind         fileOpKind_ = FileOpKind::None;
		std::string        fileOpPath_;
		bool               fileOpIsFolder_ = false;
		std::string        fileOpDestFolder_;
		AssetReferenceScan fileOpReferences_;

		/** 名前の変更の入力(ファイルは拡張子を除いた部分)と、変えられない拡張子 */
		char        renameBuffer_[256] = {};
		std::string renameExtension_;

		/** 次の DrawPopups の先頭で行う確認の要らない操作(木をたどり終えてから行うため。空なら無い) */
		std::string pendingCreateFolder_;
		std::string pendingMovePath_;
		std::string pendingMoveDest_;

		/** 次の DrawPopups で、.meta を戻せなかったときのエラーのモーダルを開く */
		bool        openFileOpErrorPopup_ = false;
		std::string fileOpErrorBody_;
		std::string fileOpErrorMeta_;

		/** ウィンドウを出すか */
		bool isOpen_ = true;


	public:
		/**
		 * ウィンドウを描く
		 * @param placeFloatingIfNew 配置の保存が無いとき、画面下の中央に浮かせて出すか
		 */
		void Draw(EditorContext& context, const bool placeFloatingIfNew);

		/** Level を開く要求を取り出す。要求が無ければ空文字列。取り出したら要求は空になる */
		std::string TakeOpenLevelRequest();

		/** メインメニューバーの Assets メニュー(Convert References to GUID)。Edit のときだけ選べる */
		void DrawAssetsMenu();

		/** Assets メニューのモーダル(メニューバーの外の ID の階層で、毎フレーム呼ぶ) */
		void DrawPopups(EditorContext& context);


	public:
		inline bool IsOpen() const               { return isOpen_; }
		inline void SetOpen(const bool isOpen)   { isOpen_ = isOpen; }


	private:
		/** 木を読み直し、選んでいたフォルダが無くなっていたら根に戻す */
		void Refresh();

		/** 左の列(フォルダの木) */
		void DrawFolderTree(EditorContext& context);

		/** 木の 1 フォルダとその子を描く */
		void DrawFolderNode(EditorContext& context, const AssetFolder& folder);

		/** 右の列(パス・Refresh・絞り込み・一覧) */
		void DrawContents(EditorContext& context);

		/** 右の列の一覧(サブフォルダとファイル) */
		void DrawEntries(EditorContext& context, const AssetFolder& folder);

		/** ファイル 1 件(選択・ツールチップ・ドラッグ元・ダブルクリック・右クリック) */
		void DrawFileEntry(EditorContext& context, const AssetEntry& entry);

		/**
		 * 直前の項目(フォルダの木の項目、一覧の子ウィンドウ)をヒエラルキーのノードのドロップ先にし、
		 * 落とされたら folderPath に Prefab を作って元のノードを参照ノードに置き換える。
		 * 受けられない荷物(Edit でない・参照ノード・editId が 0・今のモデルのノードでない)には AcceptDragDropPayload を呼ばない
		 */
		void AcceptNodeDrop(EditorContext& context, const std::string& folderPath);

		/** ファイルのダブルクリック(.level.json は Edit のときだけ要求を作る。.prefab.json は Prefab エディタで開く) */
		void OnFileDoubleClicked(const AssetEntry& entry);

		/**
		 * 参照の GUID への移行の確認のモーダル(設計書/エディタ/E13_アセットGUID.md 4.)。
		 * Level エディタが dirty なら行わせない。Prefab エディタのファイルは移行の後に読み直す(未保存の内容は捨てる)。Play / Pause になったら閉じる
		 */
		void DrawConvertPopup(EditorContext& context);

		/** 移行を行い、結果を Console へ出し、開いている Level と Prefab エディタのファイルを読み直す */
		void ConvertReferencesToGuid(EditorContext& context);

		/** 一覧の項目の右クリックのメニュー(Copy Path。Edit のときは Rename / Delete も) */
		void DrawItemContextMenu(EditorContext& context, const std::string& path, const bool isFolder);

		/** 左の木のフォルダの右クリックのメニュー(New Folder。根でなければ Rename / Delete も) */
		void DrawFolderContextMenu(EditorContext& context, const AssetFolder& folder);

		/** 一覧のサブフォルダ・ファイルをドラッグ元にする(種類のあるファイルは荷物 AQ_ASSET を DrawFileEntry が置く) */
		void BeginBrowserItemDrag(const std::string& path, const std::string& label);

		/** 直前の項目(左の木のフォルダ)を、一覧の項目の移動のドロップ先にする */
		void AcceptMoveDrop(EditorContext& context, const std::string& folderPath);

		/** ファイル操作を出してよいか(Edit で、Level の開く・保存の要求が無い) */
		bool CanOperateFiles(const EditorContext& context) const;

		/** 名前の変更・削除・移動の確認を始める(参照を走査し、次の DrawPopups でモーダルを開く) */
		void BeginRename(EditorContext& context, const std::string& path, const bool isFolder);
		void BeginDelete(EditorContext& context, const std::string& path, const bool isFolder);
		void BeginMove(EditorContext& context, const std::string& path, const std::string& destFolder);

		/** 確認の要らない操作(フォルダ作成、パスで参照しているかもしれないファイルが無い移動)を行う */
		void ProcessPendingFileOps(EditorContext& context);

		/** ファイル操作のモーダル(名前の変更・移動・削除・エラー) */
		void DrawRenamePopup(EditorContext& context);
		void DrawMovePopup(EditorContext& context);
		void DrawDeletePopup(EditorContext& context);
		void DrawFileOpErrorPopup();

		/** 参照の走査の結果を並べる(withGuid なら GUID で参照しているファイルも) */
		void DrawReferenceList(const AssetReferenceScan& references, const bool withGuid);

		/** ファイル操作の後始末(Refresh・選択の付け替え・版番号・ステータス) */
		void FinishFileOp(EditorContext& context, const std::string& oldPath, const AssetFileOpResult& result);

		/** path が oldPrefix 以下なら、その部分を newPrefix に替えたパス(newPrefix が空なら空)。以下でなければそのまま */
		static std::string ReplacePathPrefix(const std::string& path, const std::string& oldPrefix, const std::string& newPrefix);

		/** path が folderPath のフォルダ以下(自身を含む)か */
		static bool IsInsideFolder(const std::string& path, const std::string& folderPath);
	};
}
