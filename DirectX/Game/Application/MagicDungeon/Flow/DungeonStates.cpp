#include "stdafx.h"
#include "DungeonStates.h"
#include "MagicDungeon/UI/MagicDungeonScreens.h"
#include "HID/Input.h"

namespace app
{
	namespace md
	{
		namespace
		{
			/** Loading で待つフレーム数(P0 の仮。実際の読み込みは P1 以降) */
			static constexpr int LOADING_WAIT_FRAME_COUNT = 5;

			/** スティック上下をカーソル移動として拾うしきい値 */
			static constexpr float STICK_EDGE = 0.5f;
		}


		/**
		 * タイトル
		 */
		void TitleState::OnUpdate(DungeonFlow& flow, const float /*dt*/)
		{
			if (!GameInput::Get().IsTriggered(GameAction::Confirm)) { return; }

			aq::ui::UIContext::Get().Screens().Replace(SCREEN_LOADING);
			flow.ChangeState(std::make_unique<LoadingState>());
		}


		/************************************/




		/**
		 * ローディング
		 */
		void LoadingState::OnEnter(DungeonFlow& /*flow*/)
		{
			frameCount_ = 0;
		}


		void LoadingState::OnUpdate(DungeonFlow& flow, const float /*dt*/)
		{
			// 画面を数フレーム見せるだけ。ワールドの作成は P1 以降でここに入る。
			if (++frameCount_ < LOADING_WAIT_FRAME_COUNT) { return; }

			aq::ui::UIContext::Get().Screens().Replace(SCREEN_HUD);
			flow.ChangeState(std::make_unique<InGameState>());
		}


		/************************************/




		/**
		 * インゲーム
		 */
		void InGameState::OnUpdate(DungeonFlow& flow, const float /*dt*/)
		{
			auto& screens = aq::ui::UIContext::Get().Screens();

			// P0 限定の仮実装: クリアは Confirm(Space / パッド A)。
			// ゲームオーバーはキー G の直読み(GameAction を設計外に増やさないため)。P1 以降で
			// DungeonResultComponent を読む実装に置き換えるときに、この直読みごと消す。
			if (GameInput::Get().IsTriggered(GameAction::Confirm)) {
				screens.Replace(SCREEN_CLEAR);
				flow.ChangeState(std::make_unique<ClearState>());
				return;
			}
			if (aq::hid::IsKeyTriggered(aq::hid::KeyBoardType::G)) {
				screens.Replace(SCREEN_GAMEOVER);
				flow.ChangeState(std::make_unique<GameOverState>());
			}
		}


		/************************************/




		/**
		 * クリアとゲームオーバー共通の選択
		 */
		void ResultMenuState::OnEnter(DungeonFlow& /*flow*/)
		{
			// 画面側も OnEnter で先頭の項目を選んだ見た目にする。
			cursor_     = 0;
			prevStickY_ = 0.0f;
		}


		void ResultMenuState::OnUpdate(DungeonFlow& flow, const float /*dt*/)
		{
			auto& input = GameInput::Get();

			// カーソル移動: W/S・D-Pad 上下のトリガ + 左スティック上下のエッジ検出(AquaDash のリザルトと同じ)。
			int move = 0;
			if (input.IsTriggered(GameAction::MoveBackward)) { move = +1; }
			if (input.IsTriggered(GameAction::MoveForward))  { move = -1; }

			const float stickY = input.GetStick(GameAction::Move).y;
			if (prevStickY_ < STICK_EDGE && stickY >= STICK_EDGE) {
				move = -1;   // 上入力
			} else if (prevStickY_ > -STICK_EDGE && stickY <= -STICK_EDGE) {
				move = +1;   // 下入力
			}
			prevStickY_ = stickY;

			auto& screens = aq::ui::UIContext::Get().Screens();

			if (move != 0) {
				cursor_ = (cursor_ + move + RESULT_MENU_COUNT) % RESULT_MENU_COUNT;
				// Top が結果画面でない(Replace の反映待ち)ときは dynamic_cast が null になるので何もしない。
				if (auto* screen = dynamic_cast<ResultMenuScreen*>(screens.Top())) {
					screen->SetCursor(cursor_);
				}
			}

			if (!GameInput::Get().IsTriggered(GameAction::Confirm)) { return; }

			if (cursor_ == MENU_RETRY) {
				// 「もう一度」: ローディングからやり直す(ワールドは作り直す方針。02 §2)。
				screens.Replace(SCREEN_LOADING);
				flow.ChangeState(std::make_unique<LoadingState>());
			} else {
				screens.Replace(SCREEN_TITLE);
				flow.ChangeState(std::make_unique<TitleState>());
			}
		}
	}
}
