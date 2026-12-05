#include "aq.h"
#include "AssetFileOps.h"
#include "AssetDatabase.h"
#include "ECS/PrefabRegistry.h"
#include "Graphics/InstancedStaticMesh.h"
#include "Level/LevelRegistry.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <system_error>
#include <vector>


namespace editor
{
	namespace
	{
		/** .meta の拡張子 */
		static constexpr const char* META_EXTENSION = ".meta";

		/** マニフェストと AssetDatabase のパスの先頭 */
		static constexpr const char* ASSET_PATH_PREFIX = "Assets/";

		/** 変えられない二重の拡張子(AssetCatalog::ClassifyAsset が種類を決めるもの) */
		static constexpr const char* DOUBLE_EXTENSIONS[] = { ".prefab.json", ".level.json" };

		/** フォルダ作成の名前の空きを探す上限 */
		static constexpr int MAX_NEW_FOLDER_INDEX = 1000;


		/** '\' を '/' にし、先頭の "./" と末尾の '/' を落とす */
		std::string NormalizeSlashes(const std::string& path)
		{
			std::string result = path;
			std::replace(result.begin(), result.end(), '\\', '/');
			while (result.compare(0, 2, "./") == 0) result.erase(0, 2);
			while (result.size() > 1 && result.back() == '/') result.pop_back();
			return result;
		}


		/** ASCII の英字を小文字にする */
		std::string ToLowerAscii(const std::string& text)
		{
			std::string result = text;
			for (char& c : result) {
				if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
			}
			return result;
		}


		/** text が suffix で終わるか(大文字小文字を無視する) */
		bool EndsWithIgnoreCase(const std::string& text, const std::string& suffix)
		{
			if (text.size() < suffix.size()) return false;
			return ToLowerAscii(text.substr(text.size() - suffix.size())) == ToLowerAscii(suffix);
		}


		/** path が folderPath のフォルダ以下(自身を含む)か */
		bool IsInsideFolder(const std::string& path, const std::string& folderPath)
		{
			if (path == folderPath) return true;
			return path.size() > folderPath.size()
			    && path.compare(0, folderPath.size(), folderPath) == 0
			    && path[folderPath.size()] == '/';
		}


		/** パスの最後の名前 */
		std::string FileNameOf(const std::string& path)
		{
			const size_t slash = path.find_last_of('/');
			return slash == std::string::npos ? path : path.substr(slash + 1);
		}


		/** パスの親のフォルダ(無ければ空) */
		std::string ParentOf(const std::string& path)
		{
			const size_t slash = path.find_last_of('/');
			return slash == std::string::npos ? std::string() : path.substr(0, slash);
		}


		/**
		 * 開いているファイルとの比較用のキー(絶対パスにして '.' '..' とリンクを解き、小文字にする)。
		 * 書き方(相対・絶対・'\'・大文字小文字)が違っても同じファイルを同じキーにする(断る側に倒す)
		 */
		std::string MakeCompareKey(const std::string& path)
		{
			std::error_code error;
			std::filesystem::path absolutePath = std::filesystem::absolute(std::filesystem::path(path), error);
			if (error) absolutePath = std::filesystem::path(path);

			std::filesystem::path canonicalPath = std::filesystem::weakly_canonical(absolutePath, error);
			if (error) canonicalPath = absolutePath.lexically_normal();

			return ToLowerAscii(NormalizeSlashes(canonicalPath.generic_string()));
		}


		/** ファイル・フォルダの名前として使えるか(区切り文字・Windows で使えない文字・'.' で始まる・.meta で終わる名前は使わない) */
		bool IsValidName(const std::string& name)
		{
			if (name.empty() || name == "." || name == "..") return false;
			// '.' で始まる名前は一覧にも AssetDatabase にも出ない
			if (name[0] == '.') return false;
			// Windows は末尾の空白と '.' を落とすので、別の名前になる
			if (name.back() == ' ' || name.back() == '.') return false;
			if (EndsWithIgnoreCase(name, META_EXTENSION)) return false;
			for (const char c : name) {
				if (static_cast<unsigned char>(c) < 0x20) return false;
				switch (c) {
				case '/': case '\\': case ':': case '*': case '?': case '"': case '<': case '>': case '|':
					return false;
				default:
					break;
				}
			}
			return true;
		}


