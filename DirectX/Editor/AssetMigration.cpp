#include "aq.h"
#include "AssetMigration.h"
#include "ECS/AlignedStorage.h"
#include "ECS/AssetRefRemapVisitor.h"
#include "ECS/ComponentRegistry.h"
#include "Resource/AssetManifest.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>


namespace editor
{
	namespace
	{
		namespace fs = std::filesystem;
		using aq::util::JsonValue;

		/** ノード・override・Level のキー(PrefabSerializer / LevelSerializer と同じ) */
		static constexpr const char* KEY_PREFAB           = "prefab";
		static constexpr const char* KEY_COMPONENTS       = "components";
		static constexpr const char* KEY_ADDED_COMPONENTS = "addedComponents";
		static constexpr const char* KEY_CHILDREN         = "children";
		static constexpr const char* KEY_OVERRIDES        = "overrides";
		static constexpr const char* KEY_ENTITIES         = "entities";
		static constexpr const char* KEY_SUB_LEVELS       = "subLevels";
		static constexpr const char* KEY_LEVEL            = "level";

		/** Animation の型名と、クリップのキー(AnimationComponent の専用のシリアライズ) */
		static constexpr const char* ANIMATION_TYPE_NAME = "Animation";
		static constexpr const char* KEY_CLIPS           = "clips";
		static constexpr const char* KEY_CLIP_PATH       = "path";

		/** 移行の対象のファイルの末尾 */
		static constexpr const char* LEVEL_SUFFIX  = ".level.json";
		static constexpr const char* PREFAB_SUFFIX = ".prefab.json";

		/** 表のパスの根の名前(AssetDatabase のマニフェストのパスと同じ) */
		static constexpr const char* ASSET_ROOT_NAME = "Assets";


		/** ログに 1 行出す */
		void Log(const std::string& message)
		{
			const std::string line = "[editor] asset migration: " + message;
			aq::StartupLog(line.c_str());
		}


		/** '\' を '/' にし、先頭の "./" を除く */
		std::string NormalizeSlash(const std::string& path)
		{
			std::string result = path;
			std::replace(result.begin(), result.end(), '\\', '/');
			while (result.compare(0, 2, "./") == 0) result.erase(0, 2);
			return result;
		}


		/** 基準のフォルダと参照を結合して字句で正規化する(JoinPath と同じ規則。絶対パスか基準が空ならそのまま) */
		std::string JoinReference(const std::string& baseDir, const std::string& reference)
		{
			const std::string ref      = NormalizeSlash(reference);
			const bool        absolute = (!ref.empty() && ref[0] == '/') || (ref.size() >= 2 && ref[1] == ':');
			if (absolute || baseDir.empty()) return fs::path(ref).lexically_normal().generic_string();
			return fs::path(NormalizeSlash(baseDir) + "/" + ref).lexically_normal().generic_string();
		}


