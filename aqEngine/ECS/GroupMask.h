#pragma once
#include <cstdint>
#include <initializer_list>


namespace aq
{
	namespace ecs
	{
		/** グループビット(意味はアプリが決める。エンジンは予約ビットを持たない) */
		using GroupMask = uint32_t;


		/** GroupBit の範囲外の呼び出し先(定数式の中で呼ぶとコンパイルエラーになる。わざと constexpr にしない) */
		inline void GroupBitOutOfRange() {}


		/**
		 * index 番目のビット(1u << index)。index が 32 以上なら、定数式の中でコンパイルエラーになる。
		 */
		constexpr GroupMask GroupBit(const uint32_t index)
		{
			if (index >= 32) {
				GroupBitOutOfRange();
				return 0;
			}
			return 1u << index;
		}


		/**
		 * 並べたビットがどれも 1 ビットだけで、互いに重ならないかを確かめる(static_assert に渡す)
		 */
		constexpr bool GroupMasksAreUnique(const std::initializer_list<GroupMask> masks)
		{
			GroupMask used = 0;
			for (const GroupMask m : masks) {
				if (m == 0 || (m & (m - 1)) != 0) return false; // 0 個または 2 個以上のビット
				if ((used & m) != 0) return false;
				used |= m;
			}
			return true;
		}


		/**
		 * ビット番号の名前(デバッグ表示用。登録しなくても動く)
		 */
		class GroupRegistry
		{
		public:
			static constexpr uint32_t BIT_COUNT = 32;

			/** ビット番号 index に名前を付ける(文字列は呼び出し側が寿命を保つ。リテラルを渡す) */
			static void SetName(const uint32_t index, const char* name)
			{
				if (index < BIT_COUNT) Names()[index] = name;
			}

			/** 名前を取得する(未登録・範囲外は nullptr) */
			static const char* GetName(const uint32_t index)
			{
				return (index < BIT_COUNT) ? Names()[index] : nullptr;
			}

		private:
			static const char** Names()
			{
				static const char* names[BIT_COUNT] = {};
				return names;
			}
		};
	}
}
