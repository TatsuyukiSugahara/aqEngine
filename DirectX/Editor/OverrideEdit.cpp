#include "aq.h"
#include "OverrideEdit.h"
#include <algorithm>
#include <cstdint>
#include <functional>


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


	/************************************/




	namespace
	{
		/** 道筋の段の種類 */
		enum class ItemKind : uint8_t
		{
			Patch,   // 基準にある子への patch(根の overrides も同じ書き方)
			Added,   // override で足した子(項目そのものが子の実体)
		};

		/** 道筋の先の項目へ当てる操作。target は Patch なら patch の項目、Added なら項目そのもの */
		using ItemEditFn = std::function<bool(JsonValue& target, ItemKind kind, const JsonValue& baseNode)>;


		/** 文字列の配列 key に name があるか */
		bool ContainsName(const JsonValue& object, const char* key, const std::string& name)
		{
			for (const JsonValue& entry : object[key].GetArray()) {
				if (entry.IsString() && entry.AsString() == name) return true;
			}
			return false;
		}


		/** 基準のノードの子のうち、名前が name の先頭(無ければ nullptr) */
		const JsonValue* FindBaseChild(const JsonValue& baseNode, const std::string& name)
		{
			for (const JsonValue& child : baseNode[OverrideEdit::KEY_CHILDREN].GetArray()) {
				if (child[OverrideEdit::KEY_NAME].IsString() && child[OverrideEdit::KEY_NAME].AsString() == name) return &child;
			}
			return nullptr;
		}


		/** 項目の name(無ければ空) */
		std::string ItemName(const JsonValue& item)
		{
			return item[OverrideEdit::KEY_NAME].IsString() ? item[OverrideEdit::KEY_NAME].AsString() : std::string();
		}


		/** 足した子の項目が参照か、空でない overrides を持つ(その子孫は編集できない) */
		bool HasOwnReference(const JsonValue& item)
		{
			if (item.Contains(OverrideEdit::KEY_PREFAB)) return true;
			const JsonValue& overrides = item[OverrideEdit::KEY_OVERRIDES];
			return overrides.IsObject() && !overrides.GetObject().empty();
		}


		/** patch の項目が name だけ(ほかのキーが無い) */
		bool IsEmptyPatchItem(const JsonValue& item)
		{
			for (const auto& [key, value] : item.GetObject()) {
				if (key != OverrideEdit::KEY_NAME) return false;
			}
			return true;
		}


		/** 項目の children を items で置き換える(空ならキーごと消す) */
		void SetChildren(JsonValue& target, const std::vector<JsonValue>& items)
		{
			if (items.empty()) {
				EraseKey(target, OverrideEdit::KEY_CHILDREN);
				return;
			}
			JsonValue children = JsonValue::MakeArray();
			for (const JsonValue& item : items) {
				children.PushBack(item);
			}
			target.Set(OverrideEdit::KEY_CHILDREN, std::move(children));
		}


		/** 項目の children の写し */
		std::vector<JsonValue> ChildrenOf(const JsonValue& target)
		{
			const JsonValue::Array& array = target[OverrideEdit::KEY_CHILDREN].GetArray();
			return std::vector<JsonValue>(array.begin(), array.end());
		}


		/**
		 * Patch の親の children のうち、override で足した子の項目で解決後の名前が name のものの位置(無ければ SIZE_MAX)。
		 * 基準にある子の名前の項目は patch なので除き、removedChildren にある名前の項目は解決で無視されるので除く
		 */
		size_t FindAddedItem(const std::vector<JsonValue>& items, const JsonValue& patch, const JsonValue& baseNode, const std::string& name)
		{
			for (size_t i = 0; i < items.size(); ++i) {
				const std::string itemName = ItemName(items[i]);
				if (FindBaseChild(baseNode, itemName) != nullptr) continue;
				if (ContainsName(patch, OverrideEdit::KEY_REMOVED_CHILDREN, itemName)) continue;
				if (OverrideEdit::ResolvedItemName(items[i]) == name) return i;
			}
			return SIZE_MAX;
		}


		/** Added の親の children(実体の列)のうち、解決後の名前が name の先頭の位置(無ければ SIZE_MAX) */
		size_t FindEntry(const std::vector<JsonValue>& items, const std::string& name)
		{
			for (size_t i = 0; i < items.size(); ++i) {
				if (OverrideEdit::ResolvedItemName(items[i]) == name) return i;
			}
			return SIZE_MAX;
		}


		/**
		 * target(kind の項目)から path[index] 以降をたどり、道筋の先の項目へ fn を当てる。
		 * Patch の子の項目は無ければ { name } で作り、当てた後に空(name だけ)なら消す。fn か道筋が失敗したら false(target は変えない)
		 */
		bool EditAt(JsonValue& target, const ItemKind kind, const JsonValue& baseNode, const OverrideChildPath& path, const size_t index,
		            const ItemEditFn& fn)
		{
			if (index == path.size()) return fn(target, kind, baseNode);

			const std::string& name = path[index];
			// 足した参照の子・自分の overrides を持つ足した子の子孫は、項目の children を書いても反映されない
			if (kind == ItemKind::Added && HasOwnReference(target)) return false;

			std::vector<JsonValue> items = ChildrenOf(target);
			if (kind == ItemKind::Patch) {
				// 基準にある子で消されていなければ patch。そうでなければ override で足した子(消された名前の項目は解決で無視される)
				const JsonValue* baseChild = ContainsName(target, OverrideEdit::KEY_REMOVED_CHILDREN, name) ? nullptr : FindBaseChild(baseNode, name);
				if (baseChild != nullptr) {
					// 基準にある子: 名前が同じ先頭の項目が patch(ApplyPatch と同じ)。無ければ作る
					size_t found = SIZE_MAX;
					for (size_t i = 0; i < items.size(); ++i) {
						if (ItemName(items[i]) == name) {
							found = i;
							break;
						}
					}
					JsonValue sub = JsonValue::MakeObject();
					if (found != SIZE_MAX) {
						sub = items[found];
					} else {
						sub.Set(OverrideEdit::KEY_NAME, JsonValue(name));
					}
					if (!EditAt(sub, ItemKind::Patch, *baseChild, path, index + 1, fn)) return false;

					if (IsEmptyPatchItem(sub)) {
						if (found != SIZE_MAX) items.erase(items.begin() + static_cast<std::ptrdiff_t>(found));
					} else if (found != SIZE_MAX) {
						items[found] = std::move(sub);
					} else {
						items.push_back(std::move(sub));
					}
				} else {
					// override で足した子: 項目そのものが子の実体
					const size_t found = FindAddedItem(items, target, baseNode, name);
					if (found == SIZE_MAX) return false;
					JsonValue sub = items[found];
					if (!EditAt(sub, ItemKind::Added, JsonValue::Null(), path, index + 1, fn)) return false;
					items[found] = std::move(sub);
				}
			} else {
				const size_t found = FindEntry(items, name);
				if (found == SIZE_MAX) return false;
				JsonValue sub = items[found];
				if (!EditAt(sub, ItemKind::Added, JsonValue::Null(), path, index + 1, fn)) return false;
				items[found] = std::move(sub);
			}

			SetChildren(target, items);
			return true;
		}


		/** 根(overrides)から道筋をたどって fn を当てる。失敗したら overrides を変えない */
		bool EditPath(JsonValue& overrides, const JsonValue& baseRoot, const OverrideChildPath& path, const ItemEditFn& fn)
		{
			if (!overrides.IsObject()) return false;
			JsonValue edited = overrides;
			if (!EditAt(edited, ItemKind::Patch, baseRoot, path, 0, fn)) return false;
			overrides = std::move(edited);
			return true;
		}


		/** 兄弟と重ならない名前(baseName、重なれば baseName_1 から順に) */
		std::string MakeFreeName(const std::vector<std::string>& taken, const std::string& baseName)
		{
			const auto isTaken = [&taken](const std::string& name)
				{
					return std::find(taken.begin(), taken.end(), name) != taken.end();
				};
			if (!isTaken(baseName)) return baseName;
			for (uint32_t i = 1; ; ++i) {
				const std::string candidate = baseName + "_" + std::to_string(i);
				if (!isTaken(candidate)) return candidate;
			}
		}


		/** target(kind の項目)の子として使われている名前(基準の子・removedChildren・項目の名前と解決後の名前) */
		std::vector<std::string> TakenChildNames(const JsonValue& target, const ItemKind kind, const JsonValue& baseNode)
		{
			std::vector<std::string> taken;
			if (kind == ItemKind::Patch) {
				for (const JsonValue& child : baseNode[OverrideEdit::KEY_CHILDREN].GetArray()) {
					taken.push_back(ItemName(child));
				}
				for (const JsonValue& entry : target[OverrideEdit::KEY_REMOVED_CHILDREN].GetArray()) {
					if (entry.IsString()) taken.push_back(entry.AsString());
				}
			}
			for (const JsonValue& item : target[OverrideEdit::KEY_CHILDREN].GetArray()) {
				taken.push_back(ItemName(item));
				taken.push_back(OverrideEdit::ResolvedItemName(item));
			}
			return taken;
		}
	}


	std::string OverrideEdit::ResolvedItemName(const JsonValue& item)
	{
		const JsonValue& overrideName = item[KEY_OVERRIDES][KEY_NAME];
		if (overrideName.IsString()) return overrideName.AsString();
		return ItemName(item);
	}


	size_t OverrideEdit::CountChildrenNamed(const JsonValue& resolvedNode, const std::string& name)
	{
		size_t count = 0;
		for (const JsonValue& child : resolvedNode[KEY_CHILDREN].GetArray()) {
			if (ItemName(child) == name) ++count;
		}
		return count;
	}


	const JsonValue* OverrideEdit::FindResolvedNode(const JsonValue& resolvedRoot, const OverrideChildPath& path)
	{
		const JsonValue* node = &resolvedRoot;
		for (const std::string& name : path) {
			const JsonValue* next = nullptr;
			for (const JsonValue& child : (*node)[KEY_CHILDREN].GetArray()) {
				if (ItemName(child) == name) {
					next = &child;
					break;
				}
			}
			if (next == nullptr) return nullptr;
			node = next;
		}
		return node;
	}


	OverrideEdit::ChildState OverrideEdit::GetChildState(const JsonValue& overrides, const JsonValue& baseRoot,
	                                                     const JsonValue& resolvedRoot, const OverrideChildPath& path)
	{
		ChildState state;
		state.patch        = overrides.IsObject() ? overrides : JsonValue::MakeObject();
		state.baseNode     = baseRoot;
		state.resolvedNode = resolvedRoot;
		state.found        = true;

		ItemKind kind    = ItemKind::Patch;
		bool     blocked = false;   // 祖先か自分が、同名の兄弟・足した参照の中などで、すべての編集(Delete も)をさせない
		bool     selfRef = false;   // 自分が足した参照の子(または自分の overrides を持つ足した子)
		for (const std::string& name : path) {
			// 解決結果の木: 無ければ見つからない。同名の兄弟があれば、それと子孫は読み取り専用
			const JsonValue* resolvedChild = nullptr;
			for (const JsonValue& child : state.resolvedNode[KEY_CHILDREN].GetArray()) {
				if (ItemName(child) == name) {
					resolvedChild = &child;
					break;
				}
			}
			if (resolvedChild == nullptr) {
				state.found = false;
				return state;
			}
			if (CountChildrenNamed(state.resolvedNode, name) > 1) {
				blocked = true;
				state.readOnlyReason = "Read only: siblings share the name \"" + name + "\" (overrides match children by name)";
			}

			// 親が足した参照の子(または自分の overrides を持つ足した子)なら、子孫は編集できない
			if (selfRef) {
				blocked = true;
				state.readOnlyReason = "Read only: inside an added prefab reference or an added node with its own overrides";
			}
			selfRef = false;

			const JsonValue parentPatch = state.patch;
			const JsonValue parentBase  = state.baseNode;
			std::vector<JsonValue> items = ChildrenOf(parentPatch);
			if (kind == ItemKind::Patch && FindBaseChild(parentBase, name) != nullptr
			    && !ContainsName(parentPatch, KEY_REMOVED_CHILDREN, name)) {
				// 基準にある子: 名前が同じ先頭の項目(無ければ { name })
				state.baseNode = *FindBaseChild(parentBase, name);
				state.patch    = JsonValue::MakeObject();
				state.patch.Set(KEY_NAME, JsonValue(name));
				for (const JsonValue& item : items) {
					if (ItemName(item) == name) {
						state.patch = item;
						break;
					}
				}
			} else {
				const size_t found = (kind == ItemKind::Patch) ? FindAddedItem(items, parentPatch, parentBase, name) : FindEntry(items, name);
				kind           = ItemKind::Added;
				state.baseNode = JsonValue();
				if (found == SIZE_MAX) {
					// 解決結果にはあるが項目に結べない(起きないはず)。編集させない
					state.patch = JsonValue::MakeObject();
					blocked     = true;
					state.readOnlyReason = "Read only: the child cannot be matched to an override entry";
				} else {
					state.patch = items[found];
					selfRef     = HasOwnReference(state.patch);
				}
			}
			state.resolvedNode = *resolvedChild;
		}

		state.isAdded = (kind == ItemKind::Added);
		if (selfRef && !blocked) {
			state.readOnlyReason = "Read only: added prefab reference or added node with its own overrides (only Delete is available)";
		}
		state.readOnly    = blocked || selfRef;
		state.canDelete   = !path.empty() && !blocked;
		state.canAddChild = !state.readOnly;
		return state;
	}


	std::vector<std::string> OverrideEdit::GetRemovedChildren(const ChildState& state)
	{
		std::vector<std::string> names;
		if (state.isAdded) return names;
		for (const JsonValue& entry : state.patch[KEY_REMOVED_CHILDREN].GetArray()) {
			if (entry.IsString()) names.push_back(entry.AsString());
		}
		return names;
	}


	std::string OverrideEdit::FindFreeChildName(const JsonValue& overrides, const JsonValue& baseRoot, const OverrideChildPath& parentPath,
	                                            const std::string& baseName)
	{
		// 道筋のたどり方は変換と同じにする(写しに当てて名前だけを取り出す)
		std::string name;
		JsonValue   copy = overrides;
		EditPath(copy, baseRoot, parentPath, [&name, &baseName](JsonValue& target, const ItemKind kind, const JsonValue& baseNode)
			{
				name = MakeFreeName(TakenChildNames(target, kind, baseNode), baseName);
				return true;
			});
		return name;
	}


	bool OverrideEdit::SetChildField(JsonValue& overrides, const JsonValue& baseRoot, const OverrideChildPath& path,
	                                 const std::string& typeName, const JsonValue& fields)
	{
		return EditPath(overrides, baseRoot, path, [&typeName, &fields](JsonValue& target, const ItemKind kind, const JsonValue&)
			{
				if (kind == ItemKind::Patch) return SetField(target, typeName, fields);
				// 足した子: 項目の components を直接書く(項目そのものが子の実体)
				if (HasOwnReference(target) || typeName.empty()) return false;
				if (!fields.IsObject() || fields.GetObject().empty()) return false;
				WriteSectionFields(target, KEY_COMPONENTS, typeName, fields);
				return true;
			});
	}


	bool OverrideEdit::RevertChildField(JsonValue& overrides, const JsonValue& baseRoot, const OverrideChildPath& path,
	                                    const std::string& typeName, const std::string& key)
	{
		return EditPath(overrides, baseRoot, path, [&typeName, &key](JsonValue& target, const ItemKind kind, const JsonValue&)
			{
				return kind == ItemKind::Patch && RevertField(target, typeName, key);
			});
	}


	bool OverrideEdit::RevertChildComponent(JsonValue& overrides, const JsonValue& baseRoot, const OverrideChildPath& path,
	                                        const std::string& typeName)
	{
		return EditPath(overrides, baseRoot, path, [&typeName](JsonValue& target, const ItemKind kind, const JsonValue&)
			{
				return kind == ItemKind::Patch && RevertComponent(target, typeName);
			});
	}


	bool OverrideEdit::AddChildComponent(JsonValue& overrides, const JsonValue& baseRoot, const OverrideChildPath& path,
	                                     const std::string& typeName, const JsonValue& defaultJson)
	{
		return EditPath(overrides, baseRoot, path, [&typeName, &defaultJson](JsonValue& target, const ItemKind kind, const JsonValue&)
			{
				if (kind == ItemKind::Patch) return AddComponent(target, typeName, defaultJson);
				if (HasOwnReference(target) || typeName.empty()) return false;
				if (target[KEY_COMPONENTS].Contains(typeName)) return false;
				JsonValue components = target[KEY_COMPONENTS].IsObject() ? target[KEY_COMPONENTS] : JsonValue::MakeObject();
				components.Set(typeName, defaultJson.IsObject() ? defaultJson : JsonValue::MakeObject());
				target.Set(KEY_COMPONENTS, std::move(components));
				return true;
			});
	}


	bool OverrideEdit::RemoveChildComponent(JsonValue& overrides, const JsonValue& baseRoot, const OverrideChildPath& path,
	                                        const std::string& typeName)
	{
		return EditPath(overrides, baseRoot, path, [&typeName](JsonValue& target, const ItemKind kind, const JsonValue& baseNode)
			{
				if (kind == ItemKind::Patch) return RemoveComponent(target, typeName, baseNode[KEY_COMPONENTS].Contains(typeName));
				if (HasOwnReference(target)) return false;
				return EraseSectionMember(target, KEY_COMPONENTS, typeName);
			});
	}


	bool OverrideEdit::RestoreChildComponent(JsonValue& overrides, const JsonValue& baseRoot, const OverrideChildPath& path,
	                                         const std::string& typeName)
	{
		return EditPath(overrides, baseRoot, path, [&typeName](JsonValue& target, const ItemKind kind, const JsonValue&)
			{
				return kind == ItemKind::Patch && RestoreComponent(target, typeName);
			});
	}


	bool OverrideEdit::AddChild(JsonValue& overrides, const JsonValue& baseRoot, const OverrideChildPath& parentPath,
	                            const JsonValue& transformJson, std::string* outName)
	{
		std::string added;
		const bool  ok = EditPath(overrides, baseRoot, parentPath, [&added, &transformJson](JsonValue& target, const ItemKind kind, const JsonValue& baseNode)
			{
				if (kind == ItemKind::Added && HasOwnReference(target)) return false;
				// 基準と同じ名前だと「追加」ではなく「patch」になるので、兄弟と重ならない名前にする
				added = MakeFreeName(TakenChildNames(target, kind, baseNode), DEFAULT_CHILD_NAME);

				JsonValue components = JsonValue::MakeObject();
				components.Set("Transform", transformJson.IsObject() ? transformJson : JsonValue::MakeObject());
				JsonValue child = JsonValue::MakeObject();
				child.Set(KEY_NAME, JsonValue(added));
				child.Set(KEY_COMPONENTS, std::move(components));

				std::vector<JsonValue> items = ChildrenOf(target);
				items.push_back(std::move(child));
				SetChildren(target, items);
				return true;
			});
		if (ok && outName != nullptr) *outName = added;
		return ok;
	}


	bool OverrideEdit::DeleteChild(JsonValue& overrides, const JsonValue& baseRoot, const OverrideChildPath& path)
	{
		if (path.empty()) return false;
		const std::string       name = path.back();
		const OverrideChildPath parentPath(path.begin(), path.end() - 1);
		return EditPath(overrides, baseRoot, parentPath, [&name](JsonValue& target, const ItemKind kind, const JsonValue& baseNode)
			{
				std::vector<JsonValue> items = ChildrenOf(target);
				if (kind == ItemKind::Added) {
					// 足した子の子(実体の列)から外す。足した参照の子の子孫は消せない(反映されない)
					if (HasOwnReference(target)) return false;
					const size_t found = FindEntry(items, name);
					if (found == SIZE_MAX) return false;
					items.erase(items.begin() + static_cast<std::ptrdiff_t>(found));
					SetChildren(target, items);
					return true;
				}

				if (ContainsName(target, KEY_REMOVED_CHILDREN, name)) return false;
				if (FindBaseChild(baseNode, name) != nullptr) {
					// 基準にある子: removedChildren に足し、その名前の patch の項目を消す(残しても無視される)
					JsonValue removed = target[KEY_REMOVED_CHILDREN].IsArray() ? target[KEY_REMOVED_CHILDREN] : JsonValue::MakeArray();
					removed.PushBack(JsonValue(name));
					target.Set(KEY_REMOVED_CHILDREN, std::move(removed));
					items.erase(std::remove_if(items.begin(), items.end(), [&name](const JsonValue& item)
						{
							return ItemName(item) == name;
						}), items.end());
					SetChildren(target, items);
					return true;
				}

				// override で足した子: 項目を消すだけ(解決後の名前で探す)
				const size_t found = FindAddedItem(items, target, baseNode, name);
				if (found == SIZE_MAX) return false;
				items.erase(items.begin() + static_cast<std::ptrdiff_t>(found));
				SetChildren(target, items);
				return true;
			});
	}


	bool OverrideEdit::RestoreChild(JsonValue& overrides, const JsonValue& baseRoot, const OverrideChildPath& parentPath,
	                                const std::string& name)
	{
		return EditPath(overrides, baseRoot, parentPath, [&name](JsonValue& target, const ItemKind kind, const JsonValue&)
			{
				if (kind != ItemKind::Patch || !ContainsName(target, KEY_REMOVED_CHILDREN, name)) return false;
				// 文字列でない要素(読めないもの)は並びのまま残す
				JsonValue removed = JsonValue::MakeArray();
				for (const JsonValue& entry : target[KEY_REMOVED_CHILDREN].GetArray()) {
					if (entry.IsString() && entry.AsString() == name) continue;
					removed.PushBack(entry);
				}
				if (removed.Size() == 0) {
					EraseKey(target, KEY_REMOVED_CHILDREN);
				} else {
					target.Set(KEY_REMOVED_CHILDREN, std::move(removed));
				}
				return true;
			});
	}
}
