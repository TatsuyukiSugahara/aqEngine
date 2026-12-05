#include "aq.h"
#include "AssetDatabase.h"
#include "Resource/AssetManifest.h"
#include "Util/SimpleJson.h"
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>


namespace editor
{
	namespace
	{
		/** .meta の拡張子 */
		static constexpr const char* META_EXTENSION = ".meta";

		/** .meta とマニフェストの version */
		static constexpr int FORMAT_VERSION = 1;

		/** マニフェストの値の先頭 */
		static constexpr const char* ASSET_PATH_PREFIX = "Assets/";


		/** 走査で見つけたファイル 1 つ */
		struct ScannedFile
		{
			std::string relative;   // 根からの相対パス('/' 区切り)
		};


		/** ログに 1 行出す */
		void Log(const std::string& message)
		{
			const std::string line = "[editor] asset database: " + message;
			aq::StartupLog(line.c_str());
		}


		/** 末尾の '/' と '\' を落とし、'\' を '/' にする(AssetCatalog と同じ) */
		std::string NormalizeRoot(const std::string& root)
		{
			std::string result = root;
			std::replace(result.begin(), result.end(), '\\', '/');
			while (result.size() > 1 && result.back() == '/') result.pop_back();
			return result;
		}


		/** text が suffix で終わるか */
		bool EndsWith(const std::string& text, const std::string& suffix)
		{
			return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
		}


		/** ファイルを丸ごと読む。開けなければ false */
		bool ReadTextFile(const std::filesystem::path& path, std::string& outText)
		{
			std::ifstream stream(path, std::ios::binary);
			if (!stream) return false;
			outText.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
			return true;
		}


		/** 一時ファイルへ書いてから rename で置き換える(途中で落ちても元のファイルが壊れない) */
		bool WriteTextFileAtomic(const std::filesystem::path& path, const std::string& text)
		{
			const std::filesystem::path tempPath = path.string() + ".tmp";
			{
				std::ofstream stream(tempPath, std::ios::binary | std::ios::trunc);
				if (!stream) return false;
				stream.write(text.data(), static_cast<std::streamsize>(text.size()));
				stream.flush();
				if (!stream) {
					stream.close();
					std::error_code ignored;
					std::filesystem::remove(tempPath, ignored);
					return false;
				}
			}

			std::error_code error;
			std::filesystem::rename(tempPath, path, error);
			if (error) {
				std::error_code ignored;
				std::filesystem::remove(tempPath, ignored);
				return false;
			}
			return true;
		}


		/** JSON の文字列リテラル("…" のエスケープ込み)にする */
		std::string Quote(const std::string& text)
		{
			return aq::util::JsonSerializer::Stringify(aq::util::JsonValue(text));
		}


		/** .meta の中身(LF) */
		std::string MakeMetaText(const std::string& guid)
		{
			std::string text = "{\n";
			text += "  \"guid\": " + Quote(guid) + ",\n";
			text += "  \"version\": " + std::to_string(FORMAT_VERSION) + "\n";
			text += "}\n";
			return text;
		}


		/** .meta から GUID を読む。読めない・形式が違うときは空 */
		std::string ReadMetaGuid(const std::filesystem::path& metaPath)
		{
			std::string text;
			if (!ReadTextFile(metaPath, text)) return std::string();

			const aq::util::JsonValue json = aq::util::JsonParser::ParseString(text);
			if (!json.IsObject() || !json["guid"].IsString()) return std::string();
			return json["guid"].AsString();
		}