		/** path を baseDir からの相対パスにする(できなければ path のまま) */
		std::string MakeRelative(const std::string& baseDir, const std::string& path)
		{
			if (baseDir.empty()) return path;
			const std::string relative = fs::path(path).lexically_relative(fs::path(NormalizeSlash(baseDir))).generic_string();
			return relative.empty() ? path : relative;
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


		/** 2 つの JSON が同じか(数値はそのまま比べる。書き換わったキーを見つけるのに使う) */
		bool SameJson(const JsonValue& a, const JsonValue& b)
		{
			if (a.IsNull()   && b.IsNull())   return true;
			if (a.IsBool()   && b.IsBool())   return a.AsBool() == b.AsBool();
			if (a.IsNumber() && b.IsNumber()) return a.AsDouble() == b.AsDouble();
			if (a.IsString() && b.IsString()) return a.AsString() == b.AsString();
			if (a.IsArray()  && b.IsArray()) {
				if (a.Size() != b.Size()) return false;
				for (size_t i = 0; i < a.Size(); ++i) {
					if (!SameJson(a[i], b[i])) return false;
				}
				return true;
			}
			if (a.IsObject() && b.IsObject()) {
				if (a.GetObject().size() != b.GetObject().size()) return false;
				for (const auto& [key, value] : a.GetObject()) {
					if (!b.Contains(key) || !SameJson(value, b[key])) return false;
				}
				return true;
			}
			return false;
		}


		/** Animation の clips[].path を置き換える。書き換えた数を返す */
		int RemapAnimationClips(JsonValue& component, const AssetRefReplaceFn& replace)
		{
			if (!component.IsObject() || !component[KEY_CLIPS].IsArray()) return 0;

			int       count = 0;
			JsonValue clips = JsonValue::MakeArray();
			for (const JsonValue& clip : component[KEY_CLIPS].GetArray()) {
				JsonValue copy = clip;
				if (copy.IsObject() && copy[KEY_CLIP_PATH].IsString()) {
					std::string value = copy[KEY_CLIP_PATH].AsString();
					if (replace(value, AssetRefSite::AnimationClip, aq::ecs::AssetKind::None)) {
						copy.Set(KEY_CLIP_PATH, JsonValue(value));
						++count;
					}
				}
				clips.PushBack(std::move(copy));
			}
			if (count > 0) component.Set(KEY_CLIPS, std::move(clips));
			return count;
		}


		/**
		 * コンポーネント 1 つ(型名 → JSON)のパスのフィールドを置き換える。書き換えたキーの数を返す。
		 * 既定値の写しへ読み込んで remap し、serialize の前後で値が変わったキーのうち、元の JSON にあるキーだけを書き戻す
		 * (写しを経由すると既定値のキーが増えるので、それは書かない。override の部分的な JSON もそのまま部分的に残る)
		 */
		int RemapComponent(const std::string& typeName, JsonValue& component, const AssetRefReplaceFn& replace)
		{
			if (!component.IsObject()) return 0;
			if (typeName == ANIMATION_TYPE_NAME) return RemapAnimationClips(component, replace);

			const aq::ecs::ComponentRegistry& registry = aq::ecs::ComponentRegistry::Get();
			const aq::ecs::ComponentMeta*     meta     = registry.Find(typeName);
			if (meta == nullptr || !meta->remapAssetRefsPtr || !meta->serializePtr || !meta->deserializePtr) return 0;

			aq::ecs::AlignedStorage storage(registry.TypeOf(typeName));
			if (!storage.IsValid()) return 0;

			meta->deserializePtr(storage.Get(), component);
			JsonValue before;
			meta->serializePtr(storage.Get(), before);

			const aq::ecs::AssetRefRemapFn remap = [&replace](std::string& value, const aq::ecs::AssetKind kind)
				{
					return replace(value, AssetRefSite::ComponentField, kind);
				};
			if (!meta->remapAssetRefsPtr(storage.Get(), remap)) return 0;

			JsonValue after;
			meta->serializePtr(storage.Get(), after);

			int count = 0;
			std::vector<std::string> keys;
			for (const auto& entry : component.GetObject()) keys.push_back(entry.first);
			for (const std::string& key : keys) {
				if (!after.Contains(key) || SameJson(before[key], after[key])) continue;
				component.Set(key, after[key]);
				++count;
			}
			return count;
		}


		/** 型名 → コンポーネントの JSON のオブジェクト(components / addedComponents)を置き換える */
		int RemapComponents(JsonValue& components, const AssetRefReplaceFn& replace)
		{
			if (!components.IsObject()) return 0;

			int count = 0;
			std::vector<std::string> typeNames;
			for (const auto& entry : components.GetObject()) typeNames.push_back(entry.first);
			for (const std::string& typeName : typeNames) {
				JsonValue component = components[typeName];
				const int changed = RemapComponent(typeName, component, replace);
				if (changed == 0) continue;
				components.Set(typeName, std::move(component));
				count += changed;
			}
			return count;
		}


		int RemapLevel(JsonValue& level, const AssetRefReplaceFn& replace);


		/** ノード(override・override の子も同じ形でたどる)を置き換える */
		int RemapNode(JsonValue& node, const AssetRefReplaceFn& replace)
		{
			if (!node.IsObject()) return 0;
			int count = 0;

			if (node[KEY_PREFAB].IsString()) {
				std::string value = node[KEY_PREFAB].AsString();
				if (replace(value, AssetRefSite::PrefabReference, aq::ecs::AssetKind::Prefab)) {
					node.Set(KEY_PREFAB, JsonValue(value));
					++count;
				}
			}

			for (const char* key : { KEY_COMPONENTS, KEY_ADDED_COMPONENTS }) {
				if (!node[key].IsObject()) continue;
				JsonValue components = node[key];
				const int changed = RemapComponents(components, replace);
				if (changed == 0) continue;
				node.Set(key, std::move(components));
				count += changed;
			}

			if (node[KEY_CHILDREN].IsArray()) {
				int       changed  = 0;
				JsonValue children = JsonValue::MakeArray();
				for (const JsonValue& child : node[KEY_CHILDREN].GetArray()) {
					JsonValue copy = child;
					changed += RemapNode(copy, replace);
					children.PushBack(std::move(copy));
				}
				if (changed > 0) {
					node.Set(KEY_CHILDREN, std::move(children));
					count += changed;
				}
			}

			if (node[KEY_OVERRIDES].IsObject()) {
				JsonValue overrides = node[KEY_OVERRIDES];
				const int changed = RemapNode(overrides, replace);
				if (changed > 0) {
					node.Set(KEY_OVERRIDES, std::move(overrides));
					count += changed;
				}
			}

			// インラインのサブ Level の中身(Level の形)もたどる
			count += RemapLevel(node, replace);
			return count;
		}


		/** Level の entities と subLevels を置き換える(Level の形でなければ何もしない) */
		int RemapLevel(JsonValue& level, const AssetRefReplaceFn& replace)
		{
			if (!level.IsObject()) return 0;
			int count = 0;

			if (level[KEY_ENTITIES].IsArray()) {
				int       changed  = 0;
				JsonValue entities = JsonValue::MakeArray();
				for (const JsonValue& entity : level[KEY_ENTITIES].GetArray()) {
					JsonValue copy = entity;
					changed += RemapNode(copy, replace);
					entities.PushBack(std::move(copy));
				}
				if (changed > 0) {
					level.Set(KEY_ENTITIES, std::move(entities));
					count += changed;
				}
			}

			if (level[KEY_SUB_LEVELS].IsArray()) {
				int       changed   = 0;
				JsonValue subLevels = JsonValue::MakeArray();
				for (const JsonValue& sub : level[KEY_SUB_LEVELS].GetArray()) {
					JsonValue copy = sub;
					if (copy.IsObject() && copy[KEY_LEVEL].IsString()) {
						std::string value = copy[KEY_LEVEL].AsString();
						if (replace(value, AssetRefSite::SubLevel, aq::ecs::AssetKind::Level)) {
							copy.Set(KEY_LEVEL, JsonValue(value));
							++changed;
						}
					} else if (copy.IsObject() && copy[KEY_LEVEL].IsObject()) {
						// インラインのサブ Level は同じファイルの中なので、基準のフォルダも同じ
						JsonValue inlineLevel = copy[KEY_LEVEL];
						const int inlineChanged = RemapLevel(inlineLevel, replace);
						if (inlineChanged > 0) {
							copy.Set(KEY_LEVEL, std::move(inlineLevel));
							changed += inlineChanged;
						}
					}
					subLevels.PushBack(std::move(copy));
				}
				if (changed > 0) {
					level.Set(KEY_SUB_LEVELS, std::move(subLevels));
					count += changed;
				}
			}
			return count;
		}


		/** パスらしい文字列か('/' か '.' を含む。InstancedStaticMesh の mesh の名前などは移行の対象にしない) */
		bool LooksLikePath(const std::string& value)
		{
			return value.find('/') != std::string::npos || value.find('\\') != std::string::npos || value.find('.') != std::string::npos;
		}


		/** ファイルを丸ごと読む。開けなければ false */
		bool ReadBinaryFile(const std::string& path, std::string& outText)
		{
			std::ifstream stream(fs::path(path), std::ios::binary);
			if (!stream) return false;
			outText.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
			return true;
		}
	}




