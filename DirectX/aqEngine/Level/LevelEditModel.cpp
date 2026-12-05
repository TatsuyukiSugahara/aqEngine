#include "aq.h"
#ifdef AQ_DEBUG_IMGUI
#include "Level/LevelEditModel.h"
#include "Level/LevelManager.h"
#include "Level/LevelRegistry.h"
#include "Level/LevelSerializer.h"
#include "ECS/EntityContext.h"
#include "ECS/PrefabEditNodeOps.h"
#include "ECS/PrefabSerializer.h"
#include "ECS/ComponentRegistry.h"
#include <algorithm>
#include <unordered_map>


namespace aq
{
	namespace level
	{
		/**
		 * プレビューのノードとエンティティの対応表（エディタ E11 5.）
		 *
		 * nodeToEditId はプレビューを作るときに作り、ほかの 2 つは LevelManager の生成の観測（Flush の中）で埋める。
		 * nodeToEditId のキーは登録した LevelData の中のノードを指すので、登録の間だけ有効（キーとして比べるだけで、たどらない）
		 */
		struct PreviewEntityTable
		{
			std::unordered_map<const ecs::PrefabNodeData*, uint32_t>     nodeToEditId;
			std::unordered_map<uint32_t, std::vector<ecs::EntityHandle>> entitiesOfEditId;   // 先頭がそのノードの根（生成は前順）
			std::unordered_map<uint64_t, uint32_t>                      editIdOfEntity;     // キーは EntityKey

			/**
			 * 参照ノードの部分木の各ノードの「参照ノードの editId + 子の名前の道筋」(ChildPathKey)と、その道筋のエンティティ。
			 * 道筋はプレビューを作るときに控え、エンティティは生成の観測で埋める(引くときにデータをたどらない)。
			 * 同名の兄弟は先頭(先に生成された方)だけを登録する(道筋が先頭の一致を指すのと同じ。エディタ E12b)
			 */
			std::unordered_map<const ecs::PrefabNodeData*, std::string> childPathOfNode;
			std::unordered_map<std::string, ecs::EntityHandle>          entityOfChildPath;

			void Clear()
			{
				nodeToEditId.clear();
				entitiesOfEditId.clear();
				editIdOfEntity.clear();
				childPathOfNode.clear();
				entityOfChildPath.clear();
			}
		};


		namespace
		{
			/**
			 * プレビューの in-memory 登録キーの通し番号
			 *
			 * LevelRegistry は全体で 1 つなので、モデルが複数あってもキーが重ならないようにモデルの外に置く
			 * （Register は既存キーがあると古いデータを返してしまう）。
			 */
			uint32_t previewCounter = 0;


			/** path のディレクトリ（区切りは '/' に正規化済みのこと。LevelSerializer::Load の基準と同じ） */
			std::string DirOf(const std::string& path)
			{
				const size_t pos = path.find_last_of('/');
				return (pos == std::string::npos) ? std::string() : path.substr(0, pos);
			}


			util::JsonValue EntitiesToJson(const std::vector<std::unique_ptr<ecs::PrefabEditNode>>& entities)
			{
				util::JsonValue out = util::JsonValue::MakeArray();
				for (const auto& entity : entities) {
					out.PushBack(ecs::PrefabNodeToJson(*entity));
				}
				return out;
			}


			void EntitiesFromJson(const util::JsonValue& level, std::vector<std::unique_ptr<ecs::PrefabEditNode>>& out)
			{
				// entity ノードは PrefabNodeFromJson が "prefab" を prefabRef として復元する（参照ノードもそのまま往復）。
				if (!level.Contains("entities") || !level["entities"].IsArray()) { return; }
				for (const util::JsonValue& node : level["entities"].GetArray()) {
					out.push_back(ecs::PrefabNodeFromJson(node));
				}
			}


			util::JsonValue SubLevelsToJson(const std::vector<SubLevelEdit>& subLevels)
			{
				util::JsonValue subs = util::JsonValue::MakeArray();
				for (const SubLevelEdit& sub : subLevels) {
					util::JsonValue obj = util::JsonValue::MakeObject();
					if (sub.isInline) {
						// インライン定義: level を { name, entities, subLevels } オブジェクトとして埋め込む。
						// 入れ子の subLevels はランタイム（LevelSerializer）が再帰で読むので、捨てずに書き戻す。
						util::JsonValue lvl = util::JsonValue::MakeObject();
						lvl.Set("name", util::JsonValue(sub.name));
						lvl.Set("entities", EntitiesToJson(sub.entities));
						if (!sub.subLevels.empty()) {
							lvl.Set("subLevels", SubLevelsToJson(sub.subLevels));
						}
						obj.Set("level", std::move(lvl));
					} else {
						// 外部ファイル参照: level を文字列パスにする。
						obj.Set("level", util::JsonValue(sub.path));
					}
					obj.Set("loadOnStart", util::JsonValue(sub.loadOnStart));
					subs.PushBack(std::move(obj));
				}
				return subs;
			}


			void SubLevelsFromJson(const util::JsonValue& level, std::vector<SubLevelEdit>& out)
			{
				if (!level.Contains("subLevels") || !level["subLevels"].IsArray()) { return; }
				for (const util::JsonValue& sub : level["subLevels"].GetArray()) {
					if (!sub.IsObject() || !sub.Contains("level")) { continue; }
					SubLevelEdit edit;
					edit.loadOnStart = sub.Contains("loadOnStart") ? sub["loadOnStart"].AsBool(true) : true;

					const util::JsonValue& lv = sub["level"];
					if (lv.IsObject()) {
						// インライン定義: name + entities + 入れ子の subLevels を復元する。
						edit.isInline = true;
						edit.name     = lv.Contains("name") ? lv["name"].AsString() : std::string("SubLevel");
						EntitiesFromJson(lv, edit.entities);
						SubLevelsFromJson(lv, edit.subLevels);
					} else if (lv.IsString()) {
						// 外部ファイル参照。
						edit.isInline = false;
						edit.path     = lv.AsString();
					} else {
						continue;
					}
					out.push_back(std::move(edit));
				}
			}