		/** ファイルを丸ごと読む。開けなければ false */
		bool ReadTextFile(const std::filesystem::path& path, std::string& outText)
		{
			std::ifstream stream(path, std::ios::binary);
			if (!stream) return false;
			outText.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
			return true;
		}


		/** 存在するか(error のときは「ある」として断る側に倒す) */
		bool ExistsOrUnknown(const std::filesystem::path& path)
		{
			std::error_code error;
			const std::filesystem::file_status status = std::filesystem::symlink_status(path, error);
			// 無いときは実装によって error が立つことがあるので、種類で先に見る
			if (status.type() == std::filesystem::file_type::not_found) return false;
			if (error) return true;
			return std::filesystem::exists(status);
		}


		/** a と b が同じファイルか(大文字小文字だけの名前の変更を通すため) */
		bool IsSameFile(const std::filesystem::path& a, const std::filesystem::path& b)
		{
			std::error_code error;
			const bool same = std::filesystem::equivalent(a, b, error);
			return !error && same;
		}


		/** 結果を作る */
		AssetFileOpResult MakeResult(const AssetFileOpStatus status, const std::string& message)
		{
			AssetFileOpResult result;
			result.status  = status;
			result.message = message;
			return result;
		}
	}




	AssetFileOps::AssetFileOps(const std::string& root)
		: root_(NormalizeSlashes(root))
	{
	}


	AssetFileOpResult AssetFileOps::CreateFolder(const std::string& parentFolder) const
	{
		std::string relative;
		if (!ToRelative(parentFolder, relative)) {
			return MakeResult(AssetFileOpStatus::OutsideRoot, "Cannot create a folder outside " + root_ + ": " + parentFolder);
		}
		const std::string parent = FromRelative(relative);

		std::error_code error;
		if (!std::filesystem::is_directory(std::filesystem::path(parent), error) || error) {
			return MakeResult(AssetFileOpStatus::InvalidPath, "The folder does not exist: " + parent);
		}

		for (int index = 0; index < MAX_NEW_FOLDER_INDEX; ++index) {
			const std::string name = (index == 0) ? std::string(NEW_FOLDER_NAME) : std::string(NEW_FOLDER_NAME) + " " + std::to_string(index);
			const std::string path = parent + "/" + name;
			if (ExistsOrUnknown(std::filesystem::path(path)) || ExistsOrUnknown(std::filesystem::path(path + META_EXTENSION))) continue;

			if (!std::filesystem::create_directory(std::filesystem::path(path), error) || error) {
				return MakeResult(AssetFileOpStatus::Failed, "Failed to create the folder: " + path + (error ? " (" + error.message() + ")" : std::string()));
			}
			AssetFileOpResult result = MakeResult(AssetFileOpStatus::Succeeded, std::string());
			result.newPath         = path;
			result.changed         = true;
			result.refreshDatabase = true;
			return result;
		}
		return MakeResult(AssetFileOpStatus::AlreadyExists, "No free name for a new folder in " + parent);
	}


	AssetFileOpResult AssetFileOps::Rename(const std::string& path, const std::string& newName,
	                                       const std::vector<std::string>& openPaths, const AssetFileOpsHooks& hooks) const
	{
		std::string relative;
		if (!ToRelative(path, relative) || relative.empty()) {
			return MakeResult(AssetFileOpStatus::InvalidPath, "Cannot rename: " + path);
		}
		const std::string source  = FromRelative(relative);
		const std::string oldName = FileNameOf(source);

		if (!IsValidName(newName)) {
			return MakeResult(AssetFileOpStatus::InvalidName, "Invalid name: \"" + newName + "\"");
		}
		if (newName == oldName) {
			return MakeResult(AssetFileOpStatus::InvalidName, "The name is unchanged: " + newName);
		}

		std::error_code error;
		const bool isFolder = std::filesystem::is_directory(std::filesystem::path(source), error) && !error;
		if (!isFolder) {
			// 拡張子は変えられない(種類が変わるため)。名前の部分は空にできない
			const std::string extension = GetFixedExtension(oldName);
			if (GetFixedExtension(newName) != extension || newName.size() <= extension.size()) {
				return MakeResult(AssetFileOpStatus::InvalidName, "The extension cannot be changed (" + (extension.empty() ? std::string("none") : extension) + "): " + newName);
			}
		}
		// 根の直下のマニフェストの名前にはしない
		if (ParentOf(relative).empty() && newName == AssetDatabase::MANIFEST_NAME) {
			return MakeResult(AssetFileOpStatus::InvalidName, std::string("Reserved name: ") + newName);
		}

		return MoveTo(source, ParentOf(source) + "/" + newName, openPaths, hooks);
	}


