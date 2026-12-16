#pragma once
#include <memory>
#include <string>
#include "IUIComponent.h"
#include "Math/Vector.h"

namespace aq
{
	namespace graphics { class IShaderResourceView; }

	namespace ui
	{
		/**
		 * 波ゲージコンポーネント
		 *
		 * 横棒のゲージの中身を、ピクセルシェーダ (UIWaveGauge.fx) で「波打って流れる液体」として描く。
		 * 塗りの割合はクワッドを縮めず PS で切る (UV を縮めると波も縮むため)。
		 * 時間 (time) はエンジンの UI が時計を持たないので、ゲームが毎フレーム書く (設計書 UI波ゲージ設計.md §2.1 / §3.1)。
		 */
		class UIWaveGaugeComponent : public IUIComponent
		{
		public:
			/** streakWidth の下限 (読み込みと PS の両方で丸める。0 で割らないため) */
			static constexpr float MIN_STREAK_WIDTH = 0.005f;


		public:
			/** 形の抜き (アルファだけ使う)。texturePath が保存・編集用の正本。ゲームコードが texture を直接差し替えても自動更新されない */
			std::string                                     texturePath;
			std::shared_ptr<graphics::IShaderResourceView>  texture;

			/** 色 */
			math::Vector4 color      = { 0.5f, 0.05f, 0.05f, 1.f };  // 液体の地の色 (頂点色)。a は全体 (遅れて減る分も含む) の不透明度
			math::Vector4 glowColor  = { 1.f, 0.5f, 0.3f, 1.f };     // 流れる光の筋の色 (地に足す)。a は筋の強さ
			math::Vector4 trailColor = { 1.f, 0.9f, 0.85f, 0.45f };  // 遅れて減る分の色

			/** 塗り */
			float fillAmount  = 1.f;  // 0〜1。左からの塗りの割合
			float trailAmount = 0.f;  // 0〜1。fillAmount より大きいときだけ、その間を trailColor で塗る

			/** 時間 (秒。JSON には書かない。ゲームが毎フレーム書く) */
			float time = 0.f;

			/** 波と筋 (長さはどれも高さに対する割合) */
			float waveAmplitude = 0.12f;  // 筋の上下の振れ幅
			float waveFrequency = 0.35f;  // 高さ 1 つ分の長さあたりの山の数
			float flowSpeed     = 0.6f;   // 筋が流れる速さ (高さ 1 つ分の長さ / 秒)
			float streakWidth   = 0.06f;  // 筋の太さ。MIN_STREAK_WIDTH 未満は MIN_STREAK_WIDTH にする
			float cornerRadius  = 0.5f;   // 両端の丸みの半径 (0 で四角、0.5 で半円)
		};

	} // namespace ui
} // namespace aq
