#pragma once
#include <memory>
#include <vector>
#include "UI/UITypes.h"
#include "Math/Vector.h"

namespace aq
{
	namespace graphics { class IShaderResourceView; }

	namespace ui
	{
		// UI 頂点フォーマット
		struct UIVertex
		{
			math::Vector2 position; // NDC (-1 〜 +1)
			math::Vector2 uv;
			math::Vector4 color;    // per-vertex tint (アニメーション対応)
		};

		/**
		 * WaveGauge シェーダー用 CB パラメータ (UIWaveGauge.fx の WaveGaugeCB の中身。設計書 UI波ゲージ設計.md §3.3)
		 *
		 * 部品 (UIWaveGaugeComponent) の値を UIBatchRenderer が値で写し、描画スレッドはこれだけを読む。
		 * 地の色 (color) は頂点色として渡すのでここには無い。
		 */
		struct WaveGaugeParams
		{
			math::Vector4 glowColor   = { 1.f, 0.5f, 0.3f, 1.f };
			math::Vector4 trailColor  = { 1.f, 0.9f, 0.85f, 0.45f };
			float         fill        = 1.f;
			float         trail       = 0.f;
			float         time        = 0.f;
			float         aspect      = 1.f;   // 幅 / 高さ (px)。高さ 0 なら 1
			float         amplitude   = 0.12f;
			float         frequency   = 0.35f;
			float         speed       = 0.6f;
			float         streakWidth = 0.06f;
			float         corner      = 0.5f;
		};

		// 1描画単位 (UIBatchRenderer に Submit するデータ)
		struct UIRenderItem
		{
			std::shared_ptr<graphics::IShaderResourceView> texture;
			UIShaderType            shaderType    = UIShaderType::Standard;
			uint32_t                sortKey       = 0; // [canvasZ:8][siblingIdx:16][drawOrder:8]
			bool                    isTransparent = true;

			// CircleGauge 専用 (shaderType == CircleGauge の時のみ使用)
			float fillAmount = 1.f;
			float startAngle = 0.f;
			float clockwise  = 1.f;

			// SdfText 専用 (shaderType == SdfText の時のみ使用)
			SdfTextParams sdfText;

			// WaveGauge 専用 (shaderType == WaveGauge の時のみ使用)
			WaveGaugeParams waveGauge;

			std::vector<UIVertex>   vertices; // 通常: 4頂点, NineSlice: 16頂点
			std::vector<uint16_t>   indices;  // 通常: 6,  NineSlice: 54
		};

		// sortKey 生成ヘルパー
		inline uint32_t MakeUISortKey(uint8_t canvasZ, uint16_t siblingIdx, uint8_t drawOrder)
		{
			return (static_cast<uint32_t>(canvasZ)    << 24)
				 | (static_cast<uint32_t>(siblingIdx) <<  8)
				 |  static_cast<uint32_t>(drawOrder);
		}

	} // namespace ui
} // namespace aq
