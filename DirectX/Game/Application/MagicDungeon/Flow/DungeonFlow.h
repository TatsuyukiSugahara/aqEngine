#pragma once
#include <memory>


namespace app
{
	namespace md
	{
		class DungeonFlow;


		/**
		 * マジックダンジョンの状態の基底。1 状態 1 クラスで表現する。
		 * 状態を増やすときは、このクラスを継承した状態を足すだけでよい(中央の switch を編集しない)。
		 * AquaDash の IGameState と同じ流儀で、md 用に別に定義している。
		 */
		class IDungeonState
		{
		public:
			virtual ~IDungeonState() = default;

			/** 状態の名前。入るたびにログへ出す */
			virtual const char* GetName() const = 0;

			virtual void OnEnter (DungeonFlow& /*flow*/)                    {}
			virtual void OnUpdate(DungeonFlow& /*flow*/, const float /*dt*/) {}
			virtual void OnExit  (DungeonFlow& /*flow*/)                    {}
		};




		/**
		 * マジックダンジョンの最上位進行。状態オブジェクト(IDungeonState 派生)を 1 つ保持して駆動する状態機械。
		 * AquaDash の GameFlow と違いシングルトンにせず、MagicDungeonModule が所有する。
		 * ダンジョンのワールドの持ち主になるのは P1 以降(02 §8)。
		 */
		class DungeonFlow
		{
		// ── メンバ変数 ──
		private:
			/** 状態関連 */
			std::unique_ptr<IDungeonState> current_;
			std::unique_ptr<IDungeonState> pending_;   // 次状態 (Update 境界で適用し、更新中の自己破棄を避ける)


		// ── メンバ関数 ──
		public:
			DungeonFlow();
			~DungeonFlow();


		public:
			/** UI 画面の登録 + 初期状態(タイトル)の開始。生成の後に一度呼ぶ */
			void Initialize();

			/** Initialize の対。現在の状態を終えて破棄する */
			void Finalize();

			void Update(const float dt);

			/** 状態遷移。次の Update 境界で current_ を差し替える (状態の OnUpdate 内から安全に呼べる) */
			void ChangeState(std::unique_ptr<IDungeonState> next);


		private:
			/** 状態に入る。ログを出してから OnEnter を呼ぶ */
			void EnterState();
		};
	}
}