			ecs::PrefabEditNode* FindNodeIn(std::vector<std::unique_ptr<ecs::PrefabEditNode>>& nodes, const uint32_t id)
			{
				for (auto& node : nodes) {
					if (node->editId == id) { return node.get(); }
					if (ecs::PrefabEditNode* found = FindNodeIn(node->children, id)) { return found; }
				}
				return nullptr;
			}


			ecs::PrefabEditNode* FindNodeInSubLevels(std::vector<SubLevelEdit>& subLevels, const uint32_t id)
			{
				for (SubLevelEdit& sub : subLevels) {
					if (!sub.isInline) { continue; }   // 外部ファイル参照は entity ツリーを持たない
					if (ecs::PrefabEditNode* found = FindNodeIn(sub.entities, id)) { return found; }
					if (ecs::PrefabEditNode* found = FindNodeInSubLevels(sub.subLevels, id)) { return found; }
				}
				return nullptr;
			}

			using NodeList = std::vector<std::unique_ptr<ecs::PrefabEditNode>>;


			/** ノードの置き場所（親の列と添字） */
			struct NodeLocation
			{
				NodeList*  list = nullptr;
				size_t     index = 0;
				NodeParent parent;
			};


			/** list 以下（子孫を含む）から id を探す。owner は list を持つノード（ルート列なら nullptr） */
			bool LocateInList(NodeList& list, const uint32_t id, const ecs::PrefabEditNode* owner, const int subLevelIndex, NodeLocation& out)
			{
				for (size_t i = 0; i < list.size(); ++i) {
					ecs::PrefabEditNode* node = list[i].get();
					if (node->editId == id) {
						out.list  = &list;
						out.index = i;
						if (owner) {
							out.parent = NodeParent{ owner->editId, -1 };
						} else {
							out.parent = NodeParent{ 0, subLevelIndex };
						}
						return true;
					}
					if (LocateInList(node->children, id, node, subLevelIndex, out)) { return true; }
				}
				return false;
			}


			/** トップレベルと 1 段目のインライン subLevel のルート列から id を探す（UI と同じく 2 段目以降は見ない） */
			bool Locate(NodeList& entities, std::vector<SubLevelEdit>& subLevels, const uint32_t id, NodeLocation& out)
			{
				if (id == 0) { return false; }
				if (LocateInList(entities, id, nullptr, -1, out)) { return true; }
				for (size_t s = 0; s < subLevels.size(); ++s) {
					if (!subLevels[s].isInline) { continue; }
					if (LocateInList(subLevels[s].entities, id, nullptr, static_cast<int>(s), out)) { return true; }
				}
				return false;
			}


			/** parent が指す、挿入先の列。参照ノードの下・ファイル参照の subLevel・存在しない親は nullptr。outOwner は親ノード（ルート列なら nullptr） */
			NodeList* ResolveTargetList(NodeList& entities, std::vector<SubLevelEdit>& subLevels, const NodeParent& parent, ecs::PrefabEditNode** outOwner)
			{
				if (outOwner) { *outOwner = nullptr; }

				if (parent.nodeId != 0) {
					NodeLocation loc;
					if (!Locate(entities, subLevels, parent.nodeId, loc)) { return nullptr; }
					ecs::PrefabEditNode* owner = (*loc.list)[loc.index].get();
					if (!owner->prefabRef.empty()) { return nullptr; }   // 参照ノードの下には置かない
					if (outOwner) { *outOwner = owner; }
					return &owner->children;
				}

				if (parent.subLevelIndex < 0) { return &entities; }
				if (static_cast<size_t>(parent.subLevelIndex) >= subLevels.size()) { return nullptr; }
				SubLevelEdit& sub = subLevels[static_cast<size_t>(parent.subLevelIndex)];
				if (!sub.isInline) { return nullptr; }   // ファイル参照の subLevel はノードを持たない
				return &sub.entities;
			}


			/** root 自身か、その子孫に target があれば true */
			bool IsSelfOrDescendant(const ecs::PrefabEditNode* root, const ecs::PrefabEditNode* target)
			{
				if (root == target) { return true; }
				for (const auto& child : root->children) {
					if (IsSelfOrDescendant(child.get(), target)) { return true; }
				}
				return false;
			}


			/** PrefabSerializer の JoinPath と同じ規則で、絶対パスなら true */
			bool IsAbsolutePath(std::string path)
			{
				for (char& c : path) { if (c == '\\') { c = '/'; } }
				return (!path.empty() && path[0] == '/') || (path.size() >= 2 && path[1] == ':');
			}


			/**
			 * 参照の文字列が、基準のフォルダに依る相対参照か
			 *
			 * GUID の参照は基準のフォルダに依らない（JoinReferencePath がマニフェストのパスにする）ので相対参照に数えない
			 * （設計書/エディタ/E13_アセットGUID.md 4.）。
			 */
			bool IsRelativeReference(const std::string& ref)
			{
				if (res::IsAssetGuidReference(ref)) { return false; }
				return !IsAbsolutePath(ref);
			}


			bool NodesHaveRelativeReference(const NodeList& nodes)
			{
				for (const auto& node : nodes) {
					if (!node->prefabRef.empty() && IsRelativeReference(node->prefabRef)) { return true; }
					if (NodesHaveRelativeReference(node->children)) { return true; }
				}
				return false;
			}