	AssetFileOpResult AssetFileOps::Move(const std::string& path, const std::string& destFolder,
	                                     const std::vector<std::string>& openPaths, const AssetFileOpsHooks& hooks) const
	{
		std::string relative;
		if (!ToRelative(path, relative) || relative.empty()) {
			return MakeResult(AssetFileOpStatus::InvalidPath, "Cannot move: " + path);
		}
		std::string destRelative;
		if (!ToRelative(destFolder, destRelative)) {
			return MakeResult(AssetFileOpStatus::OutsideRoot, "Cannot move outside " + root_ + ": " + destFolder);
		}
		const std::string source = FromRelative(relative);
		const std::string dest   = FromRelative(destRelative);

		if (IsInsideFolder(dest, source)) {
			return MakeResult(AssetFileOpStatus::IntoItself, "Cannot move a folder into itself: " + source);
		}
		if (ParentOf(source) == dest) {
			return MakeResult(AssetFileOpStatus::InvalidPath, "Already in the folder: " + dest);
		}

		std::error_code error;
		if (!std::filesystem::is_directory(std::filesystem::path(dest), error) || error) {
			return MakeResult(AssetFileOpStatus::InvalidPath, "The folder does not exist: " + dest);
		}

		// 根の直下へマニフェストの名前で移さない
		const std::string name = FileNameOf(source);
		if (destRelative.empty() && name == AssetDatabase::MANIFEST_NAME) {
			return MakeResult(AssetFileOpStatus::InvalidName, std::string("Reserved name: ") + name);
		}

		return MoveTo(source, dest + "/" + name, openPaths, hooks);
	}


	AssetFileOpResult AssetFileOps::Delete(const std::string& path,
	                                       const std::vector<std::string>& openPaths, const AssetFileOpsHooks& hooks) const
	{
		std::string relative;
		if (!ToRelative(path, relative) || relative.empty()) {
			return MakeResult(AssetFileOpStatus::InvalidPath, "Cannot delete: " + path);
		}
		const std::string source = FromRelative(relative);
		if (EndsWithIgnoreCase(source, META_EXTENSION) || relative == AssetDatabase::MANIFEST_NAME) {
			return MakeResult(AssetFileOpStatus::InvalidPath, "Cannot delete: " + source);
		}

		std::error_code error;
		const std::filesystem::file_status status = std::filesystem::symlink_status(std::filesystem::path(source), error);
		const bool isFolder = !error && std::filesystem::is_directory(status);
		const bool isFile   = !error && std::filesystem::is_regular_file(status);
		if (!isFolder && !isFile) {
			return MakeResult(AssetFileOpStatus::InvalidPath, "Not found: " + source);
		}

		const std::vector<std::string> files = CollectFiles(source);
		AssetFileOpResult result;
		if (!CheckBusy(source, files, openPaths, hooks, result)) return result;

		result = MakeResult(AssetFileOpStatus::Succeeded, std::string());
		if (isFolder) {
			// フォルダは中身(.meta も)ごと消す。途中で失敗したら残りはそのまま(孤立した .meta は次の Refresh でログに出る)
			std::filesystem::remove_all(std::filesystem::path(source), error);
			// 途中で失敗しても一部は消えているので、変わったものとして扱う
			result.changed = true;
			if (error) {
				result.status  = AssetFileOpStatus::Failed;
				result.message = "Failed to delete part of the folder: " + source + " (" + error.message() + ")";
			}
		} else {
			// 本体 → .meta の順。本体が消せなければ何も変えない
			if (!std::filesystem::remove(std::filesystem::path(source), error) || error) {
				return MakeResult(AssetFileOpStatus::Failed, "Failed to delete: " + source + (error ? " (" + error.message() + ")" : std::string()));
			}
			result.changed = true;

			const std::filesystem::path metaPath(source + META_EXTENSION);
			if (ExistsOrUnknown(metaPath)) {
				std::filesystem::remove(metaPath, error);
				if (error) {
					// 孤立した .meta として残す(次の Refresh でログに出る)
					result.metaLeft = true;
					result.message  = "Deleted, but the .meta was left: " + metaPath.generic_string() + " (" + error.message() + ")";
				}
			}
		}
		result.refreshDatabase = true;

		// 消したファイルの実行時のキャッシュを消す(同じパスに後から作ったファイルを古いデータで返さない)
		for (const std::string& file : files) {
			if (hooks.invalidate) hooks.invalidate(file);
			result.invalidatedPaths.push_back(file);
		}
		return result;
	}


