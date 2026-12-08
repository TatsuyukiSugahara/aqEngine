#pragma once
#include "Chunk.h"
#include <tuple>
#include <utility>
#include <vector>


namespace aq
{
	namespace ecs
	{
		class EntityManager;  // forward declaration


		// 対象 Component セットを持つ Chunk の軽量クエリビュー。
		// 対象 Chunk のインデックスは ForEach が iterationMutex_ のリードロックを取った後に求める
		// (GetView の時点では chunkList_ を読まない。ロック外で読むと CreateEntity 等の
		// chunkList_ 再確保と競合するため)。Chunk* ではなくインデックスで走査する。
		// ForEach 中に AddComponent / Destroy を呼んでも Chunk 構造は変わらない
		// （FlushCommands で反映）。
		template <typename... Components>
		class EntityView
		{
		public:
			explicit EntityView(EntityManager* manager)
				: manager_(manager)
			{
			}

			// ForEach の定義は EntityManager.h 末尾に置く（EntityManager の完全定義が必要）
			template <typename Func>
			void ForEach(Func&& func) const;

			/**
			 * 止まっているものを飛ばす走査(止めたい System が使う。ForEach は変えない)。
			 * 型: OR(Components の GroupBits) が停止マスクに当たれば走査ごと飛ばす。
			 * Chunk: entityGroupBits が当たれば Chunk ごと飛ばす。行: 個別のビットが当たる、または時限で止まっていれば飛ばす。
			 */
			template <typename Func>
			void ForEachActive(Func&& func) const;

			/**
			 * 描画停止(SetHiddenMask)に当たるものを飛ばす走査(描画の収集が使う)。判定は型・Chunk・行とも ForEachActive と同じ形。
			 * 時限(ヒットストップ)では隠れない。
			 */
			template <typename Func>
			void ForEachVisible(Func&& func) const;

		private:
			/** ForEach の共通実装。mask は飛ばすビット、useFreeze は時限の停止も見るか */
			template <typename Func>
			void ForEachFiltered(Func&& func, uint32_t mask, bool useFreeze) const;

		public:

			/** Components の GroupBits の OR(定数) */
			static constexpr GroupMask TypeGroupBits()
			{
				return (GroupMask(0) | ... | TypeInfo::Create<Components>().GetGroupBits());
			}

		private:
			EntityManager* manager_;
		};
	}
}
