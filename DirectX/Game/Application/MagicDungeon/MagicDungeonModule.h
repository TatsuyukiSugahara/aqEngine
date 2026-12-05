#pragma once
#include "aqEngine/Core/AppHost.h"
#include <memory>


namespace app
{
	namespace md
	{
		class DungeonFlow;


		/**
		 * マジックダンジョン本体のモジュール(起動引数 -app=MagicDungeon)。AppHost に所有されて動く。
		 * GameModule(AquaDash)を真似て作るが継承はしない。ミニマップ・輪郭線・BGM・AquaDash の System は持たない。
		 */
		class MagicDungeonModule : public aq::IAppModule
		{
		// ── メンバ変数 ──
		private:
			/** 状態機械。再生のたびに OnPlayBegin で作り直す */
			std::unique_ptr<DungeonFlow> flow_;


		// ── メンバ関数 ──
		public:
			// unique_ptr<DungeonFlow>(不完全型)のため、ctor/dtor は .cpp 側で定義する。
			MagicDungeonModule();
			~MagicDungeonModule();


		public:
			const char* GetName() const override { return "MagicDungeon"; }


		protected:
			bool OnInitialize(aq::AppHost& host) override;
			void OnPlayBegin() override;
			void OnPlayEnd() override;
			void OnFinalize() override;
			void OnUpdate() override;
			void OnRegister() override;
		};
	}
}