			bool SubLevelsHaveRelativeReference(const std::vector<SubLevelEdit>& subLevels)
			{
				for (const SubLevelEdit& sub : subLevels) {
					if (sub.isInline) {
						if (NodesHaveRelativeReference(sub.entities)) { return true; }
						if (SubLevelsHaveRelativeReference(sub.subLevels)) { return true; }
					} else if (IsRelativeReference(sub.path)) {
						return true;
					}
				}
				return false;
			}


			/**
			 * PrefabSerializer の JoinPath と同じ規則で、dir 基準の rel を結合・正規化する（絶対パスなら rel のまま）。
			 * GUID なら基準のフォルダを使わずマニフェストのパスを返す（GUID は絶対の参照。設計書/エディタ/E13_アセットGUID.md 2.）
			 */
			std::string JoinReferencePath(const std::string& dir, const std::string& rel)
			{
				if (res::IsAssetGuidReference(rel)) {
					std::string resolved = res::ResolveAssetReference(rel);
					for (char& c : resolved) { if (c == '\\') { c = '/'; } }
					return resolved;
				}

				std::string relative = rel;
				for (char& c : relative) { if (c == '\\') { c = '/'; } }
				if (IsAbsolutePath(relative) || dir.empty()) { return relative; }

				std::string joined = dir + "/" + relative;
				for (char& c : joined) { if (c == '\\') { c = '/'; } }
				return joined;
			}


			/** 参照ノードの JSON を PrefabSerializer で解決し、根の components を outComponents へ返す */
			bool ResolveComponentsOf(const util::JsonValue& nodeJson, const std::string& baseDir, util::JsonValue& outComponents)
			{
				const ecs::Prefab prefab = ecs::PrefabSerializer::FromJson(nodeJson, baseDir.c_str());
				if (!prefab.IsValid()) { return false; }
				outComponents = prefab.Data()->root.components;
				return true;
			}


			/** 参照ノードの JSON のうち、overrides を読み込んだときの生 JSON（overridesRaw）に差し替えたもの */
			util::JsonValue MakeRawReferenceJson(const ecs::PrefabEditNode& node)
			{
				util::JsonValue json = util::JsonValue::MakeObject();
				json.Set("name", util::JsonValue(node.name));
				json.Set("prefab", util::JsonValue(node.prefabRef));
				if (node.overridesRaw.IsObject() && !node.overridesRaw.GetObject().empty()) {
					json.Set("overrides", node.overridesRaw);
				}
				return json;
			}


			/** 解決済みのノードを { name, components, children } の canonical な JSON にする（子も再帰で） */
			util::JsonValue NodeDataToJson(const ecs::PrefabNodeData& data)
			{
				util::JsonValue json = util::JsonValue::MakeObject();
				json.Set("name", util::JsonValue(data.name));
				json.Set("components", data.components.IsObject() ? data.components : util::JsonValue::MakeObject());
				util::JsonValue children = util::JsonValue::MakeArray();
				for (const ecs::PrefabNodeData& child : data.children) {
					children.PushBack(NodeDataToJson(child));
				}
				json.Set("children", std::move(children));
				return json;
			}


			ecs::PrefabEditComponent* FindEditComponent(ecs::PrefabEditNode& node, const ecs::TypeInfo& type)
			{
				for (ecs::PrefabEditComponent& component : node.components) {
					if (component.data.Type() == type) { return &component; }
				}
				return nullptr;
			}


			void SetError(std::string* error, const std::string& message)
			{
				if (error) { *error = message; }
			}


			/** 対応表の editIdOfEntity のキー（id と世代をまとめる） */
			uint64_t EntityKey(const ecs::EntityHandle& handle)
			{
				return (static_cast<uint64_t>(handle.id) << 32) | static_cast<uint64_t>(handle.generation);
			}


			/** 対応表を作るときの、並びの食い違いのログを 1 回だけにする印 */
			struct PreviewMapContext
			{
				PreviewEntityTable& table;
				bool                mismatchLogged = false;
			};


			void LogPreviewMismatch(PreviewMapContext& context, const char* where, const size_t editCount, const size_t dataCount)
			{
				if (context.mismatchLogged) { return; }
				context.mismatchLogged = true;
				EnginePrintf("[LevelEditModel] preview entity table: %s count mismatch (model %zu / data %zu). skipped below\n",
					where, editCount, dataCount);
			}


			/** 対応表の entityOfChildPath のキー(参照ノードの editId と、子の名前の道筋。名前に使われない区切り文字でつなぐ) */
			std::string ChildPathKey(const uint32_t editId, const std::vector<std::string>& childPath)
			{
				std::string key = std::to_string(editId);
				for (const std::string& name : childPath) {
					key += '\x1f';
					key += name;
				}
				return key;
			}


			/** 参照ノードを展開した部分木のすべてのノードを editId に結び、各ノードの子の道筋を控える */
			void MapPreviewSubtree(PreviewMapContext& context, const ecs::PrefabNodeData& data, const uint32_t editId,
			                       std::vector<std::string>& childPath)
			{
				context.table.nodeToEditId[&data] = editId;
				context.table.childPathOfNode[&data] = ChildPathKey(editId, childPath);
				for (const ecs::PrefabNodeData& child : data.children) {
					childPath.push_back(child.name);
					MapPreviewSubtree(context, child, editId, childPath);
					childPath.pop_back();
				}
			}


