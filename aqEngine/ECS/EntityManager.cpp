#include "aq.h"
#include "EntityManager.h"



namespace aq
{
	namespace ecs
	{
Entity EntityManager::CreateEntityImpl(const Archetype& archetype)
		{
			uint32_t chunkIndex = GetChunkIndex(archetype);
			if (chunkIndex == chunkList_.size()) {
				chunkIndex = CreateChunk(archetype);
			}

			// 空きスロットを確保
			EntityID id;
			if (freeListHead_ != INVALID_ENTITY_ID) {
				id = freeListHead_;
				freeListHead_ = slots_[id].nextFree;
			} else {
				id = static_cast<EntityID>(slots_.size());
				slots_.emplace_back();
			}

			EntityLocation loc = chunkList_[chunkIndex].CreateEntity(id);
			loc.chunkIndex = chunkIndex;

			slots_[id].location   = loc;
			slots_[id].alive      = true;
			slots_[id].nextFree   = INVALID_ENTITY_ID;
			slots_[id].groupBits       = 0; // スロット再利用で前の持ち主のビットと時限を引き継がない
			slots_[id].freezeRemaining = 0.0f;

			return MakeEntity(EntityHandle(id, slots_[id].generation));
		}


		Entity EntityManager::CreateEntity(const Archetype& archetype)
		{
			std::unique_lock<std::shared_mutex> lock(iterationMutex_);
			return CreateEntityImpl(archetype);
		}


		bool EntityManager::IsValid(const EntityHandle& handle) const
		{
			if (!handle.IsValid()) return false;
			if (handle.id >= static_cast<EntityID>(slots_.size())) return false;
			const auto& slot = slots_[handle.id];
			return slot.alive && slot.generation == handle.generation;
		}


		void EntityManager::DestroyEntityNow(const EntityHandle& handle)
		{
			if (!IsValid(handle)) return;

			auto& slot = slots_[handle.id];
			const EntityLocation loc = slot.location;
			const uint32_t oldIndex  = loc.index;

			// swap-remove（最後尾が oldIndex に移動）
			const EntityID swappedId = chunkList_[loc.chunkIndex].DestroyEntitySwap(loc);

			// 移動してきた entity のスロットを更新
			if (swappedId != INVALID_ENTITY_ID) {
				slots_[swappedId].location.index = oldIndex;
			}

			// スロットを無効化してフリーリストへ返却
			slot.alive      = false;
			slot.groupBits       = 0;
			slot.freezeRemaining = 0.0f; // frozenIds_ に残っても BeginFrame が 0 以下として外す
			slot.generation++;
			slot.nextFree   = freeListHead_;
			freeListHead_   = handle.id;
		}


		void EntityManager::RequestDestroyEntity(const EntityHandle& handle)
		{
			EngineAssertMsg(!isInUserCallback_,
				"EntityManager::RequestDestroyEntity: structural changes are forbidden inside onCreated/onAdded callback.");
			if (isInUserCallback_) return;
			std::lock_guard<std::mutex> lock(commandMutex_);
			pendingCommands_.push_back({ [this, handle]() { DestroyEntityNow(handle); } });
		}


		void EntityManager::FlushCommands()
		{
			EngineAssertMsg(!flushingCommands_,
				"EntityManager::FlushCommands: nested flush is not allowed.");
			ScopedFlag flushGuard(flushingCommands_);

			std::unique_lock<std::shared_mutex> lock(iterationMutex_);

			std::vector<EntityCommand> commands;
			{
				std::lock_guard<std::mutex> lock(commandMutex_);
				commands = std::move(pendingCommands_);
				pendingCommands_.clear();
			}
			for (auto& cmd : commands) {
				cmd.action();
			}
		}


