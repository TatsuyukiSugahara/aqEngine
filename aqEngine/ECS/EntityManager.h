#pragma once
#include "Chunk.h"
#include "EntityView.h"
#include <functional>
#include <utility>
#include <tuple>
#include <vector>
#include <memory>
#include <mutex>
#include <shared_mutex>


namespace aq
{
	namespace ecs
	{
		struct EntityCommand
		{
			std::function<void()> action;
		};


		class EntityManager
		{
		public:
			// 完全な TypeInfo 列から 1 Entity を生成して返す生成プリミティブの型。
			// Prefab ツリー生成で「ノード → Entity」を担う。registry には依存しない
			// （requiredWith 展開・名前解決は呼び出し側＝Prefab 層の責務）。
			using DeferredCreateFn = std::function<Entity(std::vector<TypeInfo>)>;

		private:
			std::vector<Chunk> chunkList_;

			// EntityID -> EntitySlot テーブル
			std::vector<EntitySlot> slots_;
			EntityID freeListHead_ = INVALID_ENTITY_ID;

			// 遅延コマンドバッファ（System 並列実行から安全に積める）
			std::vector<EntityCommand> pendingCommands_;
			std::mutex commandMutex_;

			// ForEach がリードロック、CreateEntity / CreateChunk / FlushCommands がライトロック。
			// ForEach 中の構造変更（chunkList_ 再確保）を実際にブロックする。
			mutable std::shared_mutex iterationMutex_;

			// --- グループ制御(設計書/ECSグループ制御設計.md) ---
			struct GroupFreeze
			{
				GroupMask mask      = 0;
				float     remaining = 0.0f;
			};
			GroupMask                persistentPausedMask_ = 0;  // 常時の停止マスク
			GroupMask                hiddenMask_           = 0;  // 常時の描画停止マスク
			GroupMask                effectivePausedMask_  = 0;  // フレーム先頭で確定した停止マスク(System は読むだけ)
			std::vector<GroupFreeze> groupFreezes_;              // グループの時限(同じマスクは 1 つにまとめる)
			std::vector<EntityID>    frozenIds_;                 // freezeRemaining > 0 のスロット(減らす対象の一覧)

			bool flushingCommands_  = false; // FlushCommands() の再入防止
			bool isInUserCallback_  = false; // onCreated / onAdded callback 中の即時構造変更を禁止


		private:
			friend class EntityContext;
			template <typename...> friend class EntityView;

			EntityManager()
			{
#if defined(AQ_ECS_CHUNK_STATS)
				// DumpChunkStats() などの引数なしの関数からスナップショットを取れるように収集元を登録する
				ChunkStats::Get().SetCollector([this](std::vector<ChunkStatsRow>& rows)
					{
						CollectChunkStats(rows);
					});
#endif
			}
			~EntityManager()
			{
#if defined(AQ_ECS_CHUNK_STATS)
				// 終了時に 1 回だけ出力する(EntityContext::Finalize から来る)
				ChunkStats::Get().Dump("exit");
				ChunkStats::Get().ClearCollector();
#endif
				chunkList_.clear();
				slots_.clear();
			}


		public:
			template <typename ...Args>
			Entity CreateEntity()
			{
				EngineAssertMsg(!isInUserCallback_,
					"EntityManager::CreateEntity: immediate creation is forbidden inside onCreated/onAdded callback. Use RequestCreateEntity instead.");
				if (isInUserCallback_) return Entity();
				constexpr auto archetype = Archetype::Create<Args...>();
				std::unique_lock<std::shared_mutex> lock(iterationMutex_);
				Entity e = CreateEntityImpl(archetype);
				EntityLocation* loc = ResolveLocation(e.GetHandle());
				if (loc) { NewComponent<Args...>(*loc); }
				return e;
			}