	AssetReferenceScan AssetFileOps::ScanReferences(const std::string& path, const AssetDatabase& database) const
	{
		AssetReferenceScan scan;

		const std::vector<std::string> targets = CollectFiles(path);
		if (targets.empty()) return scan;
		const std::set<std::string> targetSet(targets.begin(), targets.end());

		// 探す文字列(GUID と、"Assets/…" のパス・ファイル名)
		std::vector<std::string> guids;
		std::vector<std::string> pathNeedles;
		for (const std::string& target : targets) {
			const std::string assetPath = ToAssetPath(target);
			const std::string guid      = database.FindGuid(assetPath);
			if (!guid.empty()) guids.push_back(guid);
			if (!assetPath.empty()) pathNeedles.push_back(assetPath);
			pathNeedles.push_back(FileNameOf(target));
		}

		std::error_code error;
		std::filesystem::recursive_directory_iterator it(std::filesystem::path(root_), error);
		const std::filesystem::recursive_directory_iterator end;
		if (error) return scan;

		for (; it != end; it.increment(error)) {
			if (error) break;

			const std::string name = it->path().filename().string();
			std::error_code statusError;
			const std::filesystem::file_status status = it->symlink_status(statusError);
			if (statusError) continue;
			if (!name.empty() && name[0] == '.') {
				if (std::filesystem::is_directory(status)) it.disable_recursion_pending();
				continue;
			}
			if (!std::filesystem::is_regular_file(status)) continue;

			const bool isLevelOrPrefab = EndsWithIgnoreCase(name, ".level.json") || EndsWithIgnoreCase(name, ".prefab.json");
			const bool isPathCandidate = EndsWithIgnoreCase(name, ".json") || EndsWithIgnoreCase(name, ".particle");
			if (!isLevelOrPrefab && !isPathCandidate) continue;

			const std::filesystem::path relativePath = std::filesystem::relative(it->path(), std::filesystem::path(root_), statusError);
			if (statusError) continue;
			const std::string relative = relativePath.generic_string();
			// マニフェストはすべての GUID とパスを持つので見ない
			if (relative == AssetDatabase::MANIFEST_NAME) continue;

			const std::string filePath = FromRelative(relative);
			if (targetSet.count(filePath) > 0) continue;

			std::string text;
			if (!ReadTextFile(it->path(), text)) continue;

			if (isLevelOrPrefab) {
				for (const std::string& guid : guids) {
					if (text.find(guid) != std::string::npos) {
						scan.guidReferencers.push_back(filePath);
						break;
					}
				}
			}
			if (isPathCandidate) {
				for (const std::string& needle : pathNeedles) {
					if (!needle.empty() && text.find(needle) != std::string::npos) {
						scan.pathReferencers.push_back(filePath);
						break;
					}
				}
			}
		}

		std::sort(scan.guidReferencers.begin(), scan.guidReferencers.end());
		std::sort(scan.pathReferencers.begin(), scan.pathReferencers.end());
		return scan;
	}


	std::vector<std::string> AssetFileOps::CollectFiles(const std::string& path) const
	{
		std::vector<std::string> files;

		std::string relative;
		if (!ToRelative(path, relative)) return files;
		const std::string source = FromRelative(relative);

		std::error_code error;
		const std::filesystem::file_status status = std::filesystem::symlink_status(std::filesystem::path(source), error);
		if (error) return files;

		if (std::filesystem::is_regular_file(status)) {
			if (!EndsWithIgnoreCase(source, META_EXTENSION)) files.push_back(source);
			return files;
		}
		if (!std::filesystem::is_directory(status)) return files;

		std::filesystem::recursive_directory_iterator it(std::filesystem::path(source), error);
		const std::filesystem::recursive_directory_iterator end;
		if (error) return files;

		for (; it != end; it.increment(error)) {
			if (error) break;

			std::error_code statusError;
			const std::filesystem::file_status childStatus = it->symlink_status(statusError);
			if (statusError || !std::filesystem::is_regular_file(childStatus)) continue;

			const std::string name = it->path().filename().string();
			if (EndsWithIgnoreCase(name, META_EXTENSION)) continue;

			const std::filesystem::path childRelative = std::filesystem::relative(it->path(), std::filesystem::path(source), statusError);
			if (statusError) continue;
			files.push_back(source + "/" + childRelative.generic_string());
		}
		std::sort(files.begin(), files.end());
		return files;
	}


