#pragma once
#include <cstdint>
#include "Graphics/MaterialDef.h"
#include "Math/Vector.h"

namespace aq
{
	namespace graphics
	{
		constexpr uint32_t MaxPointLights       = 8;
		constexpr uint32_t MaxDirectionalLights = 4;

		// forward (Blinn-Phong) シェーダー用フラグ
		enum MaterialFlags : uint32_t
		{
			MatFlag_HasNormal     = 1u << 0,
			MatFlag_HasSpecular   = 1u << 1,
			MatFlag_HasEmissive   = 1u << 2,
			MatFlag_ReceiveShadow = 1u << 3,
			MatFlag_HasSplatMap   = 1u << 4,  // t0=splatmap, t1-t3=layers
			MatFlag_NoDecal       = 1u << 5,  // セットでデカール非対象 (既定 0 = 受ける)
			MatFlag_OccluderFade  = 1u << 6,  // 注目点とカメラの間にあるとき透かす (遮る物の透過設計.md)
			MatFlag_Toon          = 1u << 7,  // 直接光の陰を段に分ける (トゥーン設計.md)
			MatFlag_User0         = 1u << 16,
		};

		// PBR シェーダー用フラグ（MaterialFlags と同じビット位置を保持）
		enum PBRMaterialFlags : uint32_t
		{
			PBRFlag_HasNormal            = 1u << 0,
			PBRFlag_HasMetallicRoughness = 1u << 1,  // t2: R=metallic, G=roughness
			PBRFlag_HasEmissive          = 1u << 2,
			PBRFlag_ReceiveShadow        = 1u << 3,
			PBRFlag_HasSplatMap          = 1u << 4,  // Terrain 専用
			PBRFlag_NoDecal              = 1u << 5,  // セットでデカール非対象 (既定 0 = 受ける)
			PBRFlag_OccluderFade         = 1u << 6,  // 注目点とカメラの間にあるとき透かす (遮る物の透過設計.md)
			PBRFlag_Toon                 = 1u << 7,  // 直接光の陰を段に分ける (トゥーン設計.md)
		};

		// GPU レイアウト: HLSL LightingCB の各構造体と完全一致させる
		struct AmbientLight
		{
			math::Vector3 color     = { 0.1f, 0.1f, 0.1f };
			float         intensity = 1.0f;
		};

		struct DirectionalLight
		{
			math::Vector3 direction = { 0.0f, -1.0f, 0.0f };
			float         intensity = 1.0f;
			math::Vector3 color     = { 1.0f, 1.0f, 1.0f };
			float         pad       = 0.0f;
		};

		struct PointLight
		{
			math::Vector3 position  = {};
			float         range     = 10.0f;
			math::Vector3 color     = { 1.0f, 1.0f, 1.0f };
			float         intensity = 1.0f;
		};

		// sizeof が HLSL LightingCB と一致している必要がある
		struct LightingData
		{
			AmbientLight     ambient;
			DirectionalLight directionals[MaxDirectionalLights];
			uint32_t         directionalLightCount = 1;
			float            globalSpecularScale   = 1.0f;
			uint32_t         _pad0                 = 0;
			uint32_t         _pad1                 = 0;
			PointLight       pointLights[MaxPointLights];
			uint32_t         pointLightCount       = 0;
			math::Vector3    cameraPosition        = {};
			/** 遮る物の透過の注目点 (xyz = ワールド位置、w = 半径 [m])。遮る物の透過設計.md */
			math::Vector4    occluderFocus         = { 0.0f, 0.0f, 0.0f, 1.0f };
			/** 遮る物の透過の値 (x = 有効なら 1、y = minOpacity、z = edgeSoftness [m]、w = focusMargin [m]) */
			math::Vector4    occluderParams        = { 0.0f, 0.25f, 0.4f, 0.6f };
			/** トゥーンの段の値 (x = threshold、y = softness、z = shadowTone、w = detailMix)。トゥーン設計.md */
			math::Vector4    toonParams            = { 0.3f, 0.04f, 0.35f, 0.0f };
			/** トゥーンの金属のハイライト (x = hThreshold、y = hSoftness、z = intensity、w = whiteMix)。トゥーン設計.md §8 */
			math::Vector4    toonHighlight         = { 0.5f, 0.05f, 0.0f, 0.5f };
		};