			/**
			 * エンティティ生成の遅延予約。FlushCommands() で実行される。
			 * onCreated: 生成完了後に Entity を渡して呼ばれる省略可能なコールバック。
			 * callback 内では component の初期値設定のみ許可。即時 CreateEntity は禁止。
			 */
			template <typename ...Args>
			void RequestCreateEntity(std::function<void(Entity)> onCreated = nullptr)
			{
				EngineAssertMsg(!isInUserCallback_,
					"EntityManager::RequestCreateEntity: structural changes are forbidden inside onCreated/onAdded callback.");
				if (isInUserCallback_) return;
				std::lock_guard<std::mutex> lock(commandMutex_);
				pendingCommands_.push_back({
					[this, onCreated = std::move(onCreated)]() {
						constexpr auto archetype = Archetype::Create<Args...>();
						Entity e = CreateEntityImpl(archetype);
						EntityLocation* loc = ResolveLocation(e.GetHandle());
						if (loc) { NewComponent<Args...>(*loc); }
						if (onCreated) {
							ScopedFlag cbGuard(isInUserCallback_);
							onCreated(e);
						}
					}
				});
			}


			/**
			 * 実行時 TypeInfo 列から Entity を遅延生成する（Prefab 生成の核心 primitive）。
			 * ForEach / System Update 内から安全に呼べる（commandMutex_ のみ取得）。
			 * 実体生成は次の FlushCommands で行われる。
			 *
			 * types     : コンポーネント集合（依存解決済みの完全な列を渡すこと）。重複は内部で除去する。
			 * onCreated : 全コンポーネント構築後に呼ばれる。ここで deserialize 等を行う（GetComponent 有効）。
			 */
			void RequestCreateEntityFromTypes(
				std::vector<TypeInfo>        types,
				std::function<void(Entity)>  onCreated = nullptr)
			{
				EngineAssertMsg(!isInUserCallback_,
					"EntityManager::RequestCreateEntityFromTypes: structural changes are forbidden inside onCreated/onAdded callback.");
				if (isInUserCallback_) return;
				std::lock_guard<std::mutex> lock(commandMutex_);
				pendingCommands_.push_back({
					[this, types = std::move(types), onCreated = std::move(onCreated)]() mutable {
						// FlushCommands が既に iterationMutex_ を保持しているため NoLock 版を使う
						Entity e = CreateEntityFromTypesNoLock(types);
						if (e.IsValid() && onCreated) {
							ScopedFlag cbGuard(isInUserCallback_);
							onCreated(e);
						}
					}
				});
			}


			/**
			 * 複数 Entity を 1 コマンドで生成するための遅延ビルドフック（Prefab ツリー生成の土台）。
			 * builder は FlushCommands 内（iterationMutex_ 保持・isInUserCallback_ 未設定）で呼ばれるため、
			 * 渡される DeferredCreateFn 経由で複数 Entity を即時生成し、親子付け等の構造操作を安全に行える。
			 *
			 * 寿命ルール（§4.3）: builder には this 等の参照ではなく、値として安定したプラン
			 * （shared_ptr<const PrefabData> 等）のみを捕獲させること。Flush は将来フレームで実行される。
			 */
			void RequestDeferredBuild(std::function<void(const DeferredCreateFn&)> builder)
			{
				EngineAssertMsg(!isInUserCallback_,
					"EntityManager::RequestDeferredBuild: structural changes are forbidden inside onCreated/onAdded callback.");
				if (isInUserCallback_) return;
				std::lock_guard<std::mutex> lock(commandMutex_);
				pendingCommands_.push_back({
					[this, builder = std::move(builder)]() {
						// FlushCommands が iterationMutex_ を保持しているため NoLock 版で生成する。
						DeferredCreateFn create = [this](std::vector<TypeInfo> types) -> Entity {
							return CreateEntityFromTypesNoLock(types);
						};
						builder(create);
					}
				});
			}


			/**
			 * 実行時 TypeInfo 列から Entity を即時生成する（init / エディタ用・ForEach 外限定）。
			 * iterationMutex_ をライトロックで取得するため、ForEach 中に呼ぶとデッドロックする。
			 * dedup + 上限診断 + 全コンポーネント構築まで行う。失敗時は無効な Entity を返す。
			 */
			Entity CreateEntityFromTypes(std::vector<TypeInfo> types)
			{
				EngineAssertMsg(!isInUserCallback_,
					"EntityManager::CreateEntityFromTypes: immediate creation is forbidden inside onCreated/onAdded callback. Use RequestCreateEntityFromTypes instead.");
				if (isInUserCallback_) return Entity();
				std::unique_lock<std::shared_mutex> lock(iterationMutex_);
				return CreateEntityFromTypesNoLock(types);
			}