			/** 編集ノードの列と、そこから作った PrefabNodeData の列を並べて結ぶ。数が合わなければその列から下は結ばない */
			void MapPreviewNodes(PreviewMapContext& context, const NodeList& editNodes, const std::vector<ecs::PrefabNodeData>& dataNodes, const char* where)
			{
				if (editNodes.size() != dataNodes.size()) {
					LogPreviewMismatch(context, where, editNodes.size(), dataNodes.size());
					return;
				}
				for (size_t i = 0; i < editNodes.size(); ++i) {
					const ecs::PrefabEditNode&  edit = *editNodes[i];
					const ecs::PrefabNodeData& data = dataNodes[i];
					if (!edit.prefabRef.empty()) {
						// 参照ノードは 1 つが部分木に展開される（override で足した子も含む）。どれもこのノードとして扱う
						std::vector<std::string> childPath;
						MapPreviewSubtree(context, data, edit.editId, childPath);
					} else {
						context.table.nodeToEditId[&data] = edit.editId;
						MapPreviewNodes(context, edit.children, data.children, "children");
					}
				}
			}
		}


		LevelEditModel::LevelEditModel()
			: previewTable_(std::make_shared<PreviewEntityTable>())
		{
			NewLevel();
		}


		void LevelEditModel::NewLevel()
		{
			name_ = "Level";
			entities_.clear();
			subLevels_.clear();
			baseDir_.clear();
			leadingComments_.clear();

			// 最初の空エンティティを 1 つ用意する（Transform 必須）。
			auto entity  = std::make_unique<ecs::PrefabEditNode>();
			entity->name = "Entity";
			ecs::PrefabNodeEnsureTransform(*entity);
			AssignId(*entity);
			entities_.push_back(std::move(entity));
		}


		bool LevelEditModel::LoadFile(const std::string& path)
		{
			const util::JsonValue root = util::JsonParser::ParseFile(path.c_str());
			if (root.IsNull()) { return false; }
			if (!FromJson(root)) { return false; }

			baseDir_ = DirOf(LevelRegistry::Normalize(path));
			// 先頭のコメントを控え、保存で書き戻す（ルートの値の中のコメントはパーサーが残さないので保持しない）
			leadingComments_ = util::JsonParser::ReadLeadingComments(path.c_str());
			return true;
		}


		bool LevelEditModel::SaveFile(const std::string& path)
		{
			// 書き込み中に落ちても元のファイルが壊れないよう、一時ファイルに書いてから置き換える（Prefab への適用と同じ関数）
			if (!util::JsonSerializer::WriteFileAtomic(path.c_str(), ToJson(), leadingComments_)) {
				return false;
			}

			baseDir_ = DirOf(LevelRegistry::Normalize(path));
			return true;
		}


		util::JsonValue LevelEditModel::ToJson() const
		{
			util::JsonValue root = util::JsonValue::MakeObject();
			root.Set("name", util::JsonValue(name_));
			root.Set("entities", EntitiesToJson(entities_));
			if (!subLevels_.empty()) {
				root.Set("subLevels", SubLevelsToJson(subLevels_));
			}
			return root;
		}


		bool LevelEditModel::FromJson(const util::JsonValue& root)
		{
			if (!root.IsObject()) { return false; }

			// 一時へ読み込んでから入れ替える（途中で失敗してもモデルを変えないため）。
			std::vector<std::unique_ptr<ecs::PrefabEditNode>> entities;
			std::vector<SubLevelEdit>                         subLevels;
			EntitiesFromJson(root, entities);
			SubLevelsFromJson(root, subLevels);

			name_      = root.Contains("name") ? root["name"].AsString() : std::string("Level");
			entities_  = std::move(entities);
			subLevels_ = std::move(subLevels);

			// ノード ID を振る（読み込みのたび。保存しないので JSON 側には無い）。
			for (auto& entity : entities_) { AssignId(*entity); }
			AssignIdsInSubLevels(subLevels_);
			return true;
		}


		ecs::PrefabEditNode* LevelEditModel::FindNode(const uint32_t id)
		{
			if (id == 0) { return nullptr; }
			if (ecs::PrefabEditNode* found = FindNodeIn(entities_, id)) { return found; }
			return FindNodeInSubLevels(subLevels_, id);
		}


		const ecs::PrefabEditNode* LevelEditModel::FindNode(const uint32_t id) const
		{
			return const_cast<LevelEditModel*>(this)->FindNode(id);
		}


		bool LevelEditModel::FindParent(const uint32_t id, NodeParent& outParent, size_t& outIndex) const
		{
			LevelEditModel* self = const_cast<LevelEditModel*>(this);
			NodeLocation    loc;
			if (!Locate(self->entities_, self->subLevels_, id, loc)) { return false; }
			outParent = loc.parent;
			outIndex  = loc.index;
			return true;
		}


		uint32_t LevelEditModel::InsertNode(const NodeParent& parent, const size_t index, std::unique_ptr<ecs::PrefabEditNode> node)
		{
			if (!node) { return 0; }

			NodeList* list = ResolveTargetList(entities_, subLevels_, parent, nullptr);
			if (!list) { return 0; }

			ecs::PrefabEditNode* raw = node.get();
			AssignId(*raw);   // 採番済みの ID は変えず、未採番のノードだけに振る
			const size_t pos = (index < list->size()) ? index : list->size();
			list->insert(list->begin() + static_cast<std::ptrdiff_t>(pos), std::move(node));
			return raw->editId;
		}


