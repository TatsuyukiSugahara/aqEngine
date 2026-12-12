#include "aq.h"
#include "LightManager.h"

namespace aq
{
	namespace graphics
	{
		namespace
		{
			static constexpr float OCCLUDER_MIN_RADIUS        = 0.05f;
			static constexpr float OCCLUDER_MIN_EDGE_SOFTNESS = 0.01f;
			static constexpr float TOON_MIN_SOFTNESS          = 0.001f;
			static constexpr float TOON_MAX_SOFTNESS          = 0.5f;
			static constexpr float TOON_MIN_HL_THRESHOLD      = 0.05f;
			static constexpr float TOON_MAX_HL_INTENSITY      = 16.0f;
		}


		LightManager* LightManager::sInstance_ = nullptr;


		LightManager::LightManager()
		{
			// デフォルトライト: 白色ディレクショナル + 薄いアンビエント
			data_.directionals[0].direction = { 0.0f, -1.0f, 0.5f };
			data_.directionals[0].color     = { 1.0f,  1.0f, 1.0f };
			data_.directionals[0].intensity = 1.0f;
			data_.directionalLightCount     = 1;
			data_.ambient.color             = { 0.1f,  0.1f, 0.1f };
			data_.ambient.intensity         = 1.0f;
			data_.globalSpecularScale       = 1.0f;
		}


		void LightManager::AddDirectionalLight(const math::Vector3& direction,
		                                        const math::Vector3& color,
		                                        float                intensity)
		{
			if (data_.directionalLightCount >= MaxDirectionalLights) return;
			auto& dl     = data_.directionals[data_.directionalLightCount++];
			dl.direction = direction;
			dl.color     = color;
			dl.intensity = intensity;
		}


		void LightManager::SetDirectionalLight(uint32_t             index,
		                                        const math::Vector3& direction,
		                                        const math::Vector3& color,
		                                        float                intensity)
		{
			if (index >= MaxDirectionalLights) return;
			auto& dl     = data_.directionals[index];
			dl.direction = direction;
			dl.color     = color;
			dl.intensity = intensity;
			if (index >= data_.directionalLightCount)
				data_.directionalLightCount = index + 1;
		}


		void LightManager::SetDirectionalLightCount(uint32_t count)
		{
			data_.directionalLightCount = std::min(count, MaxDirectionalLights);
		}


		void LightManager::AddPointLight(const math::Vector3& position,
		                                 const math::Vector3& color,
		                                 float                intensity,
		                                 float                range)
		{
			if (data_.pointLightCount >= MaxPointLights) return;
			auto& pl       = data_.pointLights[data_.pointLightCount++];
			pl.position  = position;
			pl.color     = color;
			pl.intensity = intensity;
			pl.range     = range;
		}


		void LightManager::SetPointLight(uint32_t             index,
		                                 const math::Vector3& position,
		                                 const math::Vector3& color,
		                                 float                intensity,
		                                 float                range)
		{
			if (index >= MaxPointLights) return;
			auto& pl       = data_.pointLights[index];
			pl.position  = position;
			pl.color     = color;
			pl.intensity = intensity;
			pl.range     = range;
			if (index >= data_.pointLightCount)
				data_.pointLightCount = index + 1;
		}


		void LightManager::SetOccluderFocus(const math::Vector3& focus, float radius)
		{
			if (!(radius >= OCCLUDER_MIN_RADIUS))   // NaN も丸める
			{
				aq::StartupMarkf("[LightManager] SetOccluderFocus: 半径 %f を %f に丸めました", radius, OCCLUDER_MIN_RADIUS);
				radius = OCCLUDER_MIN_RADIUS;
			}
			data_.occluderFocus     = math::Vector4(focus.x, focus.y, focus.z, radius);
			data_.occluderParams.x  = 1.0f;
		}


		void LightManager::SetOccluderParams(float minOpacity, float edgeSoftness, float focusMargin)
		{
			if (!(minOpacity >= 0.0f && minOpacity <= 1.0f))
			{
				const float clamped = (minOpacity > 1.0f) ? 1.0f : 0.0f;
				aq::StartupMarkf("[LightManager] SetOccluderParams: minOpacity %f を %f に丸めました", minOpacity, clamped);
				minOpacity = clamped;
			}
			if (!(edgeSoftness >= OCCLUDER_MIN_EDGE_SOFTNESS))
			{
				aq::StartupMarkf("[LightManager] SetOccluderParams: edgeSoftness %f を %f に丸めました", edgeSoftness, OCCLUDER_MIN_EDGE_SOFTNESS);
				edgeSoftness = OCCLUDER_MIN_EDGE_SOFTNESS;
			}
			if (!(focusMargin >= 0.0f))
			{
				aq::StartupMarkf("[LightManager] SetOccluderParams: focusMargin %f を 0 に丸めました", focusMargin);
				focusMargin = 0.0f;
			}
			data_.occluderParams.y = minOpacity;
			data_.occluderParams.z = edgeSoftness;
			data_.occluderParams.w = focusMargin;
		}