			/**
			 * ハンドルの有効性確認（generation チェック付き）
			 */
			bool IsValid(const EntityHandle& handle) const;


			/**
			 * エンティティ破棄予約（遅延版）
			 * System 並列実行中でも安全に積める。flush は FlushCommands() で行う。
			 */
			void RequestDestroyEntity(const EntityHandle& handle);

			/**
			 * 溜まったコマンドを一括実行（SystemManager::Update 後に呼ぶ）
			 */
			void FlushCommands();


			/**
			 * グループ制御(設計書/ECSグループ制御設計.md)。ビットの意味はアプリが決める。
			 */
		public:
			/**
			 * 個別に足すグループビットを設定する(自動のビット = コンポーネントの EntityGroupBits に OR される)。
			 * メインスレッド(Update の外)と RequestCreateEntity の onCreated の中から呼ぶ。
			 */
			void SetGroupBits(const EntityHandle& handle, GroupMask bits)
			{
				if (!IsValid(handle)) return;
				slots_[handle.id].groupBits = bits;
			}

			/** 自動のビット(Chunk)と個別のビットを OR した結果。無効なハンドルは 0 */
			GroupMask GetGroupBits(const EntityHandle& handle) const
			{
				if (!IsValid(handle)) return 0;
				const EntitySlot& slot = slots_[handle.id];
				return slot.groupBits | chunkList_[slot.location.chunkIndex].GetEntityGroupBits();
			}

			/** 常時の停止マスク(メインスレッド・Update の外から。反映は次の Update の先頭) */
			void SetPausedMask(GroupMask mask)    { persistentPausedMask_ = mask; }
			void PauseGroups(GroupMask mask)      { persistentPausedMask_ |= mask; }
			void ResumeGroups(GroupMask mask)     { persistentPausedMask_ &= ~mask; }
			GroupMask GetPausedMask() const       { return persistentPausedMask_; }

			/** 常時の描画停止マスク(メインスレッド・Update の外から) */
			void SetHiddenMask(GroupMask mask)    { hiddenMask_ = mask; }
			GroupMask GetHiddenMask() const       { return hiddenMask_; }

			/**
			 * このフレームで確定した停止マスク(常時のマスク + 時限のグループ)。System の停止判定に使う。
			 */
			GroupMask GetEffectivePausedMask() const { return effectivePausedMask_; }

			/**
			 * mask に当たるエンティティを seconds 秒止める(ヒットストップ)。どのスレッドからでも呼べる。反映は次のフレームから。
			 * 重ねたときは残り時間を足さず長い方にする。seconds が 0 以下なら何もしない。
			 */
			void RequestFreezeGroups(GroupMask mask, float seconds);

			/** 1 体だけを seconds 秒止める。どのスレッドからでも呼べる。反映は次のフレームから */
			void RequestFreezeEntity(const EntityHandle& handle, float seconds);

			/** 時限で止まっているか(個別の時限のみ。グループの時限は停止マスクへ入る) */
			bool IsFrozen(EntityID id) const
			{
				return id < static_cast<EntityID>(slots_.size()) && slots_[id].freezeRemaining > 0.0f;
			}

			/** 時限で止まっているか(ハンドル版。世代も確かめるので、破棄・再利用されたスロットを取り違えない。無効なハンドルは false) */
			bool IsFrozen(const EntityHandle& handle) const
			{
				return IsValid(handle) && IsFrozen(handle.id);
			}

			/**
			 * フレームの先頭で呼ぶ(EntityContext::Update)。時限を dt 秒ぶん減らして切れたものを外し、
			 * このフレームの停止マスクを確定する。
			 * dt は実時間(止まっている間も減る)。System が動いている間は呼ばない。
			 */
			void BeginFrame(float dt);


#if defined(AQ_ECS_CHUNK_STATS)
		public:
			/**
			 * 全 Chunk の使用状況を読み取る(統計用。ChunkStats.h)
			 * iterationMutex_ のリードロックを取るので、ForEach 中・FlushCommands 中には呼ばないこと。
			 * @param rows 結果の格納先(中身は置き換える)
			 */
			void CollectChunkStats(std::vector<ChunkStatsRow>& rows) const;
#endif