		/** 根の下のファイルを集める(.meta は metas へ。'.' で始まる名前・シンボリックリンクは対象外) */
		void Scan(const std::string& root, std::vector<ScannedFile>& outFiles, std::set<std::string>& outMetas)
		{
			std::error_code error;
			std::filesystem::recursive_directory_iterator it(std::filesystem::path(root), error);
			const std::filesystem::recursive_directory_iterator end;
			if (error) return;

			for (; it != end; it.increment(error)) {
				if (error) {
					Log("scan stopped: " + root + " (" + error.message() + ")");
					break;
				}

				const std::string name = it->path().filename().string();

				std::error_code statusError;
				const std::filesystem::file_status status = it->symlink_status(statusError);
				if (statusError) continue;

				if (!name.empty() && name[0] == '.') {
					// フォルダは中へ降りない
					if (std::filesystem::is_directory(status)) it.disable_recursion_pending();
					continue;
				}
				// リンクは降りない・拾わない(recursive_directory_iterator は既定でリンクをたどらない)
				if (!std::filesystem::is_regular_file(status)) continue;

				std::filesystem::path relativePath = std::filesystem::relative(it->path(), std::filesystem::path(root), statusError);
				if (statusError) continue;
				const std::string relative = relativePath.generic_string();
				if (relative.empty()) continue;

				if (EndsWith(name, META_EXTENSION)) {
					outMetas.insert(relative);
					continue;
				}
				if (relative == AssetDatabase::MANIFEST_NAME) continue;

				ScannedFile file;
				file.relative = relative;
				outFiles.push_back(std::move(file));
			}
		}
	}




	AssetDatabase::AssetDatabase(const std::string& root)
		: root_(NormalizeRoot(root))
	{
	}


	AssetDatabaseRefreshResult AssetDatabase::Refresh(const bool reloadRuntime)
	{
		AssetDatabaseRefreshResult result;

		pathToGuid_.clear();
		guidToPath_.clear();
		isLoaded_ = true;

		std::error_code error;
		if (!std::filesystem::is_directory(std::filesystem::path(root_), error) || error) {
			// 根が無い。空の表のままマニフェストは触らない(根が無いので書き先も無い)
			return result;
		}

		std::vector<ScannedFile> files;
		std::set<std::string>    metas;
		Scan(root_, files, metas);

		// 重複の振り直しがパスの辞書順で決まるよう、並びを固定する
		std::sort(files.begin(), files.end(),
			[](const ScannedFile& a, const ScannedFile& b) { return a.relative < b.relative; });

		std::set<std::string> fileSet;
		for (const ScannedFile& file : files) fileSet.insert(file.relative);

		for (const ScannedFile& file : files) {
			const std::string assetPath = std::string(ASSET_PATH_PREFIX) + file.relative;
			const std::filesystem::path metaPath = std::filesystem::path(root_ + "/" + file.relative + META_EXTENSION);
			const bool hasMeta = metas.count(file.relative + META_EXTENSION) > 0;

			std::string guid;
			bool needsWrite = false;
			if (hasMeta) {
				guid = ReadMetaGuid(metaPath);
				if (!aq::res::IsAssetGuid(guid)) {
					Log("invalid guid, reassigned: " + assetPath);
					guid.clear();
					++result.reassignedGuids;
					needsWrite = true;
				} else if (guidToPath_.count(guid) > 0) {
					Log("duplicate guid, reassigned: " + assetPath + " (same as " + guidToPath_[guid] + ")");
					guid.clear();
					++result.reassignedGuids;
					needsWrite = true;
				}
			} else {
				needsWrite = true;
				++result.createdMetas;
			}

			if (guid.empty()) {
				do {
					guid = GenerateGuid();
				} while (guidToPath_.count(guid) > 0);
			}

			if (needsWrite && !WriteTextFileAtomic(metaPath, MakeMetaText(guid))) {
				// 書けない GUID は次回また変わるので、表に入れない
				Log("failed to write meta: " + assetPath + META_EXTENSION);
				if (!hasMeta) --result.createdMetas;
				continue;
			}

			pathToGuid_[assetPath] = guid;
			guidToPath_[guid]      = assetPath;
		}

		// 本体の無い .meta は消さずに知らせる
		for (const std::string& meta : metas) {
			const std::string body = meta.substr(0, meta.size() - std::char_traits<char>::length(META_EXTENSION));
			if (fileSet.count(body) > 0) continue;
			Log("orphan meta: " + std::string(ASSET_PATH_PREFIX) + meta);
			++result.orphanMetas;
		}

		result.manifestWritten = WriteManifestIfChanged();

		if (reloadRuntime) aq::res::AssetManifest::Reload();
		return result;
	}