	int AssetMigrationResult::WrittenCount() const
	{
		int count = 0;
		for (const AssetMigrationFileResult& file : files) count += file.written ? 1 : 0;
		return count;
	}


	int AssetMigrationResult::ConvertedCount() const
	{
		int count = 0;
		for (const AssetMigrationFileResult& file : files) count += file.converted;
		return count;
	}


	int AssetMigrationResult::UnresolvedCount() const
	{
		int count = 0;
		for (const AssetMigrationFileResult& file : files) count += static_cast<int>(file.unresolved.size());
		return count;
	}


	int AssetMigrationResult::SkippedBomCount() const
	{
		int count = 0;
		for (const AssetMigrationFileResult& file : files) count += file.skippedBom ? 1 : 0;
		return count;
	}


	int AssetMigrationResult::FailedCount() const
	{
		int count = 0;
		for (const AssetMigrationFileResult& file : files) count += file.failed ? 1 : 0;
		return count;
	}


	/************************************/




	int AssetMigration::RemapReferences(JsonValue& json, const AssetRefReplaceFn& replace)
	{
		if (!json.IsObject() || !replace) return 0;
		// Level のルートは entities / subLevels、Prefab はノード。RemapNode は Level の形もたどる
		return RemapNode(json, replace);
	}


	AssetRefReplaceFn AssetMigration::MakeToGuidReplacer(const std::string& baseDir, const FindGuidFn& findGuid, std::vector<std::string>* unresolved)
	{
		return [baseDir, findGuid, unresolved](std::string& value, const AssetRefSite site, const aq::ecs::AssetKind)
			{
				if (value.empty() || aq::res::IsAssetGuidReference(value)) return false;

				std::string path;
				std::string subAsset;   // "#…"(クリップだけ)
				switch (site) {
				case AssetRefSite::ComponentField:
					if (!LooksLikePath(value)) return false;
					path = NormalizeSlash(value);
					break;
				case AssetRefSite::AnimationClip:
				{
					const size_t hash = value.find('#');
					path = NormalizeSlash(value.substr(0, hash));
					if (hash != std::string::npos) subAsset = value.substr(hash);
					break;
				}
				case AssetRefSite::PrefabReference:
				case AssetRefSite::SubLevel:
					path = JoinReference(baseDir, value);
					break;
				}

				const std::string guid = findGuid ? findGuid(path) : std::string();
				if (guid.empty()) {
					if (unresolved != nullptr) unresolved->push_back(value);
					return false;
				}
				value = guid + subAsset;
				return true;
			};
	}


