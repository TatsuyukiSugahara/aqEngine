#pragma once
#include "EntityManager.h"
#include "System.h"
#include "EntityDebugTag.h"
#include <type_traits>


namespace aq
{
	namespace ecs
	{
		// TC+HTC 同時生成の static_assert 用前方宣言
		struct TransformComponent;
		struct HierarchicalTransformComponent;
		/**
		 * ECS の統括窓口。EntityManager と SystemManager を所有し、
		 * 外部からのアクセス・初期化・更新を一本化する唯一のシングルトン。
		 */
		class EntityContext
		{
		private:
			EntityManager entityManager_;
			SystemManager systemManager_;

			EntityContext() {}
			~EntityContext() {}

#ifdef AQ_DEBUG_IMGUI
			bool showSystemGraph_ = false;
#endif

		public:
			/**
			 * mode で動く System を一括更新し、積まれたコマンドをフラッシュする。
			 * フラッシュはモードに関係なく必ず行う。
			 */
			void Update(RunMode mode = RunMode::Play)
			{
				// 時限を実時間で減らし、このフレームの停止マスクを確定してから System を動かす(System は読むだけ)
				entityManager_.BeginFrame(Engine::IsCreated() ? Engine::GetDeltaTime() : 0.0f); // Engine 無しの検査ツールでは時間を進めない
				systemManager_.Update(mode, entityManager_.GetEffectivePausedMask());
				entityManager_.FlushCommands();
			}

			/**
			 * Update と同じだが、dt を引数で渡す(時間の進みを固定したい検査用)。
			 */
			void UpdateWithDeltaTime(float dt, RunMode mode = RunMode::Play)
			{
				entityManager_.BeginFrame(dt);
				systemManager_.Update(mode, entityManager_.GetEffectivePausedMask());
				entityManager_.FlushCommands();
			}


			// --- グループ制御(EntityManager の同名の窓口。設計書/ECSグループ制御設計.md) ---

			void SetGroupBits(const EntityHandle& handle, GroupMask bits)  { entityManager_.SetGroupBits(handle, bits); }
			GroupMask GetGroupBits(const EntityHandle& handle) const       { return entityManager_.GetGroupBits(handle); }
			void SetPausedMask(GroupMask mask)                             { entityManager_.SetPausedMask(mask); }
			void PauseGroups(GroupMask mask)                               { entityManager_.PauseGroups(mask); }
			void ResumeGroups(GroupMask mask)                              { entityManager_.ResumeGroups(mask); }
			GroupMask GetPausedMask() const                                { return entityManager_.GetPausedMask(); }
			void SetHiddenMask(GroupMask mask)                             { entityManager_.SetHiddenMask(mask); }
			GroupMask GetHiddenMask() const                                { return entityManager_.GetHiddenMask(); }
			void RequestFreezeGroups(GroupMask mask, float seconds)        { entityManager_.RequestFreezeGroups(mask, seconds); }
			void RequestFreezeEntity(const EntityHandle& handle, float seconds) { entityManager_.RequestFreezeEntity(handle, seconds); }
			bool IsFrozen(EntityID id) const                               { return entityManager_.IsFrozen(id); }
			bool IsFrozen(const EntityHandle& handle) const                { return entityManager_.IsFrozen(handle); }

			/**
			 * 積まれた遅延コマンド (RequestDestroyEntity 等) を即時フラッシュする。
			 * System 反復の外 (OnUpdate など単一スレッドの安全点) からのみ呼ぶこと。
			 * GPU アイドル化と組み合わせ、リソース所有エンティティを安全に即時破棄するのに使う。
			 */
			void FlushPendingCommands()
			{
				entityManager_.FlushCommands();
			}


			// --- Entity 操作 ---

			// TransformComponent + HierarchicalTransformComponent は全 Entity の必須基底として
			// 自動付与する（両方省略時）。両方明示するのも可。片方だけの指定は禁止（ペア）。
			// debug ビルドでは EntityDebugTag も自動付与する。
			template <typename... Args>
			Entity CreateEntity()
			{
				constexpr bool hasTC  = (std::is_same_v<TransformComponent, Args> || ...);
				constexpr bool hasHTC = (std::is_same_v<HierarchicalTransformComponent, Args> || ...);
				static_assert(hasTC == hasHTC,
					"TransformComponent と HierarchicalTransformComponent はペアで指定するか、両方省略してください（両方省略時は自動付与）");
				if constexpr (hasTC)
				{
#ifdef AQ_DEBUG_IMGUI
					if constexpr ((std::is_same_v<Args, EntityDebugTag> || ...))
						return entityManager_.CreateEntity<Args...>();
					else
						return entityManager_.CreateEntity<Args..., EntityDebugTag>();
#else
					return entityManager_.CreateEntity<Args...>();
#endif
				}
				else
				{
#ifdef AQ_DEBUG_IMGUI
					if constexpr ((std::is_same_v<Args, EntityDebugTag> || ...))
						return entityManager_.CreateEntity<Args..., TransformComponent, HierarchicalTransformComponent>();
					else
						return entityManager_.CreateEntity<Args..., TransformComponent, HierarchicalTransformComponent, EntityDebugTag>();
#else
					return entityManager_.CreateEntity<Args..., TransformComponent, HierarchicalTransformComponent>();
#endif
				}
			}