		std::unique_ptr<ecs::PrefabEditNode> LevelEditModel::DetachNode(const uint32_t id, NodeParent* outParent, size_t* outIndex)
		{
			NodeLocation loc;
			if (!Locate(entities_, subLevels_, id, loc)) { return nullptr; }

			if (outParent) { *outParent = loc.parent; }
			if (outIndex)  { *outIndex  = loc.index; }

			std::unique_ptr<ecs::PrefabEditNode> node = std::move((*loc.list)[loc.index]);
			loc.list->erase(loc.list->begin() + static_cast<std::ptrdiff_t>(loc.index));
			return node;
		}


		bool LevelEditModel::MoveNode(const uint32_t id, const NodeParent& newParent, const size_t index)
		{
			NodeLocation src;
			if (!Locate(entities_, subLevels_, id, src)) { return false; }
			const ecs::PrefabEditNode* moving = (*src.list)[src.index].get();

			// 取り外す前に、行き先が有効かをすべて確かめる（失敗してもモデルを変えないため）。
			ecs::PrefabEditNode* owner = nullptr;
			NodeList*            dest  = ResolveTargetList(entities_, subLevels_, newParent, &owner);
			if (!dest) { return false; }
			if (owner && IsSelfOrDescendant(moving, owner)) { return false; }   // 自分と子孫の下へは移さない

			// 取り外してから挿入する。行き先の列は親ノードの持ち物か最上位の列なので、取り外しで無効にならない。
			std::unique_ptr<ecs::PrefabEditNode> node = std::move((*src.list)[src.index]);
			src.list->erase(src.list->begin() + static_cast<std::ptrdiff_t>(src.index));

			const size_t pos = (index < dest->size()) ? index : dest->size();   // 同じ列の中なら取り外した後の添字
			dest->insert(dest->begin() + static_cast<std::ptrdiff_t>(pos), std::move(node));
			return true;
		}


		bool LevelEditModel::SetNodeName(const uint32_t id, const std::string& name)
		{
			ecs::PrefabEditNode* node = FindNode(id);
			if (!node) { return false; }
			node->name = name;
			return true;
		}


		bool LevelEditModel::HasRelativeReferences() const
		{
			return NodesHaveRelativeReference(entities_) || SubLevelsHaveRelativeReference(subLevels_);
		}


		bool LevelEditModel::ResolveReferenceComponents(const uint32_t id, util::JsonValue& outComponents, std::string* error) const
		{
			const ecs::PrefabEditNode* node = FindNode(id);
			if (!node || node->prefabRef.empty()) {
				SetError(error, "参照ノードではない");
				return false;
			}

			// 解決の結果が空でも失敗とは限らない（途中の失敗は ResolveNode がログだけで空を返す）ので、直接の参照先だけを先に確かめる
			const std::string refPath = JoinReferencePath(baseDir_, node->prefabRef);
			if (util::JsonParser::ParseFile(refPath.c_str()).IsNull()) {
				SetError(error, "参照先を読めない: " + refPath);
				return false;
			}

			util::JsonValue resolved;
			if (!ResolveComponentsOf(ecs::PrefabNodeToJson(*node), baseDir_, resolved)) {
				SetError(error, "参照先を解決できない: " + refPath);
				return false;
			}
			outComponents = std::move(resolved);
			return true;
		}


		bool LevelEditModel::SetComponentField(const uint32_t id, const std::string& typeName, const std::string& key, const util::JsonValue& value)
		{
			ecs::ComponentRegistry& registry = ecs::ComponentRegistry::Get();
			const ecs::TypeInfo     type     = registry.TypeOf(typeName);
			if (type == ecs::TypeInfo()) { return false; }
			const ecs::ComponentMeta* meta = registry.Find(type.GetHash());
			if (!meta || !meta->serializePtr || !meta->deserializePtr) { return false; }

			ecs::PrefabEditNode* node = FindNode(id);
			if (!node) { return false; }

			util::JsonValue patch = util::JsonValue::MakeObject();
			patch.Set(key, value);

			ecs::PrefabEditComponent* existing = FindEditComponent(*node, type);

			// 実体ノード: 持っているコンポーネントのキーだけを変える
			if (node->prefabRef.empty()) {
				if (!existing) { return false; }
				meta->deserializePtr(existing->data.Get(), patch);
				return true;
			}

			// 参照ノード: 参照先から除かれた型は、解決後の値が無い
			if (std::find(node->removedComponents.begin(), node->removedComponents.end(), typeName) != node->removedComponents.end()) {
				return false;
			}

			// 付け替え済み、または新しく足した（loadedJson が空 = 全フィールドを書く）コンポーネントはそのまま変える
			if (existing && (existing->rebased || existing->loadedJson.IsNull())) {
				meta->deserializePtr(existing->data.Get(), patch);
				return true;
			}

			// 付け替え: R_cur（今の編集内容で解決した値）と R_raw（読み込んだ override だけで解決した値）を作る
			util::JsonValue current;
			if (!ResolveReferenceComponents(id, current, nullptr)) { return false; }
			if (!current.IsObject() || !current.Contains(typeName)) { return false; }

			util::JsonValue raw;
			if (!ResolveComponentsOf(MakeRawReferenceJson(*node), baseDir_, raw)) { return false; }
			if (!raw.IsObject() || !raw.Contains(typeName)) { return false; }

			// 失敗してもモデルを変えないよう、作り終えてから差し替える
			ecs::PrefabEditComponent rebased{ ecs::AlignedStorage(type) };
			{
				ecs::AlignedStorage base(type);
				meta->deserializePtr(base.Get(), raw[typeName]);
				meta->serializePtr(base.Get(), rebased.loadedJson);
			}
			meta->deserializePtr(rebased.data.Get(), current[typeName]);
			meta->deserializePtr(rebased.data.Get(), patch);
			rebased.source  = existing ? existing->source : ecs::PrefabOverrideSource::Components;
			rebased.rebased = true;

			if (existing) {
				*existing = std::move(rebased);
			} else {
				node->components.push_back(std::move(rebased));
			}
			return true;
		}


