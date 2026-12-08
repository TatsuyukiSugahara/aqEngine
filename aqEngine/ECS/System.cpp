#include "aq.h"
#include "System.h"
#include "Util/Profiler.h"
#include <queue>
#ifdef AQ_DEBUG_IMGUI
#include <imgui/imgui.h>
#endif


namespace aq
{
	namespace ecs
	{
		void SystemManager::Update(RunMode mode, GroupMask pausedMask)
		{
			if (registrationState_ != RegistrationState::Finalized) {
				// 毎フレーム呼ばれるので、ログは最初の 1 回だけにする
				if (!updateRejectLogged_) {
					updateRejectLogged_ = true;
					aq::StartupLog("[ecs] SystemManager::Update: registration is not finalized (ignored)");
					EngineAssertMsg(false, "SystemManager::Update: FinalizeRegistration has not succeeded");
				}
				return;
			}

			// wave ごとに全 task を submit してから全 future を get() する。
			// worker 内 future.wait() がなくなりスレッドを無駄に占有しない。
			// 例外は全 task 完了を待ってから最初の例外を rethrow する。
			const size_t maxLevel = systemEntries_.empty() ? 0
				: (*std::max_element(systemEntries_.begin(), systemEntries_.end(),
					[](const SystemEntry& a, const SystemEntry& b){ return a.level < b.level; })).level;

			for (size_t wave = 0; wave <= maxLevel; ++wave) {
				std::vector<std::future<void>> waveFutures;

				for (size_t idx : updateOrder_) {
					if (systemEntries_[idx].level != wave) continue;
					SystemBase* system = systemEntries_[idx].system.get();
					if (!Contains(system->GetRunModes(), mode)) continue;
					if ((system->GetGroupBits() & pausedMask) != 0) continue; // グループの停止
					// displayName は systemEntries_ が保持し続けるため const char* の寿命は安全
					const char* name = systemEntries_[idx].displayName.c_str();
					waveFutures.push_back(
						util::ThreadPool::Get().Submit([system, name]()
						{
							AQ_PROFILE_SCOPE(name);
							system->Update();
						})
					);
				}

				std::exception_ptr firstException = nullptr;
				for (auto& fut : waveFutures) {
					try { fut.get(); }
					catch (...) {
						if (!firstException) firstException = std::current_exception();
					}
				}
				if (firstException) std::rethrow_exception(firstException);
			}
		}


		bool SystemManager::BuildSchedule()
		{
			const size_t n = systemEntries_.size();
			updateOrder_.clear();
			updateOrder_.reserve(n);

			// Kahn's algorithm によるトポロジカルソート
			// dependencyIndices[i] = i が依存するシステムのインデックス
			// edge: dep → i (dep は i より前に実行)

			std::vector<size_t> inDegree(n, 0);
			std::vector<std::vector<size_t>> dependents(n);

			for (size_t i = 0; i < n; ++i) {
				inDegree[i] = systemEntries_[i].dependencyIndices.size();
				for (size_t depIdx : systemEntries_[i].dependencyIndices) {
					dependents[depIdx].push_back(i);
				}
			}

			std::queue<size_t> ready;
			for (size_t i = 0; i < n; ++i) {
				if (inDegree[i] == 0)
					ready.push(i);
			}

			while (!ready.empty()) {
				const size_t cur = ready.front();
				ready.pop();
				updateOrder_.push_back(cur);

				for (size_t next : dependents[cur]) {
					if (--inDegree[next] == 0)
						ready.push(next);
				}
			}

			// 循環に含まれるものと、その後段を区別せずに記録する
			if (updateOrder_.size() != n) {
				for (size_t i = 0; i < n; ++i) {
					if (inDegree[i] == 0) continue;
					registrationErrors_.push_back(
						"[ecs] BuildSchedule: not scheduled (circular dependency or downstream of one): "
						+ systemEntries_[i].displayName);
				}
			}

			if (!registrationErrors_.empty()) {
				for (const std::string& error : registrationErrors_) {
					aq::StartupLog(error.c_str());
				}
				updateOrder_.clear();
				registrationState_ = RegistrationState::Failed;
				EngineAssertMsg(false, "SystemManager::BuildSchedule: registration failed (see startup log)");
				return false;
			}

			// 各 System の実行レベルを計算（level[i] = max(level[dep]) + 1）
			std::vector<size_t> levels(n, 0);
			for (size_t cur : updateOrder_) {
				for (size_t depIdx : systemEntries_[cur].dependencyIndices) {
					levels[cur] = std::max(levels[cur], levels[depIdx] + 1);
				}
				systemEntries_[cur].level = levels[cur];
			}

			registrationState_ = RegistrationState::Finalized;

#ifdef AQ_DEBUG_IMGUI
			groups_.clear();
			for (auto& entry : systemEntries_)
			{
				const char* group = entry.system->GetDebugGroup();
				if (group == nullptr) continue;

				auto it = std::find_if(groups_.begin(), groups_.end(),
					[&](const GroupEntry& g) { return g.name == group; });
				if (it == groups_.end())
					groups_.push_back({ group, false, { entry.system.get() } });
				else
					it->systems.push_back(entry.system.get());
			}
#endif

			return true;
		}


		void SystemManager::LogRejectedAfterFinalize(const char* api, const char* systemName, const char* dependencyName) const
		{
			std::string message = std::string("[ecs] ") + api + ": called after FinalizeRegistration (ignored): " + systemName;
			if (dependencyName != nullptr) {
				message += " -> ";
				message += dependencyName;
			}
			aq::StartupLog(message.c_str());
		}


		void SystemManager::RecordDependencyError(const char* reason, const char* systemName, const char* dependencyName)
		{
			registrationErrors_.push_back(
				std::string("[ecs] AddDependency: ") + reason + ": " + systemName + " -> " + dependencyName);
		}


#ifdef AQ_DEBUG_IMGUI
		void SystemManager::DebugRenderMenuAll()
		{
			if (registrationState_ == RegistrationState::Failed) return;

			for (auto& entry : systemEntries_)
				if (entry.system->GetDebugGroup() == nullptr)
					entry.system->DebugRenderMenu();

			for (auto& g : groups_)
				ImGui::MenuItem(g.name.c_str(), nullptr, &g.show);
		}


		void SystemManager::DebugRenderAll()
		{
			if (registrationState_ == RegistrationState::Failed) return;

			for (auto& entry : systemEntries_)
				if (entry.system->GetDebugGroup() == nullptr)
					entry.system->DebugRender();

			for (auto& g : groups_)
			{
				if (!g.show) continue;
				if (ImGui::Begin(g.name.c_str()))
				{
					const std::string tabBarId = "##group_" + g.name;
					if (ImGui::BeginTabBar(tabBarId.c_str()))
					{
						for (auto* sys : g.systems)
						{
							if (ImGui::BeginTabItem(sys->GetDebugTabLabel()))
							{
								sys->RenderContent();
								ImGui::EndTabItem();
							}
						}
						ImGui::EndTabBar();
					}
				}
				ImGui::End();
			}
		}
#endif
	}
}