			template <typename... Args>
			void RequestCreateEntity(std::function<void(Entity)> onCreated = nullptr)
			{
				constexpr bool hasTC  = (std::is_same_v<TransformComponent, Args> || ...);
				constexpr bool hasHTC = (std::is_same_v<HierarchicalTransformComponent, Args> || ...);
				static_assert(hasTC == hasHTC,
					"TransformComponent と HierarchicalTransformComponent はペアで指定するか、両方省略してください（両方省略時は自動付与）");
				if constexpr (hasTC)
				{
#ifdef AQ_DEBUG_IMGUI
					if constexpr ((std::is_same_v<Args, EntityDebugTag> || ...))
						entityManager_.RequestCreateEntity<Args...>(std::move(onCreated));
					else
						entityManager_.RequestCreateEntity<Args..., EntityDebugTag>(std::move(onCreated));
#else
					entityManager_.RequestCreateEntity<Args...>(std::move(onCreated));
#endif
				}
				else
				{
#ifdef AQ_DEBUG_IMGUI
					if constexpr ((std::is_same_v<Args, EntityDebugTag> || ...))
						entityManager_.RequestCreateEntity<Args..., TransformComponent, HierarchicalTransformComponent>(std::move(onCreated));
					else
						entityManager_.RequestCreateEntity<Args..., TransformComponent, HierarchicalTransformComponent, EntityDebugTag>(std::move(onCreated));
#else
					entityManager_.RequestCreateEntity<Args..., TransformComponent, HierarchicalTransformComponent>(std::move(onCreated));
#endif
				}
			}

			// 実行時 TypeInfo 列から Entity を遅延生成する（Prefab 生成の核心 primitive）。
			// debug ビルドでは typed 版 CreateEntity と同様に EntityDebugTag を自動注入する。
			void RequestCreateEntityFromTypes(
				std::vector<TypeInfo>        types,
				std::function<void(Entity)>  onCreated = nullptr)
			{
				InjectDebugTag(types);
				entityManager_.RequestCreateEntityFromTypes(std::move(types), std::move(onCreated));
			}

			// 実行時 TypeInfo 列から Entity を即時生成する（init / エディタ用・ForEach 外限定）。
			// debug ビルドでは EntityDebugTag を自動注入する。
			Entity CreateEntityFromTypes(std::vector<TypeInfo> types)
			{
				InjectDebugTag(types);
				return entityManager_.CreateEntityFromTypes(std::move(types));
			}

			// 複数 Entity を 1 コマンドで生成する遅延ビルドフック（Prefab ツリー生成の土台）。
			// builder へ渡す生成関数は、debug ビルドで EntityDebugTag を自動注入する。
			void RequestDeferredBuild(std::function<void(const EntityManager::DeferredCreateFn&)> builder)
			{
				entityManager_.RequestDeferredBuild(
					[builder = std::move(builder)](const EntityManager::DeferredCreateFn& rawCreate)
					{
						EntityManager::DeferredCreateFn create =
							[&rawCreate](std::vector<TypeInfo> types) -> Entity
							{
								InjectDebugTag(types);
								return rawCreate(std::move(types));
							};
						builder(create);
					});
			}

			bool IsValid(const EntityHandle& handle) const
			{
				return entityManager_.IsValid(handle);
			}

			void RequestDestroyEntity(const EntityHandle& handle)
			{
				entityManager_.RequestDestroyEntity(handle);
			}

			template <typename T>
			void AddComponent(const EntityHandle& handle, std::function<void(T*)> onAdded = nullptr)
			{
				entityManager_.AddComponent<T>(handle, std::move(onAdded));
			}

			template <typename T>
			void RemoveComponent(const EntityHandle& handle)
			{
				entityManager_.RemoveComponent<T>(handle);
			}

			template <typename T>
			T* GetComponent(const EntityHandle& handle)
			{
				return entityManager_.GetComponent<T>(handle);
			}

			template <typename T>
			T* GetComponent(const Entity& entity)
			{
				return entityManager_.GetComponent<T>(entity);
			}

			template <typename... Cs>
			EntityView<Cs...> GetView()
			{
				return entityManager_.GetView<Cs...>();
			}