		bool LevelEditModel::GetComponentField(const uint32_t id, const std::string& typeName, const std::string& key, util::JsonValue& outValue) const
		{
			// 判定は SetComponentField と同じ順にする（取り消しの変更前を、実際に書き換える値から取るため）
			ecs::ComponentRegistry& registry = ecs::ComponentRegistry::Get();
			const ecs::TypeInfo     type     = registry.TypeOf(typeName);
			if (type == ecs::TypeInfo()) { return false; }
			const ecs::ComponentMeta* meta = registry.Find(type.GetHash());
			if (!meta || !meta->serializePtr || !meta->deserializePtr) { return false; }

			const ecs::PrefabEditNode* node = FindNode(id);
			if (!node) { return false; }

			const ecs::PrefabEditComponent* existing = nullptr;
			for (const ecs::PrefabEditComponent& component : node->components) {
				if (component.data.Type() == type) {
					existing = &component;
					break;
				}
			}

			util::JsonValue serialized;
			if (node->prefabRef.empty()) {
				// 実体ノード: 持っているコンポーネントの今の値
				if (!existing) { return false; }
				meta->serializePtr(existing->data.Get(), serialized);
			} else {
				// 参照ノード: 参照先から除かれた型は、解決後の値が無い
				if (std::find(node->removedComponents.begin(), node->removedComponents.end(), typeName) != node->removedComponents.end()) {
					return false;
				}

				if (existing && (existing->rebased || existing->loadedJson.IsNull())) {
					// 付け替え済み、または新しく足したものは、持っている値がそのまま書き換えの対象
					meta->serializePtr(existing->data.Get(), serialized);
				} else {
					// まだ付け替えていなければ、SetComponentField が付け替えで作る値（既定値 ← 今の編集内容で解決した値）を作る。
					// モデルには入れない
					util::JsonValue current;
					if (!ResolveReferenceComponents(id, current, nullptr)) { return false; }
					if (!current.IsObject() || !current.Contains(typeName)) { return false; }

					ecs::AlignedStorage resolved(type);
					meta->deserializePtr(resolved.Get(), current[typeName]);
					meta->serializePtr(resolved.Get(), serialized);
				}
			}

			if (!serialized.IsObject() || !serialized.Contains(key)) { return false; }
			outValue = serialized[key];
			return true;
		}


		bool LevelEditModel::AddComponent(const uint32_t id, const std::string& typeName, const util::JsonValue* json, const size_t index)
		{
			ecs::ComponentRegistry& registry = ecs::ComponentRegistry::Get();
			const ecs::TypeInfo     type     = registry.TypeOf(typeName);
			if (type == ecs::TypeInfo()) { return false; }
			const ecs::ComponentMeta* meta = registry.Find(type.GetHash());
			if (!meta) { return false; }

			ecs::PrefabEditNode* node = FindNode(id);
			if (!node || !node->prefabRef.empty()) { return false; }
			if (FindEditComponent(*node, type)) { return false; }

			ecs::PrefabEditComponent component{ ecs::AlignedStorage(type) };
			if (json && meta->deserializePtr) {
				meta->deserializePtr(component.data.Get(), *json);
			}
			// 取り消しで元の並びに戻せるよう、位置を指定できる（範囲外は末尾）
			const size_t pos = (index < node->components.size()) ? index : node->components.size();
			node->components.insert(node->components.begin() + static_cast<std::ptrdiff_t>(pos), std::move(component));
			return true;
		}


		bool LevelEditModel::RemoveComponent(const uint32_t id, const std::string& typeName, util::JsonValue* outJson, size_t* outIndex,
		                                     const bool ignoreAddable)
		{
			ecs::ComponentRegistry& registry = ecs::ComponentRegistry::Get();
			const ecs::TypeInfo     type     = registry.TypeOf(typeName);
			if (type == ecs::TypeInfo()) { return false; }
			const ecs::ComponentMeta* meta = registry.Find(type.GetHash());
			if (!meta) { return false; }
			// Transform などは消さない。ただし足したものの取り消し（ignoreAddable）は足す操作の逆なので通す
			if (!meta->addable && !ignoreAddable) { return false; }

			ecs::PrefabEditNode* node = FindNode(id);
			if (!node || !node->prefabRef.empty()) { return false; }

			for (size_t i = 0; i < node->components.size(); ++i) {
				if (!(node->components[i].data.Type() == type)) { continue; }
				if (outJson) {
					*outJson = util::JsonValue();
					if (meta->serializePtr) { meta->serializePtr(node->components[i].data.Get(), *outJson); }
				}
				if (outIndex) { *outIndex = i; }
				node->components.erase(node->components.begin() + static_cast<std::ptrdiff_t>(i));
				return true;
			}
			return false;
		}


		bool LevelEditModel::GetReferenceOverrides(const uint32_t id, util::JsonValue& out) const
		{
			const ecs::PrefabEditNode* node = FindNode(id);
			if (!node || node->prefabRef.empty()) { return false; }

			// 保存されるものと同じ JSON を返す（読めない型・子の override も overridesRaw から写される）
			const util::JsonValue json = ecs::PrefabNodeToJson(*node);
			out = json["overrides"].IsObject() ? json["overrides"] : util::JsonValue::MakeObject();
			return true;
		}