	std::string AssetFileOps::ToAssetPath(const std::string& path) const
	{
		std::string relative;
		if (!ToRelative(path, relative)) return std::string();
		if (relative.empty()) return "Assets";
		return std::string(ASSET_PATH_PREFIX) + relative;
	}


	std::string AssetFileOps::GetFixedExtension(const std::string& fileName)
	{
		for (const char* doubleExtension : DOUBLE_EXTENSIONS) {
			const std::string suffix(doubleExtension);
			if (fileName.size() > suffix.size() && EndsWithIgnoreCase(fileName, suffix)) {
				return fileName.substr(fileName.size() - suffix.size());
			}
		}
		const size_t dot = fileName.find_last_of('.');
		// 先頭の '.' だけ(拡張子の無い隠しファイル)は拡張子とみなさない
		if (dot == std::string::npos || dot == 0) return std::string();
		return fileName.substr(dot);
	}


	AssetFileOpsHooks AssetFileOps::MakeEngineHooks()
	{
		AssetFileOpsHooks hooks;
		hooks.isLoading = [](const std::string& path)
			{
				return aq::res::ResourceManager::Get().IsLoadingPath(path);
			};
		hooks.invalidate = [](const std::string& path)
			{
				// キャッシュのキーは解決後のパス("Assets/…")。ResourceManager は "<path>#…" のサブアセットも外す
				aq::ecs::PrefabRegistry::Get().Invalidate(path);
				aq::level::LevelRegistry::Get().Invalidate(path);
				aq::res::ResourceManager::Get().InvalidatePath(path);
				aq::graphics::InstancedStaticMesh::InvalidatePath(path);
			};
		return hooks;
	}


	bool AssetFileOps::ToRelative(const std::string& path, std::string& outRelative) const
	{
		const std::string normalized = NormalizeSlashes(path);
		if (normalized == root_) {
			outRelative.clear();
			return true;
		}
		const std::string prefix = (root_.back() == '/') ? root_ : root_ + "/";
		if (normalized.size() <= prefix.size() || normalized.compare(0, prefix.size(), prefix) != 0) return false;

		const std::string relative = normalized.substr(prefix.size());
		// '.' '..' と空の名前を含むパスは根の外を指しうるので受けない
		size_t start = 0;
		while (start <= relative.size()) {
			const size_t slash   = relative.find('/', start);
			const size_t stop    = (slash == std::string::npos) ? relative.size() : slash;
			const std::string part = relative.substr(start, stop - start);
			if (part.empty() || part == "." || part == "..") return false;
			if (slash == std::string::npos) break;
			start = slash + 1;
		}
		outRelative = relative;
		return true;
	}


	std::string AssetFileOps::FromRelative(const std::string& relative) const
	{
		if (relative.empty()) return root_;
		return (root_.back() == '/') ? root_ + relative : root_ + "/" + relative;
	}


