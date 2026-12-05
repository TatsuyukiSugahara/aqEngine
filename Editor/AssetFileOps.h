#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>


namespace editor
{
	class AssetDatabase;




	/**
	 * ファイル操作の結果の種類
	 */
	enum class AssetFileOpStatus : uint8_t
	{
		Succeeded,        // 終わった
		InvalidPath,      // 対象が無い・根そのもの・根の外・.meta かマニフェスト
		InvalidName,      // 名前が使えない(空・区切り文字・'.' で始まる・拡張子を変える など)
		AlreadyExists,    // 先に同じ名前がある(本体か .meta)
		OutsideRoot,      // Assets の外へは移せない
		IntoItself,       // フォルダを自分(かその中)へ移す
		OpenFile,         // 開いているファイル(かそれを含むフォルダ)
		Loading,          // 読み込み中のアセットがある
		Failed,           // ファイル操作に失敗した(本体は元のまま・元に戻した)
		RollbackFailed,   // .meta を動かせず、本体を元に戻すのにも失敗した(AssetDatabase::Refresh をしない)
	};




	/**
	 * ファイル操作 1 回の結果
	 */
	struct AssetFileOpResult
	{
		AssetFileOpStatus        status          = AssetFileOpStatus::Failed;
		std::string              message;                  // 理由・注意(英語。ステータスに出す。成功で注意が無ければ空)
		std::string              newPath;                  // 操作の後のパス(フォルダ作成・名前の変更・移動。RollbackFailed では本体の今のパス)
		bool                     changed         = false;  // ディスクが変わったか(変わったら AssetCatalog::Refresh を行う)
		bool                     refreshDatabase = false;  // AssetDatabase::Refresh を行ってよいか(RollbackFailed では false)
		bool                     metaLeft        = false;  // 削除で .meta を消せず、孤立した .meta が残った
		std::vector<std::string> invalidatedPaths;         // 実行時のキャッシュを消した古いパス(フォルダなら中のすべてのファイル)
		std::string              stuckBodyPath;            // RollbackFailed: 本体の今のパス
		std::string              stuckMetaPath;            // RollbackFailed: .meta の今のパス

		inline bool IsSucceeded() const { return status == AssetFileOpStatus::Succeeded; }
	};




	/**
	 * 実行時に依る判定と後始末(試験で差し替えられるように関数で受け取る)
	 */
	struct AssetFileOpsHooks
	{
		/** path(ファイル)が読み込み中か。空なら読み込み中は無いものとする */
		std::function<bool(const std::string& path)> isLoading;

		/** path(操作した古いファイルのパス)の実行時のキャッシュを消す。空なら何もしない */
		std::function<void(const std::string& path)> invalidate;

		/**
		 * 試験用: 名前の変更・移動で、本体を移した後・.meta を移す前に呼ぶ(移す先をふさいで .meta の失敗と元に戻す処理を試す)。
		 * エディタは使わない(空)
		 */
		std::function<void()> beforeMetaMove;
	};




	/**
	 * 参照の走査の結果(どちらもパスの辞書順。操作の対象のファイル自身は含めない)
	 */
	struct AssetReferenceScan
	{
		std::vector<std::string> guidReferencers;   // GUID の文字列を含む .level.json / .prefab.json
		std::vector<std::string> pathReferencers;   // "Assets/…" のパスかファイル名を含む .json / .particle(完全な一覧ではない)
	};




	/**
	 * コンテンツブラウザのファイル操作(設計書/エディタ/E13_アセットGUID.md 5. 6.)。
	 * パスは AssetCatalog と同じ「根 + '/' + 根からの相対パス」('/' 区切り。既定の根では "Assets/…")。
	 * 本体と <名前>.meta を一緒に動かし、同じ名前(本体か .meta)・根の外・開いているファイル・読み込み中は断る。
	 * Level / Prefab の JSON は書き換えない(GUID の参照は名前の変更・移動で変わらない)。
	 * std::filesystem を error_code で使い、例外を出さない。ImGui に依らない
	 */
	class AssetFileOps
	{
	public:
		/** 既定の根(AssetCatalog と同じ) */
		static constexpr const char* DEFAULT_ROOT = "Assets";