		bool LevelEditModel::SetReferenceOverrides(const uint32_t id, const util::JsonValue& overrides)
		{
			ecs::PrefabEditNode* node = FindNode(id);
			if (!node || node->prefabRef.empty()) { return false; }
			if (!overrides.IsObject()) { return false; }

			// 読み込みと同じ経路で読み直す（往復で値が変わらないことは T6 で確かめている性質）
			util::JsonValue json = util::JsonValue::MakeObject();
			json.Set("name", util::JsonValue(node->name));
			json.Set("prefab", util::JsonValue(node->prefabRef));
			if (!overrides.GetObject().empty()) {
				json.Set("overrides", overrides);
			}
			std::unique_ptr<ecs::PrefabEditNode> reread = ecs::PrefabNodeFromJson(json);

			// override の状態だけを入れ替える。PrefabNodeFromJson は overrides.name で名前を変えるが、
			// 名前はノードの持ち物なので使わない（editId・name・prefabRef はそのまま）
			node->overridesRaw      = std::move(reread->overridesRaw);
			node->components        = std::move(reread->components);
			node->removedComponents = std::move(reread->removedComponents);
			return true;
		}


		bool LevelEditModel::ResolveReferenceBase(const uint32_t id, util::JsonValue& outNode, std::string* error) const
		{
			const ecs::PrefabEditNode* node = FindNode(id);
			if (!node || node->prefabRef.empty()) {
				SetError(error, "参照ノードではない");
				return false;
			}

			// ResolveReferenceComponents と同じく、直接の参照先だけを先に確かめる（途中の失敗は空の結果になるため）
			const std::string refPath = JoinReferencePath(baseDir_, node->prefabRef);
			if (util::JsonParser::ParseFile(refPath.c_str()).IsNull()) {
				SetError(error, "参照先を読めない: " + refPath);
				return false;
			}

			// この参照ノードの override は当てない（参照先の中の override は解決の中で当たる）
			util::JsonValue json = util::JsonValue::MakeObject();
			json.Set("name", util::JsonValue(node->name));
			json.Set("prefab", util::JsonValue(node->prefabRef));
			const ecs::Prefab prefab = ecs::PrefabSerializer::FromJson(json, baseDir_.c_str());
			if (!prefab.IsValid()) {
				SetError(error, "参照先を解決できない: " + refPath);
				return false;
			}
			outNode = NodeDataToJson(prefab.Data()->root);
			return true;
		}


		bool LevelEditModel::ResolveReferenceTree(const uint32_t id, util::JsonValue& outNode, std::string* error) const
		{
			const ecs::PrefabEditNode* node = FindNode(id);
			if (!node || node->prefabRef.empty()) {
				SetError(error, "参照ノードではない");
				return false;
			}

			// ResolveReferenceComponents と同じく、直接の参照先だけを先に確かめる（途中の失敗は空の結果になるため）
			const std::string refPath = JoinReferencePath(baseDir_, node->prefabRef);
			if (util::JsonParser::ParseFile(refPath.c_str()).IsNull()) {
				SetError(error, "参照先を読めない: " + refPath);
				return false;
			}

			const ecs::Prefab prefab = ecs::PrefabSerializer::FromJson(ecs::PrefabNodeToJson(*node), baseDir_.c_str());
			if (!prefab.IsValid()) {
				SetError(error, "参照先を解決できない: " + refPath);
				return false;
			}
			outNode = NodeDataToJson(prefab.Data()->root);
			return true;
		}


		void LevelEditModel::AssignId(ecs::PrefabEditNode& node)
		{
			if (node.editId == 0) { node.editId = nextEditId_++; }
			for (auto& child : node.children) { AssignId(*child); }
		}


		void LevelEditModel::AssignIdsInSubLevels(std::vector<SubLevelEdit>& subLevels)
		{
			for (SubLevelEdit& sub : subLevels) {
				if (!sub.isInline) { continue; }   // 外部ファイル参照は entity ツリーを持たない
				for (auto& entity : sub.entities) { AssignId(*entity); }
				AssignIdsInSubLevels(sub.subLevels);
			}
		}


		void LevelEditModel::RequestPreview()
		{
			// 置き換えは完了待ちを伴うので、同じフレームに何回要求されても 1 回にまとめる（最後の編集内容で作る）。
			previewRequested_ = true;
		}


		void LevelEditModel::BeginPreviewEntityTable(const LevelData& data)
		{
			EndPreviewEntityTable();
			if (!previewTable_) { return; }

			// トップレベルは添字で、子は並びで結ぶ（LevelSerializer はこのモデルの ToJson の列をそのまま同じ順に作る）
			PreviewMapContext context{ *previewTable_ };
			MapPreviewNodes(context, entities_, data.entities, "entities");

			// インラインの subLevel は 1 段目まで（UI と同じ）。ファイル参照の subLevel は対象外
			if (subLevels_.size() != data.subLevels.size()) {
				LogPreviewMismatch(context, "subLevels", subLevels_.size(), data.subLevels.size());
			} else {
				for (size_t i = 0; i < subLevels_.size(); ++i) {
					const SubLevelEdit& sub = subLevels_[i];
					if (!sub.isInline) { continue; }
					const std::shared_ptr<const LevelData>& inlineData = data.subLevels[i].inlineData;
					if (!inlineData) {
						LogPreviewMismatch(context, "inline subLevel", 1, 0);
						continue;
					}
					MapPreviewNodes(context, sub.entities, inlineData->entities, "subLevel entities");
				}
			}

			// 生成を観測して埋める。インライン subLevel は親と別の LevelId で生成されるので、levelId ではなく
			// 生成元のノード（このプレビューの LevelData の中のノードか）で見分ける。
			// 観測の関数は this ではなく対応表を共有で持つ（モデルが先に破棄されても壊れた先を指さない）
			std::shared_ptr<PreviewEntityTable> table = previewTable_;
			LevelManager::Get().SetSpawnObserver(
				[table](LevelId, ecs::Entity entity, const ecs::PrefabNodeData& node)
				{
					const auto found = table->nodeToEditId.find(&node);
					if (found == table->nodeToEditId.end()) { return; }
					const ecs::EntityHandle handle = entity.GetHandle();
					table->entitiesOfEditId[found->second].push_back(handle);
					table->editIdOfEntity[EntityKey(handle)] = found->second;
					// 参照ノードの部分木なら、子の道筋からも引けるようにする(同名の兄弟は先に生成された方だけ)
					const auto path = table->childPathOfNode.find(&node);
					if (path != table->childPathOfNode.end()) {
						table->entityOfChildPath.emplace(path->second, handle);
					}
				});
			spawnObserverSet_ = true;
		}