	AssetRefReplaceFn AssetMigration::MakeToPathReplacer(const std::string& baseDir, const FindPathFn& findPath)
	{
		return [baseDir, findPath](std::string& value, const AssetRefSite site, const aq::ecs::AssetKind)
			{
				if (!aq::res::IsAssetGuidReference(value) || !findPath) return false;

				const size_t      hash     = value.find('#');
				const std::string guid     = value.substr(0, hash);
				const std::string subAsset = (hash == std::string::npos) ? std::string() : value.substr(hash);
				const std::string path     = findPath(guid);
				if (path.empty()) return false;

				if (site == AssetRefSite::PrefabReference || site == AssetRefSite::SubLevel) {
					value = MakeRelative(baseDir, path);
				} else {
					value = path + subAsset;
				}
				return true;
			};
	}


	bool AssetMigration::MigrateFile(const std::string& filePath, const std::string& baseDir, const FindGuidFn& findGuid,
	                                 AssetMigrationFileResult& outResult)
	{
		outResult      = AssetMigrationFileResult();
		outResult.path = NormalizeSlash(filePath);

		std::string text;
		if (!ReadBinaryFile(filePath, text)) {
			outResult.failed = true;
			outResult.error  = "cannot read";
			return false;
		}

		// BOM 付きは JsonParser::ParseFile が読めない(ゲームも読めない)ので、触らずに知らせる
		if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF
		    && static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) {
			outResult.skippedBom = true;
			return true;
		}

		JsonValue json = aq::util::JsonParser::ParseString(text);
		if (!json.IsObject()) {
			outResult.failed = true;
			outResult.error  = "cannot parse";
			return false;
		}