	std::string AssetDatabase::Register(const std::string& path, const bool reloadRuntime)
	{
		std::string normalized = path;
		std::replace(normalized.begin(), normalized.end(), '\\', '/');

		// path は "Assets/…"。根の下の相対パスにする(根が既定のとき以外は、根の名前の前置きを外す)
		const std::string rootPrefix = root_ + "/";
		std::string relative;
		if (normalized.compare(0, std::char_traits<char>::length(ASSET_PATH_PREFIX), ASSET_PATH_PREFIX) == 0) {
			relative = normalized.substr(std::char_traits<char>::length(ASSET_PATH_PREFIX));
		} else if (normalized.compare(0, rootPrefix.size(), rootPrefix) == 0) {
			relative = normalized.substr(rootPrefix.size());
		} else {
			return std::string();
		}
		if (relative.empty() || relative == MANIFEST_NAME || EndsWith(relative, META_EXTENSION)) return std::string();
		const std::string assetPath = std::string(ASSET_PATH_PREFIX) + relative;

		// 一度も走査していない表へ 1 つだけ足してマニフェストを書くと、ほかの項目が消える
		if (!isLoaded_) Refresh(false);

		const std::string existing = FindGuid(assetPath);
		if (!existing.empty()) {
			if (reloadRuntime) aq::res::AssetManifest::Reload();
			return existing;
		}

		// 走査の後に作られたファイルだけがここへ来る
		std::error_code error;
		const std::filesystem::path filePath(root_ + "/" + relative);
		if (!std::filesystem::is_regular_file(filePath, error) || error) return std::string();

		const std::filesystem::path metaPath(root_ + "/" + relative + META_EXTENSION);
		std::string guid = ReadMetaGuid(metaPath);
		if (!aq::res::IsAssetGuid(guid) || guidToPath_.count(guid) > 0) {
			do {
				guid = GenerateGuid();
			} while (guidToPath_.count(guid) > 0);
			if (!WriteTextFileAtomic(metaPath, MakeMetaText(guid))) {
				Log("failed to write meta: " + assetPath + META_EXTENSION);
				return std::string();
			}
		}

		pathToGuid_[assetPath] = guid;
		guidToPath_[guid]      = assetPath;

		WriteManifestIfChanged();
		if (reloadRuntime) aq::res::AssetManifest::Reload();
		return guid;
	}


	std::string AssetDatabase::FindGuid(const std::string& path) const
	{
		std::string normalized = path;
		std::replace(normalized.begin(), normalized.end(), '\\', '/');
		const auto it = pathToGuid_.find(normalized);
		return it != pathToGuid_.end() ? it->second : std::string();
	}


	std::string AssetDatabase::FindPath(const std::string& guid) const
	{
		const auto it = guidToPath_.find(guid);
		return it != guidToPath_.end() ? it->second : std::string();
	}


	std::string AssetDatabase::GenerateGuid()
	{
		std::random_device device;
		char buffer[33];
		std::snprintf(buffer, sizeof(buffer), "%08x%08x%08x%08x",
			static_cast<unsigned>(device()), static_cast<unsigned>(device()),
			static_cast<unsigned>(device()), static_cast<unsigned>(device()));
		return std::string(buffer);
	}


	bool AssetDatabase::WriteManifestIfChanged()
	{
		// aq::util::JsonSerializer はキーの順が不定(unordered_map)なので、差分が出ないよう GUID 順に自分で組む。
		// 文字列のエスケープだけ JsonSerializer に任せる
		std::string text = "{\n";
		text += "  \"version\": " + std::to_string(FORMAT_VERSION) + ",\n";
		if (guidToPath_.empty()) {
			text += "  \"assets\": {}\n";
		} else {
			text += "  \"assets\": {\n";
			size_t index = 0;
			for (const auto& pair : guidToPath_) {
				text += "    " + Quote(pair.first) + ": " + Quote(pair.second);
				text += (++index < guidToPath_.size()) ? ",\n" : "\n";
			}
			text += "  }\n";
		}
		text += "}\n";

		const std::filesystem::path manifestPath(root_ + "/" + MANIFEST_NAME);
		std::string current;
		if (ReadTextFile(manifestPath, current) && current == text) return false;

		if (!WriteTextFileAtomic(manifestPath, text)) {
			Log(std::string("failed to write manifest: ") + manifestPath.generic_string());
			return false;
		}
		return true;
	}
}
