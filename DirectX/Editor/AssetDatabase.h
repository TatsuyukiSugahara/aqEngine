#pragma once
#include <map>
#include <string>


namespace editor
{
	/**
	 * AssetDatabase::Refresh の結果の件数
	 */
	struct AssetDatabaseRefreshResult
	{
		int  createdMetas    = 0;       // 新しく作った .meta の数
		int  reassignedGuids = 0;       // GUID を振り直した数(不正な GUID・重複した GUID)
		int  orphanMetas     = 0;       // 本体の無い .meta の数(消さずにログへ出す)
		bool manifestWritten = false;   // マニフェストを書き直したか(内容が同じなら書かない)
	};




	/**
	 * アセットの GUID と .meta、マニフェストの管理(E13a)。
	 * 根の下のファイルを走査し、.meta の無いファイルへ GUID を作って <ファイル名>.meta を書き、
	 * GUID ⇔ パスの表から <根>/AssetManifest.json を作る。.meta を作るのはエディタだけ(ゲームは読まない)。
	 * 表のパスは "Assets/" + 根からの相対パス('/' 区切り)。ImGui に依らない
	 */
	class AssetDatabase
	{
	public:
		/** 既定の根(AssetCatalog と同じ) */
		static constexpr const char* DEFAULT_ROOT = "Assets";

		/** 根の直下に置くマニフェストのファイル名 */
		static constexpr const char* MANIFEST_NAME = "AssetManifest.json";


	private:
		/** 根のパス('/' 区切り) */
		std::string root_ = DEFAULT_ROOT;

		/** パス("Assets/…") → GUID */
		std::map<std::string, std::string> pathToGuid_;

		/** GUID → パス("Assets/…")。マニフェストの並び(GUID 順)になる */
		std::map<std::string, std::string> guidToPath_;

		/** 一度でも Refresh したか */
		bool isLoaded_ = false;


	public:
		AssetDatabase() = default;
		explicit AssetDatabase(const std::string& root);

		/**
		 * 根を走査して .meta とマニフェストを整える。
		 * @param reloadRuntime true なら最後に aq::res::AssetManifest::Reload() を呼ぶ
		 */
		AssetDatabaseRefreshResult Refresh(bool reloadRuntime = true);

		/**
		 * ファイル 1 つを登録する(.meta を作り、マニフェストを書き直す)。
		 * @param path "Assets/…" 形式
		 * @return GUID(既にあればそれ)。登録できなければ空文字列
		 */
		std::string Register(const std::string& path, bool reloadRuntime = true);

		/** "Assets/…" のパスの GUID。無ければ空 */
		std::string FindGuid(const std::string& path) const;

		/** GUID の "Assets/…" のパス。無ければ空 */
		std::string FindPath(const std::string& guid) const;


	public:
		inline const std::string& GetRoot() const { return root_; }


	public:
		/** 128 ビットの乱数を小文字の 16 進 32 文字にして返す */
		static std::string GenerateGuid();


	private:
		/** 表から作ったマニフェストの文字列を、内容が変わっていれば書く。書いたら true */
		bool WriteManifestIfChanged();
	};
}