		// float3 の cameraPosition が 16B 境界(432B)で終わるので、続く float4 は HLSL と同じ位置に置かれる
		static_assert(offsetof(LightingData, occluderFocus) == 432,
		              "LightingData layout mismatch: occluderFocus must be at offset 432");
		static_assert(offsetof(LightingData, occluderParams) == 448,
		              "LightingData layout mismatch: occluderParams must be at offset 448");
		static_assert(offsetof(LightingData, toonParams) == 464,
		              "LightingData layout mismatch: toonParams must be at offset 464");
		static_assert(offsetof(LightingData, toonHighlight) == 480,
		              "LightingData layout mismatch: toonHighlight must be at offset 480");
		static_assert(sizeof(LightingData) == 496,
		              "LightingData size mismatch with HLSL LightingCB");

		// sizeof が HLSL MaterialCB と一致している必要がある
		struct MaterialCBData
		{
			float         specularIntensity = 1.0f;
			float         gloss             = 0.5f;
			float         emissiveScale     = 1.0f;
			uint32_t      flags             = 0;
			math::Vector4 params[MATERIAL_PARAMETER_NUM] = {};
		};

		static_assert(offsetof(MaterialCBData, params) == 16,
		              "MaterialCBData layout mismatch: params must be at offset 16");
		static_assert(sizeof(MaterialCBData) == 16 + sizeof(math::Vector4) * MATERIAL_PARAMETER_NUM,
		              "MaterialCBData size mismatch with HLSL MaterialCB");

		// sizeof が HLSL PBRMaterialCB と一致している必要がある
		// roughness 移行メモ: 旧 gloss からの変換は roughness = 1.0f - gloss
		// SetShaderType() は SetModelPath() より前に呼ぶこと（ロード後の変更は再初期化されない）
		struct PBRMaterialCBData
		{
			float         metallic      = 0.0f;    // [0,1]: 0=誘電体, 1=金属
			float         roughness     = 0.5f;    // [0,1]: 0=鏡面, 1=粗面
			float         emissiveScale = 1.0f;
			uint32_t      flags         = 0;
			float         specular      = 0.5f;    // 誘電体 F0 スケール (0.5 → F0=0.04)
			float         dither        = 1.0f;    // [0,1]: 1=不透明, 0=透明（スクリーンスペース ディザで擬似半透明）
			float         _pad[2]       = {};
			math::Vector4 _extra[7]     = {};      // Phase 2: subsurface, anisotropic, sheen, clearcoat... / [PBR_SKELETAL_TINT_INDEX] は SkeletalMesh の色の重ね
		};

		/** _extra のうち、SkeletalMesh の色の重ね (SetTintColor) に使う添字 (HLSL の PBRMaterialCB.h と同じ値。スキンのモデルの色設計.md) */
		static constexpr uint32_t PBR_SKELETAL_TINT_INDEX = 6;

		/** _extra のうち、SkeletalMesh の流れる模様 (SetPatternParams / SetPatternOffset) に使う先頭の添字 ([3..5]。HLSL の PBRMaterialCB.h と同じ値) */
		static constexpr uint32_t PBR_SKELETAL_PATTERN_INDEX = 3;

		/** 同じ値を forward の MaterialCBData::params で読む先頭の添字 (params は CB の 16 バイト目、_extra は 32 バイト目から始まるので 1 つずれる) */
		static constexpr uint32_t SKELETAL_PATTERN_FORWARD_PARAM_INDEX = PBR_SKELETAL_PATTERN_INDEX + 1;

		static_assert(sizeof(PBRMaterialCBData) == sizeof(MaterialCBData),
		              "PBRMaterialCBData must match MaterialCBData size for GPU upload via memcpy");
	}
}