		public:
			/**
			 * 対象 Component を持つ Entity のクエリビューを取得する
			 * EntityView::ForEach(func) でイテレートする
			 */
			template <typename... Cs>
			EntityView<Cs...> GetView()
			{
				return EntityView<Cs...>(this); // 対象 Chunk は ForEach がロックを取ってから求める
			}


		// EntityView / EntityContext からのみ使用する内部 API（friend 宣言で許可）
		// 外部から Chunk* を取得して EntityLocation ベースの低レベル操作を行うルートを
		// 一般コードに開放しない。
		private:
			uint32_t CreateChunk(const Archetype& archetype);

			uint32_t GetChunkIndex(const Archetype& archetype) const;

			// EntityView が保持する安全なインデックス列を返す
			// Chunk* ではなくインデックスを返すことで chunkList_ 再確保後の dangling を防ぐ
			std::vector<uint32_t> GetChunkIndices(const Archetype& archetype) const
			{
				std::vector<uint32_t> result;
				for (uint32_t i = 0; i < static_cast<uint32_t>(chunkList_.size()); ++i) {
					if (archetype.IsIn(chunkList_[i].GetArchetype())) {
						result.push_back(i);
					}
				}
				return result;
			}

			template <typename ...Args>
			std::vector<uint32_t> GetChunkIndices() const
			{
				constexpr auto archetype = Archetype::Create<Args...>();
				return GetChunkIndices(archetype);
			}

			// EntityView::ForEach から使用
			Chunk* GetChunkByIndex(uint32_t index)
			{
				if (index >= static_cast<uint32_t>(chunkList_.size())) return nullptr;
				return &chunkList_[index];
			}

			// T を持つ最初のエンティティの T を返す（無ければ nullptr）。
			// 走査するのは「T を含む Chunk（＝アーキタイプ）」の列だけで、最初の非空 Chunk の
			// 先頭要素をそのまま返すため、コストはアーキタイプ数程度で済む。
			// GetComponent と同じくロックは取らない（System 実行中の構造変更は遅延コマンド化される）。
			template <typename T>
			T* FindFirstComponent()
			{
				for (const uint32_t index : GetChunkIndices<T>()) {
					Chunk* chunk = GetChunkByIndex(index);
					if (!chunk || chunk->GetSize() == 0) { continue; }
					return chunk->GetComponentArray<T>().begin();
				}
				return nullptr;
			}

			// EntityView::ForEach の IterationGuard が呼ぶ。
			// shared_lock を返すので RAII でロック・アンロックが完結する。
			std::shared_lock<std::shared_mutex> BeginIteration()
			{
				return std::shared_lock<std::shared_mutex>(iterationMutex_);
			}


		public:
			/**
			 * RemoveComponent コマンドを積む（FlushCommands で実行）
			 * T を持たないエンティティに対しては何もしない。
			 */
			template <typename T>
			void RemoveComponent(const EntityHandle& handle)
			{
				EngineAssertMsg(!isInUserCallback_,
					"EntityManager::RemoveComponent: structural changes are forbidden inside onCreated/onAdded callback.");
				if (isInUserCallback_) return;
				std::lock_guard<std::mutex> lock(commandMutex_);
				pendingCommands_.push_back({
					[this, handle]() {
						EntityLocation* loc = ResolveLocation(handle);
						if (!loc) return;
						RemoveComponentByLocation<T>(*loc);
					}
				});
			}


			/**
			 * AddComponent コマンドを積む（FlushCommands で実行）
			 * onAdded: 追加完了後に T* を渡して呼ばれる省略可能なコールバック
			 */
			template <typename T>
			void AddComponent(const EntityHandle& handle, std::function<void(T*)> onAdded = nullptr)
			{
				EngineAssertMsg(!isInUserCallback_,
					"EntityManager::AddComponent: structural changes are forbidden inside onCreated/onAdded callback.");
				if (isInUserCallback_) return;
				std::lock_guard<std::mutex> lock(commandMutex_);
				pendingCommands_.push_back({
					[this, handle, onAdded = std::move(onAdded)]() {
						EntityLocation* loc = ResolveLocation(handle);
						if (!loc) return;
						if (AddComponentByLocation<T>(*loc) && onAdded) {
							ScopedFlag cbGuard(isInUserCallback_);
							onAdded(GetComponentByLocation<T>(*loc));
						}
					}
				});
			}


