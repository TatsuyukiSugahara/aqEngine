#include "stdafx.h"
#include "DungeonFlow.h"
#include "MagicDungeon/Flow/DungeonStates.h"
#include "MagicDungeon/UI/MagicDungeonScreens.h"

namespace app
{
	namespace md
	{
		DungeonFlow::DungeonFlow()
		{
		}


		DungeonFlow::~DungeonFlow()
		{
		}


		void DungeonFlow::Initialize()
		{
			// 画面の登録。名前は他のゲームの画面(Title / Loading / AquaDash*)と衝突しないよう MD を付ける。
			auto& screens = aq::ui::UIContext::Get().Screens();
			screens.Register<TitleScreen>   (SCREEN_TITLE,    "Assets/MagicDungeon/UI/Title.screen.json");
			screens.Register<LoadingScreen> (SCREEN_LOADING,  "Assets/MagicDungeon/UI/Loading.screen.json");
			screens.Register<HudScreen>     (SCREEN_HUD,      "Assets/MagicDungeon/UI/Hud.screen.json");
			screens.Register<ClearScreen>   (SCREEN_CLEAR,    "Assets/MagicDungeon/UI/Clear.screen.json");
			screens.Register<GameOverScreen>(SCREEN_GAMEOVER, "Assets/MagicDungeon/UI/GameOver.screen.json");

			// 最初の状態はタイトル。画面は遷移元が Replace してから ChangeState する流儀なので、ここでも同じ順にする。
			screens.Replace(SCREEN_TITLE);
			current_ = std::make_unique<TitleState>();
			EnterState();
		}


		void DungeonFlow::Finalize()
		{
			pending_.reset();
			if (current_) {
				current_->OnExit(*this);
				current_.reset();
			}
		}


		void DungeonFlow::Update(const float dt)
		{
			// 保留中の遷移を境界で適用する(状態の OnUpdate 内から ChangeState しても安全)。
			if (pending_) {
				if (current_) { current_->OnExit(*this); }
				current_ = std::move(pending_);
				EnterState();
			}

			if (current_) { current_->OnUpdate(*this, dt); }
		}


		void DungeonFlow::ChangeState(std::unique_ptr<IDungeonState> next)
		{
			pending_ = std::move(next);
		}


		void DungeonFlow::EnterState()
		{
			if (!current_) { return; }

			// 自動確認(ログに状態名が順に出ること)に使う。書式は固定。
			aq::StartupMarkf("[md] state: %s", current_->GetName());
			current_->OnEnter(*this);
		}
	}
}
