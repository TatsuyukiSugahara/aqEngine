#pragma once
// 本ヘッダは AssetPath.h と同じく意図的に aq.h へ依存しない。
// Resource.h(全 TU に入る)と AssetPath.cpp の両方から include するため、
// 依存を <string> / <string_view> に留める(AssetPath.h 冒頭のコメントと同じ理由)。
#include <string>
#include <string_view>


namespace aq
{
	namespace res
	{
		/**
		 * アセットの GUID とマニフェストによる参照の解決
		 *
		 * GUID は 128 ビットの乱数を小文字の 16 進 32 文字で表したもの。参照の文字列が GUID なら、
		 * マニフェスト(`Assets/AssetManifest.json`。エディタが書いて git で管理する)で
		 * `Assets/…` の要求パスへ直してから読む。GUID でない文字列(パス)はそのまま通すので、
		 * パスで書いた参照は今までどおり動く。
		 * 設計は 設計書/エディタ/E13_アセットGUID.md の「2. マニフェストと実行時の解決」が一次資料。
		 */

		/**
		 * アセットの GUID か
		 *
		 * 小文字の 16 進 32 文字だけを真とする(大文字・`/`・`.`・`#` を含むもの、31 / 33 文字は偽)。
		 * パスと見分けるための判定で、マニフェストには触れない。
		 */
		bool IsAssetGuid(std::string_view s);


		/**
		 * GUID の参照か(`"<guid>"` か `"<guid>#<サブアセット>"`)
		 *
		 * 先頭の 32 文字が GUID で、その後が無いか `#` で始まるときだけ真。マニフェストには触れない。
		 */
		bool IsAssetGuidReference(std::string_view s);


		/**
		 * 参照の文字列をパスに直す
		 *
		 * - GUID ならマニフェストのパスを返す。
		 * - `"<guid>#<サブアセット>"` なら `"<パス>#<サブアセット>"` を返す。
		 * - GUID でなければそのまま返す(パスの参照)。
		 * - マニフェストに無い GUID はそのまま返し、GUID ごとに 1 回だけ警告をログへ出す
		 *   (呼び出し側では「見つからない」扱いになる)。
		 *
		 * 複数のスレッド(非同期ロードのワーカー)から呼んでよい。
		 */
		std::string ResolveAssetReference(std::string_view ref);




		/**
		 * GUID → パスの対応表(マニフェスト)
		 *
		 * 初めて GUID を引いたときに `Assets/AssetManifest.json` を読む(無ければ空の表。ログを 1 回出す)。
		 * 表は作ったら変えない写しとして `std::shared_ptr<const 表>` で持ち、mutex で差し替える
		 * (読む側は写しを取ってから引くので、Reload と並行して引いても壊れない)。
		 * ファイルを読む間は mutex を持たない(読み込みは ResolveExistingAssetPath を通るので、
		 * そこから GUID の判定へ戻ってきても止まらないように)。
		 */
		class AssetManifest
		{
		public:
			/** `Assets/AssetManifest.json` を読み直して表を差し替える(エディタがマニフェストを書き直した後に呼ぶ) */
			static void Reload();

			/**
			 * 指定したファイルを読んで表を差し替える(試験用)
			 * @param filePath マニフェストのファイルのパス(アセットパスの解決を通る。絶対パスでもよい)
			 * @return 読めて JSON のオブジェクトだったら true。読めなければ表は空になり false
			 */
			static bool LoadFromFile(const std::string& filePath);

			/** GUID のパスを返す。GUID でないか表に無ければ空 */
			static std::string FindPath(std::string_view guid);

			/**
			 * パスの GUID を返す(FindPath の逆引き)。表に無ければ空
			 *
			 * 区切りの `\` を `/` にし、先頭の `./` を除いてから、マニフェストのパス(同じく正規化したもの)と比べる。
			 * 大小文字は区別する。`"<パス>#<サブアセット>"` は分けないので、呼び出し側で `#` の前だけを渡す。
			 */
			static std::string FindGuid(std::string_view path);
		};
	}
}
