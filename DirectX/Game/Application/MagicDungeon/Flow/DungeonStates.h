#pragma once
#include "MagicDungeon/Flow/DungeonFlow.h"


namespace app
{
	namespace md
	{
		/**
		 * タイトル。決定入力でローディングへ遷移する。
		 * 前のワールドを壊す処理(02 §8.3)は P1 でここに足す。
		 */
		class TitleState : public IDungeonState
		{
		public:
			const char* GetName() const override { return "Title"; }

			void OnUpdate(DungeonFlow& flow, const float dt) override;
		};




		/**
		 * ローディング。P0 では数フレーム待つだけ(データ JSON の読み込みとワールドの作成は P1 以降)。
		 * 待ったら InGame へ遷移する。
		 */
		class LoadingState : public IDungeonState
		{
		private:
			/** 待ったフレーム数 */
			int frameCount_ = 0;


		public:
			const char* GetName() const override { return "Loading"; }

			void OnEnter (DungeonFlow& flow)                 override;
			void OnUpdate(DungeonFlow& flow, const float dt) override;
		};




		/**
		 * インゲーム。P0 の仮仕様: Space(Confirm)でクリア、G でゲームオーバー。
		 * 結果の判定(DungeonResultComponent を読む)は P1 以降で置き換える。
		 */
		class InGameState : public IDungeonState
		{
		public:
			const char* GetName() const override { return "InGame"; }

			void OnUpdate(DungeonFlow& flow, const float dt) override;
		};




		/**
		 * クリアとゲームオーバーが共有する「もう一度 / タイトルへ」の選択。
		 * カーソルの上下と決定の処理を持ち、画面と状態名だけを派生側が決める。
		 */
		class ResultMenuState : public IDungeonState
		{
		private:
			/** 選択中の項目(MENU_RETRY / MENU_TITLE) */
			int   cursor_     = 0;
			float prevStickY_ = 0.0f;   // スティック上下のエッジ検出用


		public:
			void OnEnter (DungeonFlow& flow)                 override;
			void OnUpdate(DungeonFlow& flow, const float dt) override;
		};




		/**
		 * クリア。「もう一度」でローディングへ、「タイトルへ」でタイトルへ遷移する。
		 */
		class ClearState : public ResultMenuState
		{
		public:
			const char* GetName() const override { return "Clear"; }
		};




		/**
		 * ゲームオーバー。「もう一度」でローディングへ、「タイトルへ」でタイトルへ遷移する。
		 */
		class GameOverState : public ResultMenuState
		{
		public:
			const char* GetName() const override { return "GameOver"; }
		};
	}
}