			/**
			 * 生きている全エンティティのハンドルを集める（out は置き換える）。
			 * 型条件が空の View で全 Chunk を回すので、Transform を持たないエンティティ
			 * （CreateEntityFromTypes で作ったものなど）も含まれる。
			 * ForEach 中と FlushCommands 中には呼ばないこと（反復の外でだけ呼ぶ）。
			 */
			void CollectAllHandles(std::vector<EntityHandle>& out)
			{
				out.clear();
				GetView<>().ForEach([&out](Entity entity)
					{
						out.push_back(entity.GetHandle());
					});
			}

			/**
			 * T を持つ最初のエンティティの T を返す（見つからなければ nullptr）。
			 * 「唯一であること」は強制しない。複数あっても最初の 1 件を返すだけなので、
			 * 1 体しか生成しないと決めた共有状態コンポーネントの取得に使う。
			 * T に const を付けて呼べば const ポインタで受け取れる。
			 * 走査は T を含むアーキタイプの列だけを見るためコストはアーキタイプ数程度で、
			 * 毎フレーム呼んで問題ない。返るのは Chunk 内実体へのポインタなので、
			 * フレームをまたいで保持しないこと。
			 */
			template <typename T>
			T* GetSingletonComponent()
			{
				return entityManager_.FindFirstComponent<std::remove_const_t<T>>();
			}

			template <typename T>
			const T* GetSingletonComponent() const
			{
				return const_cast<EntityContext*>(this)->GetSingletonComponent<T>();
			}

			// EntityHandle から Entity を取得する。
			Entity GetEntity(EntityHandle handle);

			// EntityID から Entity を取得する。
			// EntityID は generation を持たないため、
			// 破棄済み ID を渡すと旧世代の Entity が返ってしまう危険がある。
			// 外部に ID を保持する場合は EntityHandle への移行を推奨する。
			Entity GetEntity(EntityID id);


			// --- 親子階層操作（HierarchicalTransformComponent が必要） ---

			// 親の EntityHandle を返す。HierarchicalTransformComponent がないか親未設定なら無効なハンドルを返す。
			EntityHandle GetParent(EntityHandle handle);

			// 子の EntityHandle リストを返す。無効なハンドルはスキップする。
			std::vector<EntityHandle> GetChildren(EntityHandle handle);

			// child の親を parent に設定する。HierarchicalTransformComponent の SetParent に委譲。
			bool SetParent(EntityHandle child, EntityHandle parent);

			// entity の親子関係を解除する。HierarchicalTransformComponent の DetachParent に委譲。
			void DetachParent(EntityHandle entity);


			// --- System 操作 ---

			template <typename T, typename... Dependencies>
			T* AddSystem()
			{
				return systemManager_.AddSystem<T, Dependencies...>();
			}

			template <typename TSystem, typename TDependency>
			void AddDependency()
			{
				systemManager_.AddDependency<TSystem, TDependency>();
			}

			template <typename TSystem, typename... TDependencies>
			void AddDependencies()
			{
				systemManager_.AddDependencies<TSystem, TDependencies...>();
			}

			template <typename T>
			bool HasSystem() const
			{
				return systemManager_.HasSystem<T>();
			}

			/**
			 * 全 System の登録と依存設定が終わったら呼ぶ。
			 * Register() / OnRegister() の末尾で一度だけ実行すること。
			 * @return 登録エラーがなく実行順を確定できたら true
			 */
			[[nodiscard]] bool FinalizeRegistration()
			{
				return systemManager_.BuildSchedule();
			}

			template <typename T>
			T* GetSystem()
			{
				return systemManager_.GetSystem<T>();
			}

#ifdef AQ_DEBUG_IMGUI
			/** メインメニューバー内に ECS メニュー（System Graph + 各 System / グループ）を追加する（BeginMainMenuBar 済み前提） */
			void DebugRenderMenu();
			/** 各 System のデバッグウィンドウ + 依存グラフウィンドウを描画する */
			void DebugRender();
#endif


		private:
			// debug ビルドでのみ EntityDebugTag を型列へ注入する（重複追加はしない）。
			// typed 版 CreateEntity と同じく、実行時 TypeInfo 列からの生成でも名前付けを可能にする。
			static void InjectDebugTag(std::vector<TypeInfo>& types)
			{
#ifdef AQ_DEBUG_IMGUI
				const TypeInfo tag = TypeInfo::Create<EntityDebugTag>();
				for (const TypeInfo& t : types) {
					if (t == tag) return;
				}
				types.push_back(tag);
#else
				(void)types;
#endif
			}

			static EntityContext* instance_;


		public:
			static void Initialize()
			{
				if (instance_ == nullptr)
				{
					instance_ = new EntityContext();
				}
			}
			static EntityContext& Get()
			{
				return *instance_;
			}
			static void Finalize()
			{
				if (instance_)
				{
					delete instance_;
					instance_ = nullptr;
				}
			}
		};
	}
}
