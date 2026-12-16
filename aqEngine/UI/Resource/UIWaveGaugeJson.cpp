#include "aq.h"
#include "UIWaveGaugeJson.h"
#include "UI/Component/UIWaveGaugeComponent.h"
#include <algorithm>

namespace aq
{
	namespace ui
	{
		namespace
		{
			// [r, g, b, a] 配列を Vector4 に変換 (要素が足りなければ def)
			math::Vector4 ToVec4(const util::JsonValue& v, const math::Vector4& def)
			{
				if (!v.IsArray() || v.Size() < 4) return def;
				return { v[0].AsFloat(def.x), v[1].AsFloat(def.y),
				         v[2].AsFloat(def.z), v[3].AsFloat(def.w) };
			}


			util::JsonValue FromVec4(const math::Vector4& v)
			{
				util::JsonValue arr = util::JsonValue::MakeArray();
				arr.PushBack(util::JsonValue(static_cast<double>(v.x)));
				arr.PushBack(util::JsonValue(static_cast<double>(v.y)));
				arr.PushBack(util::JsonValue(static_cast<double>(v.z)));
				arr.PushBack(util::JsonValue(static_cast<double>(v.w)));
				return arr;
			}


			// キーがあれば float を読む (無ければ今の値のまま)
			void ReadFloat(const util::JsonValue& json, const char* key, float& value)
			{
				const util::JsonValue& v = json[key];
				if (!v.IsNull()) value = v.AsFloat(value);
			}


			// キーがあれば色を読む (無ければ今の値のまま)
			void ReadColor(const util::JsonValue& json, const char* key, math::Vector4& value)
			{
				const util::JsonValue& v = json[key];
				if (!v.IsNull()) value = ToVec4(v, value);
			}


			void WriteFloat(util::JsonValue& json, const char* key, const float value)
			{
				json.Set(key, util::JsonValue(static_cast<double>(value)));
			}

		} // anonymous namespace


		void ReadWaveGaugeFields(const util::JsonValue& json, UIWaveGaugeComponent& gauge)
		{
			if (!json["texture"].IsNull())
				gauge.texturePath = json["texture"].AsString();

			ReadColor(json, "color",      gauge.color);
			ReadColor(json, "glowColor",  gauge.glowColor);
			ReadColor(json, "trailColor", gauge.trailColor);

			ReadFloat(json, "fillAmount",    gauge.fillAmount);
			ReadFloat(json, "trailAmount",   gauge.trailAmount);
			ReadFloat(json, "waveAmplitude", gauge.waveAmplitude);
			ReadFloat(json, "waveFrequency", gauge.waveFrequency);
			ReadFloat(json, "flowSpeed",     gauge.flowSpeed);
			ReadFloat(json, "streakWidth",   gauge.streakWidth);
			ReadFloat(json, "cornerRadius",  gauge.cornerRadius);

			// 筋の太さは PS で割る数なので下限を設ける (PS でも同じ下限で丸める)
			gauge.streakWidth = std::max(gauge.streakWidth, UIWaveGaugeComponent::MIN_STREAK_WIDTH);
		}


		util::JsonValue WriteWaveGaugeFields(const UIWaveGaugeComponent& gauge)
		{
			util::JsonValue json = util::JsonValue::MakeObject();

			if (!gauge.texturePath.empty())
				json.Set("texture", util::JsonValue(gauge.texturePath));

			json.Set("color",      FromVec4(gauge.color));
			json.Set("glowColor",  FromVec4(gauge.glowColor));
			json.Set("trailColor", FromVec4(gauge.trailColor));

			WriteFloat(json, "fillAmount",    gauge.fillAmount);
			WriteFloat(json, "trailAmount",   gauge.trailAmount);
			WriteFloat(json, "waveAmplitude", gauge.waveAmplitude);
			WriteFloat(json, "waveFrequency", gauge.waveFrequency);
			WriteFloat(json, "flowSpeed",     gauge.flowSpeed);
			WriteFloat(json, "streakWidth",   gauge.streakWidth);
			WriteFloat(json, "cornerRadius",  gauge.cornerRadius);
			// time はゲームが毎フレーム書く値なので保存しない
			return json;
		}

	} // namespace ui
} // namespace aq
