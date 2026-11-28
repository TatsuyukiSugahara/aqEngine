#include "aq.h"
#include "OverrideEdit.h"
#include <algorithm>


namespace editor
{
	namespace
	{
		using aq::util::JsonValue;


		/** オブジェクトから key を除く(JsonValue に削除が無いので作り直す)。無ければ false */
		bool EraseKey(JsonValue& object, const std::string& key)
		{
			if (!object.IsObject() || !object.Contains(key)) return false;
			JsonValue rebuilt = JsonValue::MakeObject();
			for (const auto& [name, value] : object.GetObject()) {
				if (name != key) rebuilt.Set(name, value);
			}
			object = std::move(rebuilt);
			return true;
		}


		/** overrides.<section> から typeName を除く。除いて空になった section はキーごと消す。無ければ false */
		bool EraseSectionMember(JsonValue& overrides, const char* section, const std::string& typeName)
		{
			if (!overrides[section].IsObject() || !overrides[section].Contains(typeName)) return false;
			JsonValue inner = overrides[section];
			EraseKey(inner, typeName);
			if (inner.GetObject().empty()) {
				EraseKey(overrides, section);
			} else {
				overrides.Set(section, std::move(inner));
			}
			return true;
		}


		/** overrides.<section>.<typeName> の各キーへ fields の値を書く(無ければ作る) */
		void WriteSectionFields(JsonValue& overrides, const char* section, const std::string& typeName, const JsonValue& fields)
		{
			JsonValue inner     = overrides[section].IsObject() ? overrides[section] : JsonValue::MakeObject();
			JsonValue component = inner[typeName].IsObject() ? inner[typeName] : JsonValue::MakeObject();
			for (const auto& [key, value] : fields.GetObject()) {
				component.Set(key, value);
			}
			inner.Set(typeName, std::move(component));
			overrides.Set(section, std::move(inner));
		}
	}


	bool OverrideEdit::IsFieldOverridden(const JsonValue& overrides, const std::string& typeName, const std::string& key)
	{
		// addedComponents は型ごとの置き換えなので、その型のすべてのキーが override の値になる
		if (IsInAddedComponents(overrides, typeName)) return true;
		const JsonValue& component = overrides[KEY_COMPONENTS][typeName];
		return component.IsObject() && component.Contains(key);
	}


	bool OverrideEdit::IsComponentOverridden(const JsonValue& overrides, const std::string& typeName)
	{
		return overrides[KEY_COMPONENTS].Contains(typeName) || IsInAddedComponents(overrides, typeName);
	}


	bool OverrideEdit::IsInAddedComponents(const JsonValue& overrides, const std::string& typeName)
	{
		return overrides[KEY_ADDED_COMPONENTS].Contains(typeName);
	}


	bool OverrideEdit::IsRemoved(const JsonValue& overrides, const std::string& typeName)
	{
		const std::vector<std::string> removed = GetRemovedComponents(overrides);
		return std::find(removed.begin(), removed.end(), typeName) != removed.end();
	}


	OverrideEdit::ComponentMark OverrideEdit::GetComponentMark(const JsonValue& overrides, const std::string& typeName, const bool inBase)
	{
		if (!IsComponentOverridden(overrides, typeName)) return ComponentMark::None;
		return inBase ? ComponentMark::Overridden : ComponentMark::Added;
	}


	std::vector<std::string> OverrideEdit::GetOverriddenKeys(const JsonValue& overrides, const std::string& typeName)
	{
		std::vector<std::string> keys;
		const JsonValue& component = overrides[KEY_COMPONENTS][typeName];
		for (const auto& [key, value] : component.GetObject()) {
			keys.push_back(key);
		}
		// オブジェクトは順序を持たないので、表示が毎回同じ並びになるようにそろえる
		std::sort(keys.begin(), keys.end());
		return keys;
	}


	std::vector<std::string> OverrideEdit::GetRemovedComponents(const JsonValue& overrides)
	{
		std::vector<std::string> names;
		for (const JsonValue& entry : overrides[KEY_REMOVED_COMPONENTS].GetArray()) {
			if (entry.IsString()) names.push_back(entry.AsString());
		}
		return names;
	}


	bool OverrideEdit::SetField(JsonValue& overrides, const std::string& typeName, const JsonValue& fields)
	{
		if (!overrides.IsObject() || typeName.empty()) return false;
		if (!fields.IsObject() || fields.GetObject().empty()) return false;
		// 消された型は解決結果に無いので、書いても効かない
		if (IsRemoved(overrides, typeName)) return false;

		const char* section = IsInAddedComponents(overrides, typeName) ? KEY_ADDED_COMPONENTS : KEY_COMPONENTS;
		WriteSectionFields(overrides, section, typeName, fields);
		return true;
	}


