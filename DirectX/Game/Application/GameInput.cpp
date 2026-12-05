#include "stdafx.h"
#include "GameInput.h"



namespace app
{
	GameInput* GameInput::sInstance_ = nullptr;


	void GameInput::Initialize()
	{
		if (!sInstance_) sInstance_ = new GameInput();
	}


	void GameInput::Finalize()
	{
		if (sInstance_) { delete sInstance_; sInstance_ = nullptr; }
	}


	GameInput::GameInput()
	{
		SetupMaps();
#if defined(AQ_PLATFORM_UWP)
		// Xbox(UWP)はキーボードが無いのでゲームパッドマップを既定にする
		// (左スティック=移動 / 右スティック=カメラ / D-Pad=移動)。
		UseGamepadMap();
#else
		UseKeyboardMap();
#endif
	}


	void GameInput::SetupMaps()
	{
		using namespace aq::hid;

		keyboardMap_.Bind(GameAction::MoveLeft,     BindKey(KeyBoardType::A));
		keyboardMap_.Bind(GameAction::MoveRight,    BindKey(KeyBoardType::D));
		keyboardMap_.Bind(GameAction::MoveForward,  BindKey(KeyBoardType::W));
		keyboardMap_.Bind(GameAction::MoveBackward, BindKey(KeyBoardType::S));
		keyboardMap_.Bind(GameAction::LookLeft,     BindKey(KeyBoardType::Left));
		keyboardMap_.Bind(GameAction::LookRight,    BindKey(KeyBoardType::Right));
		keyboardMap_.Bind(GameAction::LookUp,       BindKey(KeyBoardType::Up));
		keyboardMap_.Bind(GameAction::LookDown,     BindKey(KeyBoardType::Down));
		keyboardMap_.Bind(GameAction::Confirm,      BindKey(KeyBoardType::Space));
		// キーボードマップ使用時 (デスクトップ既定) でもパッド 0 を併用できるように、
		// スティックに加えてボタンも重ねて登録する (Bind は同一アクションへ複数積める)。
		// これが無いとデスクトップでは A ボタン (Confirm) が一度も効かない。
		keyboardMap_.Bind(GameAction::Confirm,      BindPad(PadButton::A));
		keyboardMap_.Bind(GameAction::MoveLeft,     BindPad(PadButton::DLeft));
		keyboardMap_.Bind(GameAction::MoveRight,    BindPad(PadButton::DRight));
		keyboardMap_.Bind(GameAction::MoveForward,  BindPad(PadButton::DUp));
		keyboardMap_.Bind(GameAction::MoveBackward, BindPad(PadButton::DDown));
		keyboardMap_.BindStick(GameAction::Move,    BindLStick());

		// マジックダンジョン用(01_ゲームルール設計.md §1)。
		// キーボードの J / K / Q / E / Tab は KeyBoardType に無く(エンジン側の HID 実装の拡張が要る)、
		// 未割り当てのまま。スロットの直接指定(1 / 2 / 3)は割り当てられる。
		keyboardMap_.Bind(GameAction::Slot1,        BindKey(KeyBoardType::Num1));
		keyboardMap_.Bind(GameAction::Slot2,        BindKey(KeyBoardType::Num2));
		keyboardMap_.Bind(GameAction::Slot3,        BindKey(KeyBoardType::Num3));
		keyboardMap_.Bind(GameAction::Attack,       BindPad(PadButton::X));
		keyboardMap_.Bind(GameAction::CastMagic,    BindPad(PadButton::B));
		keyboardMap_.Bind(GameAction::SlotPrev,     BindPad(PadButton::LB));
		keyboardMap_.Bind(GameAction::SlotNext,     BindPad(PadButton::RB));
		keyboardMap_.Bind(GameAction::Menu,         BindPad(PadButton::Start));

		gamepadMap_.Bind(GameAction::MoveLeft,     BindPad(PadButton::DLeft));
		gamepadMap_.Bind(GameAction::MoveRight,    BindPad(PadButton::DRight));
		gamepadMap_.Bind(GameAction::MoveForward,  BindPad(PadButton::DUp));
		gamepadMap_.Bind(GameAction::MoveBackward, BindPad(PadButton::DDown));
		gamepadMap_.Bind(GameAction::Confirm,      BindPad(PadButton::A));
		gamepadMap_.BindStick(GameAction::Move,    BindLStick());
		gamepadMap_.BindStick(GameAction::Look,    BindRStick());

		// マジックダンジョン用(キーボードが無い環境なのでパッドだけ)。
		gamepadMap_.Bind(GameAction::Attack,       BindPad(PadButton::X));
		gamepadMap_.Bind(GameAction::CastMagic,    BindPad(PadButton::B));
		gamepadMap_.Bind(GameAction::SlotPrev,     BindPad(PadButton::LB));
		gamepadMap_.Bind(GameAction::SlotNext,     BindPad(PadButton::RB));
		gamepadMap_.Bind(GameAction::Menu,         BindPad(PadButton::Start));
	}
}