			/**
			 * コンポーネント取得（EntityHandle 経由、安全アクセスの主経路）
			 * 対象 Archetype に T が含まれない場合は nullptr を返す
			 */
			template <typename T>
			T* GetComponent(const EntityHandle& handle)
			{
				EntityLocation* loc = ResolveLocation(handle);
				if (!loc) return nullptr;
				if (!chunkList_[loc->chunkIndex].GetArchetype().HasType<T>()) return nullptr;
				return GetComponentByLocation<T>(*loc);
			}

			/**
			 * コンポーネント取得（public Entity 経由）
			 */
			template <typename T>
			T* GetComponent(const Entity& entity)
			{
				return GetComponent<T>(entity.GetHandle());
			}


			/**
			 * EntityHandle から public Entity を生成
			 */
			Entity MakeEntity(const EntityHandle& handle)
			{
				return Entity(this, handle);
			}

		private:
			/**
			 * EntityID から Entity を生成（EntityView::ForEach 内部でのみ使用）
			 */
			Entity MakeEntity(EntityID id)
			{
				if (id >= static_cast<EntityID>(slots_.size())) return Entity();
				return Entity(this, EntityHandle(id, slots_[id].generation));
			}

			struct ScopedFlag {
				bool& flag;
				ScopedFlag(bool& f) : flag(f) { flag = true; }
				~ScopedFlag() { flag = false; }
			};

			// 外部公開なし。typed 版 CreateEntity<Args...>() からのみ呼ぶ
			Entity CreateEntity(const Archetype& archetype);

			// ロックなしで Entity を生成する内部実装。
			// 呼び出し元（CreateEntity / CreateEntity<Args...>）が iterationMutex_ を保持していること。
			Entity CreateEntityImpl(const Archetype& archetype);

			// 即時破棄（FlushCommands 内部でのみ使用）
			void DestroyEntityNow(const EntityHandle& handle);

			// 走査の判定(EntityView から。スロット表の読み取りだけなので iterationMutex_ のリードロックの内側で呼べる)
			bool IsRowStopped(EntityID id, GroupMask mask, bool useFreeze) const
			{
				const EntitySlot& slot = slots_[id];
				if ((slot.groupBits & mask) != 0) return true;
				return useFreeze && slot.freezeRemaining > 0.0f;
			}

			EntityLocation* ResolveLocation(const EntityHandle& handle)
			{
				if (!IsValid(handle)) return nullptr;
				return &slots_[handle.id].location;
			}

			template <typename T>
			T* GetComponentByLocation(const EntityLocation& loc)
			{
				return chunkList_[loc.chunkIndex].GetComponent<T>(loc);
			}

			// true: 実際に追加した / false: 既に T を持っていた、または上限で追加できなかったため何もしなかった
			template <typename T>
			bool AddComponentByLocation(EntityLocation& loc)
			{
				if (chunkList_[loc.chunkIndex].GetArchetype().HasType<T>()) {
					return false;
				}

				auto newArchetype = chunkList_[loc.chunkIndex].GetArchetype();
				if (!newArchetype.AddType<T>()) {
					// 既に MAX_COMPONENT_COUNT 個持っている Entity への追加。ここで止めないと
					// Archetype が元のままなので同じチャンクへの自己 Move になり、swap-remove で
					// 位置が範囲外になった後に存在しない領域へ placement new してしまう。
					EngineAssertMsg(false, "AddComponent: component count exceeds MAX_COMPONENT_COUNT");
					return false;
				}
				auto newChunkIndex = GetChunkIndex(newArchetype);
				if (newChunkIndex == chunkList_.size()) {
					newChunkIndex = CreateChunk(newArchetype);
				}

				const EntityID id       = chunkList_[loc.chunkIndex].GetEntityID(loc.index);
				const uint32_t oldIndex = loc.index;

				auto& destChunk = chunkList_[newChunkIndex];
				const EntityID swappedId = chunkList_[loc.chunkIndex].MoveEntitySlot(loc, destChunk, id);
				loc.chunkIndex = newChunkIndex;

				if (id != INVALID_ENTITY_ID) {
					slots_[id].location = loc;
				}
				if (swappedId != INVALID_ENTITY_ID) {
					slots_[swappedId].location.index = oldIndex;
				}

				new(GetComponentByLocation<T>(loc)) T();
				return true;
			}

