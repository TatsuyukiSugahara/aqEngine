#pragma once
#include "ECS/FieldAttr.h"
#include "Util/SimpleJson.h"
#include <cstdint>
#include <functional>
#include <string>
#include <vector>


namespace editor
{
	/**
	 * 参照の置き場所(AssetMigration::RemapReferences が置き換えの関数へ渡す)
	 */
	enum class AssetRefSite : uint8_t
	{
		ComponentField,    // コンポーネントのパスのフィールド(FieldPath + Asset(kind))。基準を持たない "Assets/…"
		PrefabReference,   // 参照ノード / override で足した子の "prefab"。ファイルのフォルダ基準
		SubLevel,          // subLevels[].level(文字列)。ファイルのフォルダ基準
		AnimationClip,     // Animation の clips[].path。"Assets/…" か "<パス>#<クリップ>"
	};


	/**
	 * 参照の置き換えの関数。value をその場で書き換え、書き換えたら true。
	 * kind はコンポーネントのフィールドの属性(参照ノードは Prefab、サブ Level は Level、クリップは None)
	 */
	using AssetRefReplaceFn = std::function<bool(std::string& value, AssetRefSite site, aq::ecs::AssetKind kind)>;




	/**
	 * 1 ファイルの移行の結果
	 */
	struct AssetMigrationFileResult
	{
		std::string              path;                 // 実際のファイルのパス('/' 区切り)
		int                      converted   = 0;      // GUID に直した参照の数
		std::vector<std::string> unresolved;           // GUID に直せなかったパス(元の文字列)
		bool                     written     = false;  // ファイルを書き直したか(直したものが無ければ書かない)
		bool                     skippedBom  = false;  // BOM 付きなので移行しなかった
		bool                     failed      = false;  // 読めない・解析できない・書けない
		std::string              error;                // failed の理由(英語。Console に出す)
	};




	/**
	 * フォルダ全体の移行の結果
	 */
	struct AssetMigrationResult
	{
		std::vector<AssetMigrationFileResult> files;   // 対象のファイル(.level.json / .prefab.json)すべて。パスの辞書順

		int WrittenCount() const;
		int ConvertedCount() const;
		int UnresolvedCount() const;
		int SkippedBomCount() const;
		int FailedCount() const;
	};




	/**
	 * 既存の Level / Prefab の参照を GUID に移行する(設計書/エディタ/E13_アセットGUID.md 4. の「既存データの移行」)。
	 * 3 種の参照(コンポーネントのパスのフィールド、参照ノード / 足した子の prefab とサブ Level、Animation のクリップ)の
	 * 置き換えを RemapReferences 1 つにまとめる(試験の逆変換 GUID → パスにも同じ関数を使う)。ImGui に依らない
	 */
	class AssetMigration final
	{
	public:
		/** パス("Assets/…")→ GUID。無ければ空 */
		using FindGuidFn = std::function<std::string(const std::string& assetPath)>;

		/** GUID → パス("Assets/…")。無ければ空 */
		using FindPathFn = std::function<std::string(const std::string& guid)>;


	public:
		/**
		 * json(Level のルートか Prefab のノード)の中の参照をすべて replace に渡して書き換える。
		 * - ノードの "prefab"、"components" / "addedComponents"、"children"、"overrides"(中も同じ規則)を再帰でたどる。
		 * - Level の "entities"(ノード)と "subLevels"(文字列の "level"、インラインの "level" は Level として再帰)。
		 * - コンポーネントは「JSON → 既定値の写し → remapAssetRefsPtr → serializePtr」で、書き換わったキーのうち
		 *   元の JSON にあるキーだけを書き戻す。登録されていない型・remapAssetRefsPtr の無い型・パス以外のキーはそのまま。
		 * - Animation は専用のシリアライズなので、"clips" の各 "path" を JSON のまま replace に渡す。
		 * @return 書き換えた参照の数
		 */
		static int RemapReferences(aq::util::JsonValue& json, const AssetRefReplaceFn& replace);

		/**
		 * パス → GUID の置き換えの関数を作る(移行用)。
		 * baseDir は参照ノードとサブ Level の基準("Assets/…" の形のフォルダ。Level / Prefab の JoinPath と同じ規則で結合して FindGuid する)。
		 * GUID の参照・空の文字列・'/' も '.' も含まない文字列(InstancedStaticMesh の名前)は触れない。
		 * 直せないパスは unresolved(nullptr でなければ)の末尾に足す
		 */
		static AssetRefReplaceFn MakeToGuidReplacer(const std::string& baseDir, const FindGuidFn& findGuid, std::vector<std::string>* unresolved);

		/**
		 * GUID → パスの置き換えの関数を作る(試験の逆変換用)。
		 * 参照ノードとサブ Level は baseDir からの相対パスに戻す。表に無い GUID は触れない
		 */
		static AssetRefReplaceFn MakeToPathReplacer(const std::string& baseDir, const FindPathFn& findPath);

		/**
		 * ファイル 1 つを移行する。読んだときの改行(CRLF / LF)と先頭のコメントを保ち、
		 * JsonSerializer::WriteFileAtomic で書く。BOM 付きは移行しない(skippedBom)。直したものが無ければ書かない。
		 * @param filePath 実際のファイルのパス
		 * @param baseDir  参照の基準("Assets/…" の形のフォルダ。ファイルのあるフォルダ)
		 * @return 失敗(failed)でなければ true
		 */
		static bool MigrateFile(const std::string& filePath, const std::string& baseDir, const FindGuidFn& findGuid,
		                        AssetMigrationFileResult& outResult);

		/**
		 * root(AssetDatabase の根。表のパスでは "Assets" になる)の下の .level.json / .prefab.json をすべて移行する。
		 * '.' で始まる名前は対象外
		 */
		static AssetMigrationResult MigrateFolder(const std::string& root, const FindGuidFn& findGuid);

		/** 結果を Console(StartupLog)へ出す。直せないパスは件数とファイル名、BOM 付き・失敗はファイル名 */
		static void LogResult(const AssetMigrationResult& result);
	};
}