		void LightManager::SetToonParams(float threshold, float softness, float shadowTone)
		{
			if (!(threshold >= -1.0f && threshold <= 1.0f))   // NaN も丸める
			{
				const float clamped = (threshold > 1.0f) ? 1.0f : -1.0f;
				aq::StartupMarkf("[LightManager] SetToonParams: threshold %f を %f に丸めました", threshold, clamped);
				threshold = clamped;
			}
			if (!(softness >= TOON_MIN_SOFTNESS && softness <= TOON_MAX_SOFTNESS))
			{
				const float clamped = (softness > TOON_MAX_SOFTNESS) ? TOON_MAX_SOFTNESS : TOON_MIN_SOFTNESS;
				aq::StartupMarkf("[LightManager] SetToonParams: softness %f を %f に丸めました", softness, clamped);
				softness = clamped;
			}
			if (!(shadowTone >= 0.0f && shadowTone <= 1.0f))
			{
				const float clamped = (shadowTone > 1.0f) ? 1.0f : 0.0f;
				aq::StartupMarkf("[LightManager] SetToonParams: shadowTone %f を %f に丸めました", shadowTone, clamped);
				shadowTone = clamped;
			}
			data_.toonParams.x = threshold;
			data_.toonParams.y = softness;
			data_.toonParams.z = shadowTone;
		}


		void LightManager::SetToonDetail(float mix)
		{
			if (!(mix >= 0.0f && mix <= 1.0f))   // NaN も丸める
			{
				const float clamped = (mix > 1.0f) ? 1.0f : 0.0f;
				aq::StartupMarkf("[LightManager] SetToonDetail: mix %f を %f に丸めました", mix, clamped);
				mix = clamped;
			}
			data_.toonParams.w = mix;
		}


		void LightManager::SetToonHighlight(float threshold, float softness, float intensity, float whiteMix)
		{
			if (!(threshold >= TOON_MIN_HL_THRESHOLD && threshold <= 1.0f))   // NaN も丸める
			{
				const float clamped = (threshold > 1.0f) ? 1.0f : TOON_MIN_HL_THRESHOLD;
				aq::StartupMarkf("[LightManager] SetToonHighlight: threshold %f を %f に丸めました", threshold, clamped);
				threshold = clamped;
			}
			// softness の上限は、ハイライトが 0 の画素(hl = 0)で段が 0 になるように threshold 以下にする
			const float maxSoftness = (threshold < TOON_MAX_SOFTNESS) ? threshold : TOON_MAX_SOFTNESS;
			if (!(softness >= TOON_MIN_SOFTNESS && softness <= maxSoftness))
			{
				const float clamped = (softness > maxSoftness) ? maxSoftness : TOON_MIN_SOFTNESS;
				aq::StartupMarkf("[LightManager] SetToonHighlight: softness %f を %f に丸めました", softness, clamped);
				softness = clamped;
			}
			if (!(intensity >= 0.0f && intensity <= TOON_MAX_HL_INTENSITY))
			{
				const float clamped = (intensity > TOON_MAX_HL_INTENSITY) ? TOON_MAX_HL_INTENSITY : 0.0f;
				aq::StartupMarkf("[LightManager] SetToonHighlight: intensity %f を %f に丸めました", intensity, clamped);
				intensity = clamped;
			}
			if (!(whiteMix >= 0.0f && whiteMix <= 1.0f))
			{
				const float clamped = (whiteMix > 1.0f) ? 1.0f : 0.0f;
				aq::StartupMarkf("[LightManager] SetToonHighlight: whiteMix %f を %f に丸めました", whiteMix, clamped);
				whiteMix = clamped;
			}
			data_.toonHighlight.x = threshold;
			data_.toonHighlight.y = softness;
			data_.toonHighlight.z = intensity;
			data_.toonHighlight.w = whiteMix;
		}
	}
}
