#include "aq.h"
#include "PrefabApply.h"
#include "PrefabAuthoring.h"
#include "ECS/PrefabEditor.h"
#include "Level/LevelEditModel.h"
#include "Resource/Resource.h"
#include "Resource/AssetManifest.h"
#include <filesystem>
#include <set>
#include <system_error>


namespace editor
{
	namespace
	{
		using aq::util::JsonValue;

		/** override と Prefab のキー */
		static constexpr const char* KEY_COMPONENTS         = "components";
		static constexpr const char* KEY_ADDED_COMPONENTS   = "addedComponents";
		static constexpr const char* KEY_REMOVED_COMPONENTS = "removedComponents";
		static constexpr const char* KEY_PREFAB             = "prefab";
		static constexpr const char* KEY_OVERRIDES          = "overrides";


		/** '\' を '/' にする */
		std::string ToSlash(const std::string& path)
		{
			std::string result = path;
			for (char& c : result) {
				if (c == '\\') c = '/';
			}
			return result;
		}


		/**
		 * 基準ディレクトリと参照を結合した論理パス(PrefabSerializer の JoinPath と同じ規則。絶対パスか基準が空ならそのまま)。
		 * GUID ならマニフェストのパス(基準ディレクトリと結合しない。設計書/エディタ/E13_アセットGUID.md 2.)
		 */
		std::string JoinReference(const std::string& baseDir, const std::string& reference)
		{
			if (aq::res::IsAssetGuidReference(reference)) return ToSlash(aq::res::ResolveAssetReference(reference));
			if (PrefabAuthoring::IsAbsoluteReference(reference) || baseDir.empty()) return ToSlash(reference);
			return ToSlash(baseDir + "/" + reference);
		}


		/** オブジェクトから key を除く(JsonValue に削除が無いので作り直す) */
		void EraseKey(JsonValue& object, const char* key)
		{
			if (!object.IsObject() || !object.Contains(key)) return;
			JsonValue rebuilt = JsonValue::MakeObject();
			for (const auto& [name, value] : object.GetObject()) {
				if (name != key) rebuilt.Set(name, value);
			}
			object = std::move(rebuilt);
		}
	}


	PrefabApply::Target PrefabApply::CheckTarget(const aq::level::LevelEditModel& model, const uint32_t nodeId)
	{
		Target target;
		const aq::ecs::PrefabEditNode* node = model.FindNode(nodeId);
		if (node == nullptr || node->prefabRef.empty()) {
			target.reason = "Not a prefab reference";
			return target;
		}

		// 論理パスを実際のファイルのパスに直す。見つからなければ(入力がそのまま返るので存在で確かめる)適用しない
		target.logicalPath = JoinReference(model.GetBaseDir(), node->prefabRef);
		const std::string resolved = aq::res::ResolveExistingResourcePath(target.logicalPath);
		std::error_code   ec;
		if (!std::filesystem::is_regular_file(std::filesystem::path(resolved), ec) || ec) {
			target.reason = "Prefab file not found: " + target.logicalPath;
			return target;
		}
		// 表示とログで読みやすいよう、"Levels/../Prefabs" のような .. を畳む。フォルダがシンボリックリンクだと字句で畳んだ先が
		// 別のファイルになることがあるので、同じファイルを指すときだけ畳んだパスを使う
		const std::string normalized = std::filesystem::path(resolved).lexically_normal().generic_string();
		std::error_code   equivalentError;
		const bool        sameFile = std::filesystem::equivalent(std::filesystem::path(resolved), std::filesystem::path(normalized), equivalentError);
		target.realPath = (sameFile && !equivalentError) ? normalized : resolved;

		const JsonValue root = aq::util::JsonParser::ParseFile(target.realPath.c_str());
		if (!root.IsObject()) {
			target.reason = "Cannot read the prefab file: " + target.realPath;
			return target;
		}
		// 根が参照なら、根の components に書いても参照先の編集にならない
		if (root.Contains(KEY_PREFAB)) {
			target.reason = "The prefab root is a reference to another prefab";
			return target;
		}
		// 実体の根でも、最後に自分の overrides が当たるので、components に書くと解決結果が変わってしまう
		const JsonValue& rootOverrides = root[KEY_OVERRIDES];
		if (root.Contains(KEY_OVERRIDES) && !(rootOverrides.IsObject() && rootOverrides.GetObject().empty())) {
			target.reason = "The prefab root has its own overrides";
			return target;
		}
		target.canApply = true;
		return target;
	}


