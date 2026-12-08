// ECS グループ制御(設計書/ECSグループ制御設計.md)の検査ツール。画面も Engine も作らない。
//
//   ECSGroupTest
//
// エンティティのビット(コンポーネントの EntityGroupBits)・型のビット(GroupBits)・個別のビットで
// ForeachActive が止まること、ForeachVisible が描画停止だけを見ること、1 体 / グループの時限(ヒットストップ)、
// 破棄・スロット再利用でビットと時限が残らないこと、System 自体の停止(SystemBase::GetGroupBits)を試す。
// すべて通れば 0、失敗があれば失敗の数を終了コードにして返す。
#include "aq.h"
#include <cstdio>


using namespace aq::ecs;

namespace
{
	constexpr GroupMask PLAYER = GroupBit(0);
	constexpr GroupMask ENEMY  = GroupBit(1);
	constexpr GroupMask AI     = GroupBit(8);
	static_assert(GroupMasksAreUnique({ PLAYER, ENEMY, AI }), "グループのビットが重なっている");
	static_assert(!GroupMasksAreUnique({ PLAYER, PLAYER }), "重なりを検出できていない");
	static_assert(!GroupMasksAreUnique({ PLAYER | ENEMY }), "2 ビットを検出できていない");

	struct EnemyComponent : public IComponent
	{
		ecsComponent(EnemyComponent);
		static constexpr GroupMask EntityGroupBits = ENEMY;
		int32_t hp = 0;
	};

	struct AiComponent : public IComponent
	{
		ecsComponent(AiComponent);
		static constexpr GroupMask GroupBits = AI;
		int32_t count = 0;
	};

	struct PlainComponent : public IComponent
	{
		ecsComponent(PlainComponent);
		int32_t value = 0;
	};

	/** AI のビットを持つ System(止まると Update が呼ばれない)。回数を数える */
	class AiSystem : public SystemBase
	{
	public:
		static inline int32_t updateCount = 0;
		void Update() override { ++updateCount; }
		GroupMask GetGroupBits() const override { return AI; }
	};

	/** ビットを持たない System(どのマスクでも止まらない) */
	class FreeSystem : public SystemBase
	{
	public:
		static inline int32_t updateCount = 0;
		void Update() override { ++updateCount; }
	};

	int32_t g_failures = 0;

#define CHECK(cond) do { if (!(cond)) { std::printf("  FAIL (line %d): %s\n", __LINE__, #cond); ++g_failures; } } while (0)

	template <typename... Cs>
	int32_t CountActive()
	{
		int32_t n = 0;
		ForeachActive<Cs...>([&n](Entity, auto*...) { ++n; });
		return n;
	}

	template <typename... Cs>
	int32_t CountVisible()
	{
		int32_t n = 0;
		ForeachVisible<Cs...>([&n](Entity, auto*...) { ++n; });
		return n;
	}

	template <typename... Cs>
	int32_t CountAll()
	{
		int32_t n = 0;
		Foreach<Cs...>([&n](Entity, auto*...) { ++n; });
		return n;
	}
}