		void EntityManager::RequestFreezeGroups(const GroupMask mask, const float seconds)
		{
			if (mask == 0 || !(seconds > 0.0f)) return;
			std::lock_guard<std::mutex> lock(commandMutex_);
			pendingCommands_.push_back({ [this, mask, seconds]() {
				for (GroupFreeze& f : groupFreezes_) {
					if (f.mask == mask) {
						f.remaining = std::max(f.remaining, seconds); // 足さず長い方
						return;
					}
				}
				groupFreezes_.push_back({ mask, seconds });
			} });
		}


		void EntityManager::RequestFreezeEntity(const EntityHandle& handle, const float seconds)
		{
			if (!(seconds > 0.0f)) return;
			std::lock_guard<std::mutex> lock(commandMutex_);
			pendingCommands_.push_back({ [this, handle, seconds]() {
				if (!IsValid(handle)) return;
				EntitySlot& slot = slots_[handle.id];
				if (slot.freezeRemaining <= 0.0f
					&& std::find(frozenIds_.begin(), frozenIds_.end(), handle.id) == frozenIds_.end()) {
					frozenIds_.push_back(handle.id); // 破棄 → 再利用で前の ID が残っていても二重に減らさない
				}
				slot.freezeRemaining = std::max(slot.freezeRemaining, seconds);
			} });
		}


		void EntityManager::BeginFrame(const float dt)
		{
			// 1 体の時限を減らし、切れたものと破棄されたものを一覧から外す
			size_t keep = 0;
			for (const EntityID id : frozenIds_) {
				EntitySlot& slot = slots_[id];
				if (slot.freezeRemaining > 0.0f) {
					slot.freezeRemaining -= dt;
				}
				if (slot.freezeRemaining > 0.0f) {
					frozenIds_[keep++] = id;
				} else {
					slot.freezeRemaining = 0.0f;
				}
			}
			frozenIds_.resize(keep);

			// グループの時限を減らし、残っているものの OR を停止マスクへ足す
			GroupMask frozenMask = 0;
			keep = 0;
			for (GroupFreeze& f : groupFreezes_) {
				f.remaining -= dt;
				if (f.remaining > 0.0f) {
					frozenMask |= f.mask;
					groupFreezes_[keep++] = f;
				}
			}
			groupFreezes_.resize(keep);

			effectivePausedMask_ = persistentPausedMask_ | frozenMask;
		}


		uint32_t EntityManager::CreateChunk(const Archetype& archetype)
		{
			const uint32_t chunkIndex = static_cast<uint32_t>(chunkList_.size());
			chunkList_.push_back(Chunk::Create(archetype));
			return chunkIndex;
		}


		uint32_t EntityManager::GetChunkIndex(const Archetype& archetype) const
		{
			auto chunkIndex = 0;
			for (auto& chunk : chunkList_)
			{
				if (chunk.GetArchetype() == archetype) {
					return chunkIndex;
				}
				++chunkIndex;
			}
			return chunkIndex;
		}


#if defined(AQ_ECS_CHUNK_STATS)
		void EntityManager::CollectChunkStats(std::vector<ChunkStatsRow>& rows) const
		{
			std::shared_lock<std::shared_mutex> lock(iterationMutex_);

			rows.clear();
			rows.reserve(chunkList_.size());
			for (uint32_t i = 0; i < static_cast<uint32_t>(chunkList_.size()); ++i) {
				const Chunk& chunk = chunkList_[i];
				ChunkStatsRow row;
				row.chunkIndex       = i;
				row.componentCount   = static_cast<uint32_t>(chunk.GetArchetype().GetArchetypeSize());
				row.size             = chunk.GetSize();
				row.capacity         = chunk.GetCapacity();
				row.bytesPerEntity   = chunk.GetArchetype().GetArchetypeMemorySize();
				row.entityIDCapacity = chunk.GetEntityIDCapacity();
				row.entityIDSize     = chunk.GetEntityIDCount();
				row.entityIDBytes    = sizeof(EntityID);
				rows.push_back(row);
			}
		}
#endif


	}
}
