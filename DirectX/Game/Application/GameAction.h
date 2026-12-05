#pragma once

namespace app
{
	enum class GameAction : uint32_t
	{
		MoveLeft,
		MoveRight,
		MoveForward,
		MoveBackward,
		Move,           // 左スティック
		Look,           // 右スティック
		LookLeft,       // ←キー
		LookRight,      // →キー
		LookUp,         // ↑キー（ピッチ増加）
		LookDown,       // ↓キー（ピッチ減少）

		Confirm,        // 決定（キーボード Space / パッド A）。タイトル→ロード開始などに使う

		// ── マジックダンジョン用（AquaDash は使わない。割り当ては 01_ゲームルール設計.md §1）──
		Attack,         // 物理攻撃（パッド X）
		CastMagic,      // 魔法を撃つ（パッド B）
		SlotPrev,       // 選択スロットを前へ（パッド LB）
		SlotNext,       // 選択スロットを次へ（パッド RB）
		Slot1,          // スロット 1 を直接指定（キーボード 1）
		Slot2,          // スロット 2 を直接指定（キーボード 2）
		Slot3,          // スロット 3 を直接指定（キーボード 3）
		Menu,           // 魔法メニューを開く / 閉じる（パッド Start）
	};
}