			template<typename... Ts>
			void NewComponent(const EntityLocation& loc)
			{
				(new(chunkList_[loc.chunkIndex].GetComponent<Ts>(loc)) Ts(), ...);
			}

			// TypeInfo 列の重複除去（Archetype::AddType は重複を弾かないため呼び出し側で行う）。
			static void DedupTypes(std::vector<TypeInfo>& types)
			{
				std::vector<TypeInfo> unique;
				unique.reserve(types.size());
				for (const TypeInfo& t : types) {
					bool dup = false;
					for (const TypeInfo& u : unique) {
						if (u == t) { dup = true; break; }
					}
					if (!dup) unique.push_back(t);
				}
				types.swap(unique);
			}

			// 実行時 TypeInfo 列から即時生成する（ロックなし）。
			// 呼び出し元が iterationMutex_ を保持していること（FlushCommands 内のコマンドが該当）。
			// dedup + 上限診断 + 全コンポーネント構築までを行う。失敗時は無効な Entity を返す。
			Entity CreateEntityFromTypesNoLock(std::vector<TypeInfo>& types)
			{
				DedupTypes(types);

				// MAX 超過は無言で切り捨てず診断エラーにする（AddType 単位で false を拾うより、件数で先に弾くほうが分かりやすい）
				EngineAssertMsg(types.size() <= MAX_COMPONENT_COUNT,
					"CreateEntityFromTypes: component count exceeds MAX_COMPONENT_COUNT");
				if (types.size() > MAX_COMPONENT_COUNT) return Entity();

				Archetype archetype;
				for (const TypeInfo& t : types) {
					archetype.AddType(t);
				}

				Entity e = CreateEntityImpl(archetype);
				EntityLocation* loc = ResolveLocation(e.GetHandle());
				if (!loc) return Entity();

				// 全コンポーネントを placement-new（生メモリのため triviality 無関係に構築する）
				for (const TypeInfo& t : types) {
					void* p = chunkList_[loc->chunkIndex].GetComponentByType(*loc, t);
					if (p) t.Construct(p);
				}
				return e;
			}

			// true: 実際に除去した / false: T を持っていなかったため何もしなかった
			template <typename T>
			bool RemoveComponentByLocation(EntityLocation& loc)
			{
				if (!chunkList_[loc.chunkIndex].GetArchetype().HasType<T>()) return false;

				const Archetype dstArchetype =
					chunkList_[loc.chunkIndex].GetArchetype().RemoveType(TypeInfo::Create<T>());

				auto dstChunkIndex = GetChunkIndex(dstArchetype);
				if (dstChunkIndex == static_cast<uint32_t>(chunkList_.size()))
					dstChunkIndex = CreateChunk(dstArchetype);

				const EntityID entityId = chunkList_[loc.chunkIndex].GetEntityID(loc.index);
				const uint32_t oldIndex = loc.index;

				const EntityID swappedId = chunkList_[loc.chunkIndex].MoveEntityRemoveArchetype(
					loc, chunkList_[dstChunkIndex], entityId, TypeInfo::Create<T>());

				loc.chunkIndex = dstChunkIndex;

				if (entityId != INVALID_ENTITY_ID)
					slots_[entityId].location = loc;
				if (swappedId != INVALID_ENTITY_ID)
					slots_[swappedId].location.index = oldIndex;

				return true;
			}




		};
	}
}


// Entity インライン実装（EntityManager の完全定義が必要なためここで定義する）
namespace aq
{
	namespace ecs
	{
		inline bool Entity::IsValid() const
		{
			if (!manager_) return false;
			return manager_->IsValid(handle_);
		}

		inline void Entity::Destroy() const
		{
			if (!manager_) return;
			manager_->RequestDestroyEntity(handle_);
		}

