#include "stdafx.h"
#include "MagicDungeonScreens.h"
#include "UI/UIObject.h"
#include "UI/Component/UITextComponent.h"

namespace app
{
	namespace md
	{
		/**
		 * クリアとゲームオーバー共通のメニュー画面
		 */
		void ResultMenuScreen::OnEnter()
		{
			items_[MENU_RETRY] = Resolve(FindHandle("MenuRetry"));
			items_[MENU_TITLE] = Resolve(FindHandle("MenuTitle"));

			// 入場時は先頭(もう一度)を選んだ見た目にする。
			SetCursor(MENU_RETRY);
		}


		void ResultMenuScreen::SetCursor(const int index)
		{
			for (int i = 0; i < RESULT_MENU_COUNT; ++i) {
				if (!items_[i]) { continue; }
				auto* text = items_[i]->GetComponent<aq::ui::UITextComponent>();
				if (!text) { continue; }

				if (i == index) {
					text->color = { 1.0f, 1.0f, 1.0f, 1.0f };
					text->scale = 1.15f;
				} else {
					text->color = { 0.6f, 0.6f, 0.6f, 0.45f };
					text->scale = 1.0f;
				}
			}
		}
	}
}
