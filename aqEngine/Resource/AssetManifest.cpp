#include "aq.h"
#include "Resource/AssetManifest.h"
#include "Util/SimpleJson.h"
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>


namespace aq
{
	namespace res
	{
		namespace
		{
			/** マニフェストの要求パス(ゲームのアセットの根。どのプラットフォームでもパッケージに入る) */
			static constexpr const char* MANIFEST_PATH = "Assets/AssetManifest.json";

			/** マニフェストの形式の版 */
			static constexpr int MANIFEST_VERSION = 1;

			/** GUID の文字数(128 ビットを 16 進で) */
			static constexpr size_t GUID_LENGTH = 32;

			/** サブアセットの区切り("<guid>#Idle") */
			static constexpr char SUB_ASSET_SEPARATOR = '#';


			/** GUID → パスの表 */
			using GuidTable = std::unordered_map<std::string, std::string>;


			/**
			 * 今の表(作ったら変えない写し)
			 *
			 * null はまだ読んでいないことを表す。差し替えと写しの取得だけを g_tableMutex で守る。
			 */
			std::shared_ptr<const GuidTable> g_table;
			std::mutex                       g_tableMutex;

			/** 警告を出した GUID(GUID ごとに 1 回だけ出すため。表を差し替えたら空に戻す) */
			std::unordered_set<std::string> g_warnedGuids;
			std::mutex                      g_warnedMutex;


			/** 小文字の 16 進の 1 文字か */
			bool IsLowerHexDigit(const char c)
			{
				return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
			}


			/**
			 * マニフェストのファイルを読んで表を作る
			 *
			 * **呼ぶ間は g_tableMutex を持たないこと。** ParseFile は ResolveExistingAssetPath を通り、
			 * その中の GUID の判定から ResolveAssetReference へ戻りうる(パスは GUID でないので実際には
			 * 表に触れないが、mutex を持ったまま呼ぶと戻ってきたときに止まる)。
			 * @param filePath マニフェストのパス
			 * @param outTable 作った表(読めなくても空の表が入る。null にはしない)
			 * @return 読めて JSON のオブジェクトだったら true
			 */
			bool BuildTableFromFile(const std::string& filePath, std::shared_ptr<const GuidTable>& outTable)
			{
				// 表はプロセス終了まで残る(差し替えた古い表は解放される)。リーク報告の対象外にする。
				aq::memory::ScopedPersistentAlloc persistent;

				auto table = std::make_shared<GuidTable>();
				const aq::util::JsonValue root = aq::util::JsonParser::ParseFile(filePath.c_str());
				if (!root.IsObject()) {
					aq::StartupMarkf("[asset] マニフェストを読めないので GUID の表は空です: %s", filePath.c_str());
					outTable = std::move(table);
					return false;
				}

				const int version = root["version"].AsInt(0);
				if (version != MANIFEST_VERSION) {
					// 版が違っても読める範囲で読む(assets の形が同じなら引ける)
					aq::StartupMarkf("[asset] マニフェストの版が %d ではありません(%d): %s",
						MANIFEST_VERSION, version, filePath.c_str());
				}

				size_t skipped = 0;
				for (const auto& [guid, path] : root["assets"].GetObject()) {
					if (!IsAssetGuid(guid) || !path.IsString() || path.AsString().empty()) {
						++skipped;
						continue;
					}
					table->emplace(guid, path.AsString());
				}
				if (skipped > 0) {
					aq::StartupMarkf("[asset] マニフェストの不正な項目を %u 件読み飛ばしました: %s",
						static_cast<unsigned int>(skipped), filePath.c_str());
				}

				outTable = std::move(table);
				return true;
			}


			/** 表を差し替え、警告の済みの印を消す(新しい表で見つからない GUID はまた 1 回出す) */
			void ReplaceTable(std::shared_ptr<const GuidTable> table)
			{
				{
					std::lock_guard<std::mutex> lock(g_tableMutex);
					g_table = std::move(table);
				}
				{
					std::lock_guard<std::mutex> lock(g_warnedMutex);
					g_warnedGuids.clear();
				}
			}


			/**
			 * 今の表の写しを取る(まだ読んでいなければ読む)
			 *
			 * 初回に複数のスレッドが同時に来ると、それぞれが読むことがある(結果は同じなので害は無い)。
			 * 読んでいる間に Reload が表を入れていたら、そちらを使う(新しいほうを捨てない)。
			 */
			std::shared_ptr<const GuidTable> AcquireTable()
			{
				{
					std::lock_guard<std::mutex> lock(g_tableMutex);
					if (g_table) {
						return g_table;
					}
				}

				std::shared_ptr<const GuidTable> loaded;
				BuildTableFromFile(MANIFEST_PATH, loaded);

				std::lock_guard<std::mutex> lock(g_tableMutex);
				if (!g_table) {
					g_table = std::move(loaded);
				}
				return g_table;
			}


			/** 表に無い GUID の警告を、GUID ごとに 1 回だけ出す */
			void WarnMissingGuid(const std::string_view guid)
			{
				{
					aq::memory::ScopedPersistentAlloc persistent;
					std::lock_guard<std::mutex>       lock(g_warnedMutex);
					if (!g_warnedGuids.emplace(guid).second) {
						return;
					}
				}
				const std::string text(guid);
				aq::StartupMarkf("[asset] マニフェストに無い GUID です: %s", text.c_str());
			}
		}


		bool IsAssetGuid(const std::string_view s)
		{
			if (s.size() != GUID_LENGTH) {
				return false;
			}
			for (const char c : s) {
				if (!IsLowerHexDigit(c)) {
					return false;
				}
			}
			return true;
		}


		bool IsAssetGuidReference(const std::string_view s)
		{
			if (s.size() < GUID_LENGTH) {
				return false;
			}
			if (s.size() > GUID_LENGTH && s[GUID_LENGTH] != SUB_ASSET_SEPARATOR) {
				return false;
			}
			return IsAssetGuid(s.substr(0, GUID_LENGTH));
		}


		std::string ResolveAssetReference(const std::string_view ref)
		{
			// パスの参照(GUID でないもの)は表に触れずにそのまま返す。ほとんどの呼び出しはここで終わる
			if (!IsAssetGuidReference(ref)) {
				return std::string(ref);
			}

			const std::string_view guid = ref.substr(0, GUID_LENGTH);
			std::string            path = AssetManifest::FindPath(guid);
			if (path.empty()) {
				WarnMissingGuid(guid);
				return std::string(ref);
			}

			// "#<サブアセット>" を付け直す(無ければ空)
			path.append(ref.substr(GUID_LENGTH));
			return path;
		}


		/************************************/




		void AssetManifest::Reload()
		{
			std::shared_ptr<const GuidTable> table;
			BuildTableFromFile(MANIFEST_PATH, table);
			ReplaceTable(std::move(table));
		}


		bool AssetManifest::LoadFromFile(const std::string& filePath)
		{
			std::shared_ptr<const GuidTable> table;
			const bool loaded = BuildTableFromFile(filePath, table);
			ReplaceTable(std::move(table));
			return loaded;
		}


		std::string AssetManifest::FindPath(const std::string_view guid)
		{
			if (!IsAssetGuid(guid)) {
				return std::string();
			}

			const std::shared_ptr<const GuidTable> table = AcquireTable();
			const auto found = table->find(std::string(guid));
			return (found != table->end()) ? found->second : std::string();
		}
	}
}