		inline uint32_t Entity::GetGroupBits() const
		{
			return manager_ ? manager_->GetGroupBits(handle_) : 0;
		}

		inline void Entity::SetGroupBits(uint32_t bits) const
		{
			if (manager_) manager_->SetGroupBits(handle_, bits);
		}

		inline void Entity::RequestFreeze(float seconds) const
		{
			if (manager_) manager_->RequestFreezeEntity(handle_, seconds);
		}

		template <typename T>
		T* Entity::GetComponent() const
		{
			if (!manager_) return nullptr;
			return manager_->GetComponent<T>(handle_);
		}

		template <typename T>
		void Entity::AddComponent(std::function<void(T*)> onAdded) const
		{
			if (!manager_) return;
			manager_->AddComponent<T>(handle_, std::move(onAdded));
		}


		// EntityView::ForEach インライン実装（EntityManager / Entity の完全定義が必要なためここで定義する）
		template <typename... Components>
		template <typename Func>
		void EntityView<Components...>::ForEachActive(Func&& func) const
		{
			ForEachFiltered(std::forward<Func>(func), manager_->effectivePausedMask_, true);
		}


		template <typename... Components>
		template <typename Func>
		void EntityView<Components...>::ForEachVisible(Func&& func) const
		{
			ForEachFiltered(std::forward<Func>(func), manager_->hiddenMask_, false);
		}


		template <typename... Components>
		template <typename Func>
		void EntityView<Components...>::ForEachFiltered(Func&& func, const uint32_t mask, const bool useFreeze) const
		{
			// 型のビットが当たれば、ロックも取らずに走査ごと飛ばす(mask は呼び出し前に確定済み)
			if ((TypeGroupBits() & mask) != 0) { return; }

			struct IterationGuard {
				std::shared_lock<std::shared_mutex> lock;
				explicit IterationGuard(EntityManager* m) : lock(m->BeginIteration()) {}
			} guard(manager_);

			const std::vector<uint32_t> chunkIndices = manager_->template GetChunkIndices<Components...>();
			for (const uint32_t idx : chunkIndices) {
				Chunk* chunk = manager_->GetChunkByIndex(idx);
				if (!chunk) { continue; }
				if ((chunk->GetEntityGroupBits() & mask) != 0) { continue; }

				auto arrays = std::make_tuple(chunk->GetComponentArray<Components>()...);

				for (uint32_t i = 0; i < chunk->GetSize(); ++i) {
					const EntityID id = chunk->GetEntityID(i);
					Entity entity = manager_->MakeEntity(id);
					if (!entity.IsValid()) { continue; }
					if (manager_->IsRowStopped(id, mask, useFreeze)) { continue; }

					std::apply([&](auto&... arr) {
						func(entity, &arr[i]...);
					}, arrays);
				}
			}
		}


		template <typename... Components>
		template <typename Func>
		void EntityView<Components...>::ForEach(Func&& func) const
		{
			// shared_lock を取得して ForEach 中の構造変更をブロックする。
			// RAII で例外発生時も確実にアンロックされる。
			struct IterationGuard {
				std::shared_lock<std::shared_mutex> lock;
				explicit IterationGuard(EntityManager* m) : lock(m->BeginIteration()) {}
			} guard(manager_);

			// 対象 Chunk はロックを取った後に求める (ロック外で chunkList_ を読まない)
			const std::vector<uint32_t> chunkIndices = manager_->template GetChunkIndices<Components...>();
			for (const uint32_t idx : chunkIndices) {
				Chunk* chunk = manager_->GetChunkByIndex(idx);
				if (!chunk) { continue; }

				// ComponentArray を Chunk ごとに一度だけ取得する
				auto arrays = std::make_tuple(chunk->GetComponentArray<Components>()...);

				for (uint32_t i = 0; i < chunk->GetSize(); ++i) {
					const EntityID id = chunk->GetEntityID(i);
					Entity entity = manager_->MakeEntity(id);
					if (!entity.IsValid()) { continue; }

					std::apply([&](auto&... arr) {
						func(entity, &arr[i]...);
					}, arrays);
				}
			}
		}
	}
}
