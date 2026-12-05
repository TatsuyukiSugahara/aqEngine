#pragma once
#ifdef AQ_DEBUG_IMGUI
#include "ECS/FieldAttr.h"
#include "Resource/AssetManifest.h"
#include <imgui/imgui.h>
#include <cstring>
#include <string>


namespace aq
{
	namespace editor
	{
		/** アセットのドラッグの荷物の種類名(エディタ全体設計 7.10 節 2.) */
		static constexpr const char* ASSET_DRAG_PAYLOAD = "AQ_ASSET";




		/**
		 * アセットのドラッグの荷物。
		 * ImGui が写しを持つので固定長にする。path は Assets/... の '/' 区切りで、NUL で終わる。
		 * guid はアセットの GUID(小文字の 16 進 32 文字 + NUL)。GUID が無いアセットは空(設計書/エディタ/E13_アセットGUID.md 4.)
		 */
		struct AssetDragPayload
		{
			/** 荷物のパスの容量(NUL を含む)。fieldwidget::DrawString の入力の長さと同じ */
			static constexpr size_t PATH_CAPACITY = 512;
			/** 荷物の GUID の容量(GUID の 32 文字 + NUL) */
			static constexpr size_t GUID_CAPACITY = 33;

			ecs::AssetKind kind = ecs::AssetKind::None;
			char           path[PATH_CAPACITY] = {};
			char           guid[GUID_CAPACITY] = {};
		};




		/**
		 * 荷物を置く。BeginDragDropSource の中で呼ぶ。
		 * 種類が None、またはパスが容量に入らない(NUL を除いて PATH_CAPACITY - 1 バイト超)なら置かずに false。
		 * guid が空か GUID の形でなければ、GUID は付けずにパスだけを置く
		 */
		inline bool SetAssetDragPayload(const ecs::AssetKind kind, const std::string& path, const std::string& guid = std::string())
		{
			if (kind == ecs::AssetKind::None) return false;
			if (path.empty() || path.size() >= AssetDragPayload::PATH_CAPACITY) return false;

			AssetDragPayload payload;
			payload.kind = kind;
			std::memcpy(payload.path, path.c_str(), path.size() + 1);
			if (aq::res::IsAssetGuid(guid)) {
				// IsAssetGuid が真なら 32 文字なので GUID_CAPACITY に NUL ごと入る
				std::memcpy(payload.guid, guid.c_str(), guid.size() + 1);
			}
			ImGui::SetDragDropPayload(ASSET_DRAG_PAYLOAD, &payload, sizeof(payload));
			return true;
		}


		/**
		 * 今ドラッグ中の荷物が accept の種類のアセットか(受けずに覗くだけ)。accept が None なら常に false
		 */
		inline bool PeekAssetDragPayload(const ecs::AssetKind accept)
		{
			if (accept == ecs::AssetKind::None) return false;

			const ImGuiPayload* peek = ImGui::GetDragDropPayload();
			if (peek == nullptr || !peek->IsDataType(ASSET_DRAG_PAYLOAD)) return false;
			if (peek->DataSize != static_cast<int>(sizeof(AssetDragPayload))) return false;

			const AssetDragPayload* payload = static_cast<const AssetDragPayload*>(peek->Data);
			return payload->kind == accept;
		}


		/**
		 * 荷物を受ける。BeginDragDropTarget の中で呼ぶ。
		 * 種類が accept と違う荷物には AcceptDragDropPayload を呼ばない(受けられない所を光らせない)。
		 * ドロップされたフレームだけ outPath にパスを入れて true
		 */
		inline bool AcceptAssetDragPayload(const ecs::AssetKind accept, std::string& outPath)
		{
			if (!PeekAssetDragPayload(accept)) return false;

			const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(ASSET_DRAG_PAYLOAD);
			if (payload == nullptr) return false;

			const AssetDragPayload* data = static_cast<const AssetDragPayload*>(payload->Data);
			// 念のため容量の中で NUL を探して終わりにする
			outPath.assign(data->path, strnlen(data->path, AssetDragPayload::PATH_CAPACITY));
			return true;
		}


		/**
		 * 荷物を受ける(GUID も受け取る版)。BeginDragDropTarget の中で呼ぶ。
		 * ドロップされたフレームだけ outPath にパス、outGuid に GUID を入れて true。
		 * 荷物に GUID が無い(か GUID の形でない)ときは outGuid を空にする
		 */
		inline bool AcceptAssetDragPayload(const ecs::AssetKind accept, std::string& outPath, std::string& outGuid)
		{
			if (!PeekAssetDragPayload(accept)) return false;

			const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(ASSET_DRAG_PAYLOAD);
			if (payload == nullptr) return false;

			const AssetDragPayload* data = static_cast<const AssetDragPayload*>(payload->Data);
			// 念のため容量の中で NUL を探して終わりにする
			outPath.assign(data->path, strnlen(data->path, AssetDragPayload::PATH_CAPACITY));
			outGuid.assign(data->guid, strnlen(data->guid, AssetDragPayload::GUID_CAPACITY));
			if (!aq::res::IsAssetGuid(outGuid)) {
				outGuid.clear();
			}
			return true;
		}
	}
}
#endif
