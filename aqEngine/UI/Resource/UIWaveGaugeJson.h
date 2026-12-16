#pragma once
#include "Util/SimpleJson.h"

namespace aq
{
	namespace ui
	{
		class UIWaveGaugeComponent;

		/**
		 * 波ゲージの JSON (キー "waveGauge" の中身) と部品のフィールドの相互変換
		 *
		 * UIContext も GPU も要らない純粋な関数にして、ローダー (UIDocumentLoader) と
		 * シリアライザー (UIDocumentSerializer) の両方から使う (ReflectionTest の T19 が画面なしで試せるように)。
		 * テクスチャの読み込み (texturePath → texture) はここでは行わない (ローダーの責務)。
		 */

		/**
		 * JSON の値を部品のフィールドへ写す
		 *
		 * 省いたキーは部品の今の値 (新しい部品なら既定) のまま。texture は texturePath へ写す。
		 * streakWidth は UIWaveGaugeComponent::MIN_STREAK_WIDTH 未満を下限へ丸める。time は読まない (ゲームが書く)。
		 */
		void ReadWaveGaugeFields(const util::JsonValue& json, UIWaveGaugeComponent& gauge);

		/** 部品のフィールドを JSON にする (time は書かない。texturePath が空なら texture も書かない) */
		util::JsonValue WriteWaveGaugeFields(const UIWaveGaugeComponent& gauge);

	} // namespace ui
} // namespace aq
