#pragma once
#include "UI/Screen/UIScreen.h"


namespace app
{
	namespace md
	{
		/**
		 * 画面の登録名。他のゲームの画面(Title / Loading / AquaDash*)と衝突しないよう MD を付ける。
		 * 対応するレイアウトは Assets/MagicDungeon/UI/ 以下(04 §1)。
		 */
		static constexpr const char* SCREEN_TITLE    = "MDTitle";
		static constexpr const char* SCREEN_LOADING  = "MDLoading";
		static constexpr const char* SCREEN_HUD      = "MDHud";
		static constexpr const char* SCREEN_CLEAR    = "MDClear";
		static constexpr const char* SCREEN_GAMEOVER = "MDGameOver";

		/** 結果画面のメニュー項目(表示順と一致させる) */
		static constexpr int MENU_RETRY        = 0;   // もう一度(ローディングへ)
		static constexpr int MENU_TITLE        = 1;   // タイトルへ
		static constexpr int RESULT_MENU_COUNT = 2;


		/**
		 * タイトル画面。P0 は文字だけの仮画面で、動きは持たない
		 */
		class TitleScreen : public aq::ui::UIScreen
		{
		};




		/**
		 * ローディング画面。P0 は文字だけの仮画面で、動きは持たない
		 */
		class LoadingScreen : public aq::ui::UIScreen
		{
		};




		/**
		 * インゲームの画面。P0 は仮の操作説明だけを出す(HUD 本体は P2 以降。04 §2)
		 */
		class HudScreen : public aq::ui::UIScreen
		{
		};




		/**
		 * クリアとゲームオーバーが共有する「もう一度 / タイトルへ」のメニュー画面の基底。
		 * 項目の名前は MenuRetry / MenuTitle(レイアウト JSON の UIObject 名)
		 */
		class ResultMenuScreen : public aq::ui::UIScreen
		{
		// ── メンバ変数 ──
		private:
			/** 項目のテキスト(名前解決は OnEnter で一度だけ行いキャッシュ) */
			aq::ui::UIObject* items_[RESULT_MENU_COUNT] = {};


		// ── メンバ関数 ──
		public:
			void OnEnter() override;

			/** 選択中の項目を強調する */
			void SetCursor(const int index);
		};




		/**
		 * クリア画面
		 */
		class ClearScreen : public ResultMenuScreen
		{
		};




		/**
		 * ゲームオーバー画面
		 */
		class GameOverScreen : public ResultMenuScreen
		{
		};
	}
}