	bool PrefabApply::ApplyOverridesToRoot(JsonValue& prefabRoot, const JsonValue& overrides)
	{
		if (!prefabRoot.IsObject()) return false;

		std::set<std::string> removed;
		for (const JsonValue& entry : overrides[KEY_REMOVED_COMPONENTS].GetArray()) {
			if (entry.IsString()) removed.insert(entry.AsString());
		}

		// 消された型を除いた根のコンポーネントへ、components を Merge し、addedComponents を型ごとに置き換える
		JsonValue components = JsonValue::MakeObject();
		for (const auto& [typeName, value] : prefabRoot[KEY_COMPONENTS].GetObject()) {
			if (removed.count(typeName) == 0) components.Set(typeName, value);
		}
		for (const auto& [typeName, value] : overrides[KEY_COMPONENTS].GetObject()) {
			if (removed.count(typeName) != 0) continue;
			if (components.Contains(typeName)) {
				JsonValue merged = components[typeName];
				merged.Merge(value);
				components.Set(typeName, std::move(merged));
			} else {
				components.Set(typeName, value);
			}
		}
		for (const auto& [typeName, value] : overrides[KEY_ADDED_COMPONENTS].GetObject()) {
			if (removed.count(typeName) == 0) components.Set(typeName, value);
		}
		prefabRoot.Set(KEY_COMPONENTS, std::move(components));
		return true;
	}


	JsonValue PrefabApply::StripRootComponentOverrides(const JsonValue& overrides)
	{
		JsonValue stripped = overrides.IsObject() ? overrides : JsonValue::MakeObject();
		EraseKey(stripped, KEY_COMPONENTS);
		EraseKey(stripped, KEY_ADDED_COMPONENTS);
		EraseKey(stripped, KEY_REMOVED_COMPONENTS);
		return stripped;
	}


	bool PrefabApply::Apply(aq::level::LevelEditModel& model, const uint32_t nodeId, std::string& outRealPath, std::string& error)
	{
		const Target target = CheckTarget(model, nodeId);
		if (!target.canApply) {
			error = target.reason;
			return false;
		}

		JsonValue overrides;
		if (!model.GetReferenceOverrides(nodeId, overrides)) {
			error = "Not a prefab reference";
			return false;
		}

		// 実際のパスだけで読み書きする。生の JSON と先頭のコメントを読むので、読めない型・子・名前はそのまま残る
		JsonValue root = aq::util::JsonParser::ParseFile(target.realPath.c_str());
		const std::string comments = aq::util::JsonParser::ReadLeadingComments(target.realPath.c_str());
		if (!ApplyOverridesToRoot(root, overrides)) {
			error = "Cannot read the prefab file: " + target.realPath;
			return false;
		}
		if (!aq::util::JsonSerializer::WriteFileAtomic(target.realPath.c_str(), root, comments)) {
			error = "Cannot write the prefab file: " + target.realPath;
			return false;
		}

		// 書けたら、当てた分の override を消す(解決結果は適用の前と同じになる)。子の override は残す
		if (!model.SetReferenceOverrides(nodeId, StripRootComponentOverrides(overrides))) {
			error = "The prefab was written, but the overrides could not be cleared: " + target.realPath;
			outRealPath = target.realPath;
			return false;
		}
		outRealPath = target.realPath;
		return true;
	}
}