		outResult.converted = RemapReferences(json, MakeToGuidReplacer(baseDir, findGuid, &outResult.unresolved));
		if (outResult.converted == 0) return true;

		// 読んだときの改行と先頭のコメントを保つ(エディタの通常の保存は LF のまま)
		const aq::util::JsonNewline newline = (text.find("\r\n") != std::string::npos) ? aq::util::JsonNewline::CRLF : aq::util::JsonNewline::LF;
		const std::string           comments = aq::util::JsonParser::ExtractLeadingComments(text);
		if (!aq::util::JsonSerializer::WriteFileAtomic(filePath.c_str(), json, comments, newline)) {
			outResult.failed = true;
			outResult.error  = "cannot write";
			return false;
		}
		outResult.written = true;
		return true;
	}


	AssetMigrationResult AssetMigration::MigrateFolder(const std::string& root, const FindGuidFn& findGuid)
	{
		AssetMigrationResult result;
		const std::string    rootPath = NormalizeSlash(root);

		// 対象のファイルを集める('.' で始まる名前は中へ降りない・拾わない。AssetDatabase と同じ)
		std::vector<std::string> relatives;
		{
			std::error_code error;
			fs::recursive_directory_iterator it(fs::path(rootPath), error);
			const fs::recursive_directory_iterator end;
			if (error) {
				Log("cannot open the folder: " + rootPath);
				return result;
			}
			for (; it != end; it.increment(error)) {
				if (error) {
					Log("scan stopped: " + rootPath + " (" + error.message() + ")");
					break;
				}
				const std::string name = it->path().filename().string();
				std::error_code   statusError;
				const fs::file_status status = it->symlink_status(statusError);
				if (statusError) continue;
				if (!name.empty() && name[0] == '.') {
					if (fs::is_directory(status)) it.disable_recursion_pending();
					continue;
				}
				if (!fs::is_regular_file(status)) continue;
				if (!EndsWithIgnoreCase(name, LEVEL_SUFFIX) && !EndsWithIgnoreCase(name, PREFAB_SUFFIX)) continue;

				const std::string relative = fs::relative(it->path(), fs::path(rootPath), statusError).generic_string();
				if (statusError || relative.empty()) continue;
				relatives.push_back(relative);
			}
		}
		std::sort(relatives.begin(), relatives.end());

		for (const std::string& relative : relatives) {
			// 参照の基準は表のパスの形("Assets/<フォルダ>")にする(FindGuid は "Assets/…" で引く)
			const size_t      slash   = relative.find_last_of('/');
			const std::string baseDir = (slash == std::string::npos)
				? std::string(ASSET_ROOT_NAME)
				: std::string(ASSET_ROOT_NAME) + "/" + relative.substr(0, slash);

			AssetMigrationFileResult file;
			MigrateFile(rootPath + "/" + relative, baseDir, findGuid, file);
			result.files.push_back(std::move(file));
		}
		return result;
	}


	void AssetMigration::LogResult(const AssetMigrationResult& result)
	{
		for (const AssetMigrationFileResult& file : result.files) {
			if (file.skippedBom) {
				Log("skipped (UTF-8 BOM): " + file.path);
				continue;
			}
			if (file.failed) {
				Log("failed (" + file.error + "): " + file.path);
				continue;
			}
			if (file.written) {
				Log("converted " + std::to_string(file.converted) + " reference(s): " + file.path);
			}
			if (!file.unresolved.empty()) {
				std::string line = std::to_string(file.unresolved.size()) + " unresolved path(s) left as is: " + file.path + " (";
				for (size_t i = 0; i < file.unresolved.size(); ++i) {
					if (i > 0) line += ", ";
					line += file.unresolved[i];
				}
				line += ")";
				Log(line);
			}
		}

		Log(std::to_string(result.files.size()) + " file(s), " + std::to_string(result.WrittenCount()) + " written, "
			+ std::to_string(result.ConvertedCount()) + " converted, " + std::to_string(result.UnresolvedCount()) + " unresolved, "
			+ std::to_string(result.SkippedBomCount()) + " skipped (BOM), " + std::to_string(result.FailedCount()) + " failed");
	}
}