int main()
{
	// System の Update はスレッドプールで走るので、EntityContext より先に作る(無いと最初の Update で落ちる)
	aq::util::ThreadPool::Initialize(2);
	EntityContext::Initialize();
	EntityContext& ctx = EntityContext::Get();
	ctx.AddSystem<AiSystem>();
	ctx.AddSystem<FreeSystem>();
	CHECK(ctx.FinalizeRegistration());

	Entity e1 = ctx.CreateEntity<EnemyComponent, AiComponent>();
	Entity e2 = ctx.CreateEntity<PlainComponent>();
	Entity e3 = ctx.CreateEntity<EnemyComponent, PlainComponent>();
	ctx.UpdateWithDeltaTime(0.016f);

	std::printf("T1 宣言と自動のビット\n");
	CHECK(e1.GetGroupBits() == ENEMY);
	CHECK(e2.GetGroupBits() == 0);
	CHECK(CountActive<EnemyComponent>() == 2);
	CHECK(CountActive<PlainComponent>() == 2);

	std::printf("T2 エンティティのビットで止める(ForEach は変わらない)\n");
	ctx.PauseGroups(ENEMY);
	ctx.UpdateWithDeltaTime(0.016f);
	CHECK(CountActive<EnemyComponent>() == 0);
	CHECK(CountActive<PlainComponent>() == 1);   // e3 は EnemyComponent を持つので止まる
	CHECK(CountVisible<PlainComponent>() == 2);  // 止めても描画は続く
	CHECK(CountAll<EnemyComponent>() == 2);
	ctx.ResumeGroups(ENEMY);

	std::printf("T3 型のビット(AI を走査する側だけが止まる)\n");
	ctx.PauseGroups(AI);
	ctx.UpdateWithDeltaTime(0.016f);
	CHECK(CountActive<AiComponent>() == 0);
	CHECK(CountActive<EnemyComponent>() == 2);
	ctx.ResumeGroups(AI);

	std::printf("T4 個別のビットと、ビット 0 は止まらない\n");
	e2.SetGroupBits(PLAYER);
	CHECK(e2.GetGroupBits() == PLAYER);
	ctx.PauseGroups(PLAYER);
	ctx.UpdateWithDeltaTime(0.016f);
	CHECK(CountActive<PlainComponent>() == 1);
	ctx.ResumeGroups(PLAYER);
	e2.SetGroupBits(0);
	ctx.SetPausedMask(0xffffffffu);
	ctx.UpdateWithDeltaTime(0.016f);
	CHECK(CountActive<PlainComponent>() == 1);   // e2(ビット 0)だけ動く。e3 は ENEMY で止まる
	ctx.SetPausedMask(0);
	ctx.UpdateWithDeltaTime(0.0f);               // 停止マスクは次のフレームの先頭で確定する

	std::printf("T5 描画停止(止める・隠すは独立)\n");
	ctx.SetHiddenMask(ENEMY);
	CHECK(CountVisible<EnemyComponent>() == 0);
	CHECK(CountVisible<PlainComponent>() == 1);
	CHECK(CountActive<EnemyComponent>() == 2);
	ctx.SetHiddenMask(0);

	std::printf("T6 1 体の時限(長い方を取る。切れると戻る)\n");
	e1.RequestFreeze(0.05f);
	e1.RequestFreeze(0.10f);
	e1.RequestFreeze(0.02f);
	ctx.UpdateWithDeltaTime(0.0f);               // 反映(遅延コマンドを Flush)
	CHECK(ctx.IsFrozen(e1.GetID()));
	CHECK(ctx.IsFrozen(e1.GetHandle()));         // ハンドル版も同じ
	ctx.UpdateWithDeltaTime(0.03f);
	CHECK(CountActive<EnemyComponent>() == 1);
	ctx.UpdateWithDeltaTime(0.08f);              // 合計 0.11 > 0.10
	CHECK(!ctx.IsFrozen(e1.GetID()));
	CHECK(CountActive<EnemyComponent>() == 2);

	std::printf("T7 グループの時限(System も止まる)\n");
	ctx.RequestFreezeGroups(AI, 0.05f);
	ctx.RequestFreezeGroups(AI, 0.10f);
	ctx.UpdateWithDeltaTime(0.0f);               // 反映
	AiSystem::updateCount = 0;
	FreeSystem::updateCount = 0;
	ctx.UpdateWithDeltaTime(0.01f);
	CHECK(AiSystem::updateCount == 0);
	CHECK(FreeSystem::updateCount == 1);
	CHECK(CountActive<AiComponent>() == 0);
	ctx.UpdateWithDeltaTime(0.2f);               // 切れる
	CHECK(AiSystem::updateCount == 1);           // 切れたフレームから動く
	CHECK(CountActive<AiComponent>() == 1);

	std::printf("T8 System 自体の停止(常時のマスク。外すと戻る)\n");
	ctx.PauseGroups(AI);
	AiSystem::updateCount = 0;
	FreeSystem::updateCount = 0;
	ctx.UpdateWithDeltaTime(0.016f);
	ctx.UpdateWithDeltaTime(0.016f);
	CHECK(AiSystem::updateCount == 0);
	CHECK(FreeSystem::updateCount == 2);
	ctx.ResumeGroups(AI);
	ctx.UpdateWithDeltaTime(0.016f);
	CHECK(AiSystem::updateCount == 1);
	ctx.SetHiddenMask(AI);                       // 描画停止は System に効かない
	ctx.UpdateWithDeltaTime(0.016f);
	CHECK(AiSystem::updateCount == 2);
	ctx.SetHiddenMask(0);

	std::printf("T9 破棄・スロット再利用でビットと時限が残らない\n");
	e1.SetGroupBits(PLAYER);
	e1.RequestFreeze(1.0f);
	ctx.UpdateWithDeltaTime(0.0f);
	const EntityHandle oldHandle = e1.GetHandle();
	e1.Destroy();
	ctx.UpdateWithDeltaTime(0.0f);
	Entity e4 = ctx.CreateEntity<PlainComponent>();
	CHECK(e4.GetID() == oldHandle.id);           // スロットを再利用した
	CHECK(!ctx.IsFrozen(oldHandle));             // 古いハンドルは世代が違うので false
	CHECK(e4.GetGroupBits() == 0);
	CHECK(!ctx.IsFrozen(e4.GetID()));
	ctx.RequestFreezeEntity(oldHandle, 1.0f);    // 古いハンドルには効かない
	ctx.UpdateWithDeltaTime(0.0f);
	CHECK(!ctx.IsFrozen(e4.GetID()));

	std::printf("T10 AddComponent / RemoveComponent に自動のビットが追従する\n");
	Entity e5 = ctx.CreateEntity<PlainComponent>();
	CHECK(e5.GetGroupBits() == 0);
	ctx.AddComponent<EnemyComponent>(e5.GetHandle());
	ctx.UpdateWithDeltaTime(0.0f);
	CHECK(e5.GetGroupBits() == ENEMY);
	ctx.RemoveComponent<EnemyComponent>(e5.GetHandle());
	ctx.UpdateWithDeltaTime(0.0f);
	CHECK(e5.GetGroupBits() == 0);

	EntityContext::Finalize();
	aq::util::ThreadPool::Finalize();
	if (g_failures == 0) { std::printf("OK\n"); }
	else                 { std::printf("NG: %d 件失敗\n", g_failures); }
	return g_failures;
}