	bool OverrideEdit::SetField(JsonValue& overrides, const std::string& typeName, const std::string& key, const JsonValue& value)
	{
		JsonValue fields = JsonValue::MakeObject();
		fields.Set(key, value);
		return SetField(overrides, typeName, fields);
	}


	bool OverrideEdit::RevertField(JsonValue& overrides, const std::string& typeName, const std::string& key)
	{
		if (!overrides.IsObject()) return false;
		// addedComponents は型ごとの置き換えなので、キーだけを消すと残りのキーが既定値になってしまう
		if (IsInAddedComponents(overrides, typeName)) return false;

		const JsonValue& existing = overrides[KEY_COMPONENTS][typeName];
		if (!existing.IsObject() || !existing.Contains(key)) return false;

		JsonValue component = existing;
		EraseKey(component, key);
		if (component.GetObject().empty()) {
			EraseSectionMember(overrides, KEY_COMPONENTS, typeName);
		} else {
			JsonValue inner = overrides[KEY_COMPONENTS];
			inner.Set(typeName, std::move(component));
			overrides.Set(KEY_COMPONENTS, std::move(inner));
		}
		return true;
	}


	bool OverrideEdit::RevertComponent(JsonValue& overrides, const std::string& typeName)
	{
		if (!overrides.IsObject()) return false;
		const bool erasedComponents = EraseSectionMember(overrides, KEY_COMPONENTS, typeName);
		const bool erasedAdded      = EraseSectionMember(overrides, KEY_ADDED_COMPONENTS, typeName);
		return erasedComponents || erasedAdded;
	}


	bool OverrideEdit::RevertAll(JsonValue& overrides)
	{
		if (!overrides.IsObject()) return false;
		// 子の override(children / removedChildren)と名前は残す(子は E12b で個別に戻す)
		const bool erasedComponents = EraseKey(overrides, KEY_COMPONENTS);
		const bool erasedAdded      = EraseKey(overrides, KEY_ADDED_COMPONENTS);
		const bool erasedRemoved    = EraseKey(overrides, KEY_REMOVED_COMPONENTS);
		return erasedComponents || erasedAdded || erasedRemoved;
	}


	bool OverrideEdit::AddComponent(JsonValue& overrides, const std::string& typeName, const JsonValue& defaultJson)
	{
		if (!overrides.IsObject() || typeName.empty()) return false;
		if (IsRemoved(overrides, typeName)) return false;

		// 基準に無い型なので、Merge でも置き換えでも同じ。今の BuildReferenceOverrides が新しく足した型を書くのと同じく components に書く
		JsonValue inner = overrides[KEY_COMPONENTS].IsObject() ? overrides[KEY_COMPONENTS] : JsonValue::MakeObject();
		inner.Set(typeName, defaultJson.IsObject() ? defaultJson : JsonValue::MakeObject());
		overrides.Set(KEY_COMPONENTS, std::move(inner));
		EraseSectionMember(overrides, KEY_ADDED_COMPONENTS, typeName);
		return true;
	}


	bool OverrideEdit::RemoveComponent(JsonValue& overrides, const std::string& typeName, const bool inBase)
	{
		if (!overrides.IsObject() || typeName.empty()) return false;

		if (!inBase) {
			// 足した型: override から消せば解決結果からも消える
			return RevertComponent(overrides, typeName);
		}

		if (IsRemoved(overrides, typeName)) return false;
		// 同じ patch の removedComponents は components / addedComponents の同じ型も無効にするが、書き出しに残さない
		RevertComponent(overrides, typeName);

		JsonValue removed = overrides[KEY_REMOVED_COMPONENTS].IsArray() ? overrides[KEY_REMOVED_COMPONENTS] : JsonValue::MakeArray();
		removed.PushBack(JsonValue(typeName));
		overrides.Set(KEY_REMOVED_COMPONENTS, std::move(removed));
		return true;
	}


	bool OverrideEdit::RestoreComponent(JsonValue& overrides, const std::string& typeName)
	{
		if (!overrides.IsObject() || !IsRemoved(overrides, typeName)) return false;

		// 文字列でない要素(読めないもの)は並びのまま残す
		JsonValue removed = JsonValue::MakeArray();
		for (const JsonValue& entry : overrides[KEY_REMOVED_COMPONENTS].GetArray()) {
			if (entry.IsString() && entry.AsString() == typeName) continue;
			removed.PushBack(entry);
		}
		if (removed.Size() == 0) {
			EraseKey(overrides, KEY_REMOVED_COMPONENTS);
		} else {
			overrides.Set(KEY_REMOVED_COMPONENTS, std::move(removed));
		}
		return true;
	}
}