		/** 作るフォルダの名前(空きが無ければ " 1"、" 2"… を付ける) */
		static constexpr const char* NEW_FOLDER_NAME = "New Folder";


	private:
		/** 根のパス('/' 区切り) */
		std::string root_ = DEFAULT_ROOT;


	public:
		AssetFileOps() = default;
		explicit AssetFileOps(const std::string& root);

		/** parentFolder(根か根の下のフォルダ)に "New Folder"(空きの名前)を作る */
		AssetFileOpResult CreateFolder(const std::string& parentFolder) const;

		/**
		 * path(ファイルかフォルダ)の名前を newName にする。ファイルは拡張子を変えられない。本体と .meta を一緒に rename する。
		 * @param openPaths 開いているファイルのパス(Level・Prefab エディタ)。それ自身とそれを含むフォルダへの操作を断る
		 */
		AssetFileOpResult Rename(const std::string& path, const std::string& newName,
		                         const std::vector<std::string>& openPaths, const AssetFileOpsHooks& hooks) const;

		/** path(ファイルかフォルダ)を destFolder(根か根の下のフォルダ)へ移す。本体と .meta を一緒に移す */
		AssetFileOpResult Move(const std::string& path, const std::string& destFolder,
		                       const std::vector<std::string>& openPaths, const AssetFileOpsHooks& hooks) const;

		/** path(ファイルかフォルダ)を消す(ごみ箱を通さない)。本体 → .meta の順。フォルダは中身ごと */
		AssetFileOpResult Delete(const std::string& path,
		                         const std::vector<std::string>& openPaths, const AssetFileOpsHooks& hooks) const;

		/**
		 * path(ファイルかフォルダ)を参照しているかもしれないファイルを根の下から集める。
		 * GUID: database の GUID の文字列を含む .level.json / .prefab.json。
		 * パス: "Assets/…" のパスかファイル名を含む .json / .particle(マニフェストと .meta は見ない)。フォルダは中のすべてのファイルについて
		 */
		AssetReferenceScan ScanReferences(const std::string& path, const AssetDatabase& database) const;

		/** path がファイルならそれ 1 つ、フォルダなら中のすべてのファイル(.meta は除く)。パスの辞書順 */
		std::vector<std::string> CollectFiles(const std::string& path) const;

		/** 根の下のパスを "Assets/…"(マニフェストと AssetDatabase のパス)にする。根の下でなければ空 */
		std::string ToAssetPath(const std::string& path) const;


	public:
		inline const std::string& GetRoot() const { return root_; }


	public:
		/**
		 * ファイルの名前の変えられない拡張子(.prefab.json / .level.json はそのまま、ほかは最後の '.' から。無ければ空)。
		 * 名前の変更の入力は、これを除いた部分だけを編集させる
		 */
		static std::string GetFixedExtension(const std::string& fileName);

		/**
		 * エンジンの判定と後始末(ResourceManager::IsLoadingPath、PrefabRegistry / LevelRegistry::Invalidate、
		 * ResourceManager::InvalidatePath、InstancedStaticMesh::InvalidatePath)。メインスレッドで ECS の反復の外から使う
		 */
		static AssetFileOpsHooks MakeEngineHooks();


	private:
		/** path を '/' 区切りにして、根の下(根を含む)にあれば根からの相対パス('' は根)を outRelative に入れて true */
		bool ToRelative(const std::string& path, std::string& outRelative) const;

		/** 根からの相対パスを、根を付けたパスにする */
		std::string FromRelative(const std::string& relative) const;

		/** Rename / Move の共通部分(移す先のパスが決まった後) */
		AssetFileOpResult MoveTo(const std::string& path, const std::string& destPath,
		                         const std::vector<std::string>& openPaths, const AssetFileOpsHooks& hooks) const;

		/** 開いているファイル・読み込み中を確かめる。断るなら outResult に入れて false */
		bool CheckBusy(const std::string& path, const std::vector<std::string>& files,
		               const std::vector<std::string>& openPaths, const AssetFileOpsHooks& hooks, AssetFileOpResult& outResult) const;
	};
}