	AssetFileOpResult AssetFileOps::MoveTo(const std::string& path, const std::string& destPath,
	                                       const std::vector<std::string>& openPaths, const AssetFileOpsHooks& hooks) const
	{
		// .meta とマニフェストは一覧に出ないが、念のため操作しない
		if (EndsWithIgnoreCase(path, META_EXTENSION) || ToAssetPath(path) == std::string(ASSET_PATH_PREFIX) + AssetDatabase::MANIFEST_NAME) {
			return MakeResult(AssetFileOpStatus::InvalidPath, "Cannot move: " + path);
		}

		const std::filesystem::path sourcePath(path);
		const std::filesystem::path targetPath(destPath);
		const std::filesystem::path sourceMeta(path + META_EXTENSION);
		const std::filesystem::path targetMeta(destPath + META_EXTENSION);

		std::error_code error;
		const std::filesystem::file_status status = std::filesystem::symlink_status(sourcePath, error);
		const bool isFolder = !error && std::filesystem::is_directory(status);
		const bool isFile   = !error && std::filesystem::is_regular_file(status);
		if (!isFolder && !isFile) {
			return MakeResult(AssetFileOpStatus::InvalidPath, "Not found: " + path);
		}

		const std::vector<std::string> files = CollectFiles(path);
		AssetFileOpResult result;
		if (!CheckBusy(path, files, openPaths, hooks, result)) return result;

		// 移す先に本体も .meta も無いことを確かめる(大文字小文字だけの名前の変更は同じファイルなので通す)
		if (ExistsOrUnknown(targetPath) && !IsSameFile(sourcePath, targetPath)) {
			return MakeResult(AssetFileOpStatus::AlreadyExists, "Already exists: " + destPath);
		}
		if (ExistsOrUnknown(targetMeta) && !IsSameFile(sourceMeta, targetMeta)) {
			return MakeResult(AssetFileOpStatus::AlreadyExists, "Already exists: " + targetMeta.generic_string());
		}

		// 本体を移す(フォルダは中身ごと 1 回の rename で動く)
		std::filesystem::rename(sourcePath, targetPath, error);
		if (error) {
			return MakeResult(AssetFileOpStatus::Failed, "Failed to move " + path + " to " + destPath + " (" + error.message() + ")");
		}

		// .meta を移す。失敗したら本体を元に戻す
		if (isFile && ExistsOrUnknown(sourceMeta)) {
			if (hooks.beforeMetaMove) hooks.beforeMetaMove();
			std::filesystem::rename(sourceMeta, targetMeta, error);
			if (error) {
				const std::string metaError = error.message();
				std::error_code rollbackError;
				std::filesystem::rename(targetPath, sourcePath, rollbackError);
				if (!rollbackError) {
					return MakeResult(AssetFileOpStatus::Failed, "Failed to move the .meta (" + metaError + "). The file was restored: " + path);
				}

				// 戻せない。本体に新しい GUID が振られて参照が切れないよう、Refresh をしない(手で直してから Refresh する)
				result = MakeResult(AssetFileOpStatus::RollbackFailed,
					"Failed to move the .meta (" + metaError + ") and to restore the file (" + rollbackError.message()
					+ "). Fix the files by hand, then press Refresh.");
				result.newPath         = destPath;
				result.changed         = true;
				result.refreshDatabase = false;
				result.stuckBodyPath   = destPath;
				result.stuckMetaPath   = sourceMeta.generic_string();
				for (const std::string& file : files) {
					if (hooks.invalidate) hooks.invalidate(file);
					result.invalidatedPaths.push_back(file);
				}
				return result;
			}
		}

		result = MakeResult(AssetFileOpStatus::Succeeded, std::string());
		result.newPath         = destPath;
		result.changed         = true;
		result.refreshDatabase = true;

		// 古いパスの実行時のキャッシュを消す(フォルダなら中のすべてのファイル)
		for (const std::string& file : files) {
			if (hooks.invalidate) hooks.invalidate(file);
			result.invalidatedPaths.push_back(file);
		}
		return result;
	}


	bool AssetFileOps::CheckBusy(const std::string& path, const std::vector<std::string>& files,
	                             const std::vector<std::string>& openPaths, const AssetFileOpsHooks& hooks, AssetFileOpResult& outResult) const
	{
		// 開いているファイル(と、それを含むフォルダ)は断る(保存先のパスと参照の基準フォルダがずれるため)
		const std::string targetKey = MakeCompareKey(path);
		for (const std::string& openPath : openPaths) {
			if (openPath.empty()) continue;
			if (IsInsideFolder(MakeCompareKey(openPath), targetKey)) {
				outResult = MakeResult(AssetFileOpStatus::OpenFile, "The file is open in the editor. Close it first: " + openPath);
				return false;
			}
		}

		// 読み込み中のエントリは消せないので断る
		if (hooks.isLoading) {
			for (const std::string& file : files) {
				if (hooks.isLoading(file)) {
					outResult = MakeResult(AssetFileOpStatus::Loading, "The asset is loading. Try again later: " + file);
					return false;
				}
			}
		}
		return true;
	}
}