		void LevelEditModel::EndPreviewEntityTable()
		{
			if (spawnObserverSet_) {
				LevelManager::Get().SetSpawnObserver(nullptr);
				spawnObserverSet_ = false;
			}
			if (previewTable_) { previewTable_->Clear(); }
		}


		const std::vector<ecs::EntityHandle>* LevelEditModel::FindPreviewEntities(const uint32_t editId) const
		{
			if (!previewTable_ || editId == 0) { return nullptr; }
			const auto found = previewTable_->entitiesOfEditId.find(editId);
			return (found != previewTable_->entitiesOfEditId.end()) ? &found->second : nullptr;
		}


		ecs::EntityHandle LevelEditModel::FindPreviewChildEntity(const uint32_t editId, const std::vector<std::string>& childPath) const
		{
			if (!previewTable_ || editId == 0) { return ecs::EntityHandle(); }
			const auto found = previewTable_->entityOfChildPath.find(ChildPathKey(editId, childPath));
			return (found != previewTable_->entityOfChildPath.end()) ? found->second : ecs::EntityHandle();
		}


		uint32_t LevelEditModel::FindEditIdOfEntity(const ecs::EntityHandle entity) const
		{
			if (!previewTable_ || !entity.IsValid()) { return 0; }
			const auto found = previewTable_->editIdOfEntity.find(EntityKey(entity));
			return (found != previewTable_->editIdOfEntity.end()) ? found->second : 0;
		}


		void LevelEditModel::ReleasePreview()
		{
			LevelManager&       levelManager = LevelManager::Get();
			ecs::EntityContext& ctx          = ecs::EntityContext::Get();

			// 0. 対応表を空にして生成の観測を外す。表のノードのポインタは登録を外すまでしか有効でなく、
			//    この後の Flush で生成される前回のプレビューのエンティティは、すぐに破棄されるので表に入れない。
			EndPreviewEntityTable();

			// 1. 次の Flush は予約済みの破棄（同じフレームの自動リロードが予約したものなど）も実行するので、
			//    その前に CPU と GPU の完了を待つ。直列構成でもレンダースレッドの完了だけでは GPU が前フレームの
			//    バッファを使っていることがある（LevelManager::ReloadAll と同じ理由）。
			aq::Engine::Get().WaitForRenderIdle();

			// 2. 予約済みのコマンドをすべて実行する。前回のプレビューの同期 Load の生成もここで実体化する
			//    （生成前にアンロードすると、まだ存在しないエンティティを拾えないため）。
			ctx.FlushPendingCommands();

			// 3. 前回のプレビューの Level をアンロードする（破棄は予約される。既にアンロード済みなら何もしない）。
			if (previewLevelId_.IsValid()) {
				levelManager.Unload(previewLevelId_);
			}

			// 4. 破棄を確定する。1 から描画を挟んでいないので、GPU の完了待ちは要らない。
			ctx.FlushPendingCommands();

			// 5. 前回の in-memory 登録を外す（プレビューの登録は常に 1 つだけにする）。
			if (!previewKey_.empty()) {
				LevelRegistry::Get().Unregister(previewKey_);
			}
			previewLevelId_ = LevelId();
			previewKey_.clear();
		}


		bool LevelEditModel::ClearPreview()
		{
			previewRequested_ = false;
			const bool hadPreview = previewLevelId_.IsValid() || !previewKey_.empty();
			ReleasePreview();
			return hadPreview;
		}


		void LevelEditModel::ProcessPreviewRequest()
		{
			if (!previewRequested_) { return; }
			previewRequested_ = false;

			ReleasePreview();

			LevelManager& levelManager = LevelManager::Get();

			// 6. 編集モデルから LevelData を作り、新しいキーで登録して Load する。
			//    相対パスは通常のファイルロードと同じく、開いたファイルのディレクトリから解決する。
			//    生成は次フレームの Flush で行われる。
			const util::JsonValue            root = ToJson();
			std::shared_ptr<const LevelData> data = LevelSerializer::FromJson(root, baseDir_.c_str());
			if (!data) { return; }

			const std::string key = "<level-editor-preview-" + std::to_string(previewCounter++) + ">";
			const std::shared_ptr<const LevelData> registered = LevelRegistry::Get().Register(key, data);

			// 7. ノードとエンティティの対応表を作り、生成の観測を始める（エディタ E11 5.）。生成は Load が予約し、次の Flush で行われる。
			//    表は Load が使うものと同じ（登録した）LevelData のノードを指す。
			if (registered) {
				BeginPreviewEntityTable(*registered);
			}

			// 8. 新しい LevelId とキーを記録する。
			previewLevelId_ = levelManager.Load(key);
			previewKey_     = key;
			if (!previewLevelId_.IsValid()) {
				EndPreviewEntityTable();
			}
		}
	}
}
#endif
