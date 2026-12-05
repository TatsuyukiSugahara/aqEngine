#pragma once
#include "ComponentRegistry.h"
#include "JsonFieldVisitor.h"
#include "AssetRefRemapVisitor.h"
#ifdef AQ_DEBUG_IMGUI
#include "ImGuiFieldVisitor.h"       // drawInspectorPtr 専用
#include "ImGuiEditEventVisitor.h"   // drawEditPtr 専用
#endif


namespace aq
{
	namespace ecs
	{
		/**
		 * Reflect 化済みコンポーネント T に、型消去 void* 版の serialize / deserialize / drawInspector / drawEdit / remapAssetRefs を一括で設定する
		 *
		 * Prefab エディタ(Prefab設計 6.2 / 6.3 節)、エディタのインスペクター(エディタ全体設計 6.4 節 4)、
		 * アセットの参照の移行(設計書/エディタ/E13_アセットGUID.md 4.)で使う。Reflect を単一の真実として共有する。
		 * エンジンのコア(ComponentRegistry.cpp)と Level(LevelComponentRegistry.cpp)の両方から使うためヘッダに置く。
		 * ImGui の Visitor を読むので、ComponentRegistry.h からは分けている(登録する .cpp だけが include する)
		 */
		template <typename T>
		void FillReflectPtrFns(ComponentMeta& meta)
		{
			meta.serializePtr = [](void* p, util::JsonValue& out)
			{
				JsonWriteVisitor visitor;
				static_cast<T*>(p)->Reflect(visitor);
				out = std::move(visitor.obj);
			};
			meta.deserializePtr = [](void* p, const util::JsonValue& in)
			{
				JsonReadVisitor visitor(in);
				static_cast<T*>(p)->Reflect(visitor);
			};
			meta.remapAssetRefsPtr = [](void* p, const AssetRefRemapFn& remap) -> bool
			{
				AssetRefRemapVisitor visitor(remap);
				static_cast<T*>(p)->Reflect(visitor);
				return visitor.changed;
			};
#ifdef AQ_DEBUG_IMGUI
			meta.drawInspectorPtr = [](void* p)
			{
				ImGuiFieldVisitor visitor;
				static_cast<T*>(p)->Reflect(visitor);
			};
			meta.drawEditPtr = [](void* p, std::vector<FieldEditEvent>& out, std::vector<FieldItemRect>* outRects)
			{
				ImGuiEditEventVisitor visitor;
				// 矩形は要るときだけ記録する(nullptr なら今までと同じ)
				visitor.recordItemRects = (outRects != nullptr);
				static_cast<T*>(p)->Reflect(visitor);
				for (FieldEditEvent& ev : visitor.events) {
					out.push_back(std::move(ev));
				}
				if (outRects) {
					for (FieldItemRect& rect : visitor.itemRects) {
						outRects->push_back(std::move(rect));
					}
				}
			};
#endif
		}
	}
}
