#include "aq.h"
#include "LightingDebugPanel.h"
#ifdef AQ_DEBUG_IMGUI
#include <imgui/imgui.h>
#include "Graphics/Lighting.h"

namespace aq
{
	namespace rendering
	{
		void LightingDebugPanel::RenderContent()
		{
			auto& lm = graphics::LightManager::Get();

			// ---- Ambient -------------------------------------------------------
			if (ImGui::CollapsingHeader("Ambient Light", ImGuiTreeNodeFlags_DefaultOpen))
			{
				auto& a = lm.Ambient();
				float col[3] = { a.color.x, a.color.y, a.color.z };
				if (ImGui::ColorEdit3("Color##ambient", col))
					a.color = { col[0], col[1], col[2] };
				ImGui::SliderFloat("Intensity##ambient", &a.intensity, 0.0f, 5.0f, "%.2f");
			}

			ImGui::Spacing();

			// ---- Directional Lights --------------------------------------------
			if (ImGui::CollapsingHeader("Directional Lights", ImGuiTreeNodeFlags_DefaultOpen))
			{
				int count = static_cast<int>(lm.GetDirectionalLightCount());
				if (ImGui::SliderInt("Count##dircount", &count, 1, static_cast<int>(graphics::MaxDirectionalLights)))
					lm.SetDirectionalLightCount(static_cast<uint32_t>(count));

				ImGui::Separator();

				for (uint32_t i = 0; i < lm.GetDirectionalLightCount(); ++i)
				{
					ImGui::PushID(static_cast<int>(i));

					char label[32];
					snprintf(label, sizeof(label), "Light %u", i);
					bool open = ImGui::TreeNodeEx(label, ImGuiTreeNodeFlags_DefaultOpen);

					if (i == 0)
					{
						ImGui::SameLine();
						ImGui::TextDisabled("(Shadow)");
					}

					if (open)
					{
						auto& dl = lm.DirectionalAt(i);

						float col[3] = { dl.color.x, dl.color.y, dl.color.z };
						if (ImGui::ColorEdit3("Color", col))
							dl.color = { col[0], col[1], col[2] };

						ImGui::SliderFloat("Intensity", &dl.intensity, 0.0f, 10.0f, "%.2f");

						float dir[3] = { dl.direction.x, dl.direction.y, dl.direction.z };
						if (ImGui::DragFloat3("Direction", dir, 0.01f))
							dl.direction = { dir[0], dir[1], dir[2] };

						ImGui::TreePop();
					}

					ImGui::PopID();
				}
			}

			ImGui::Spacing();

			// ---- Specular ------------------------------------------------------
			if (ImGui::CollapsingHeader("Specular", ImGuiTreeNodeFlags_DefaultOpen))
			{
				float scale = lm.GetGlobalSpecularScale();
				if (ImGui::SliderFloat("Global Scale##spec", &scale, 0.0f, 5.0f, "%.2f"))
					lm.SetGlobalSpecularScale(scale);
			}

			ImGui::Spacing();

			// ---- Toon (トゥーン設計.md) ----------------------------------------
			// トゥーンの物 (PBRFlag_Toon) の陰の段。範囲は SetToonParams の丸めと同じ
			if (ImGui::CollapsingHeader("Toon", ImGuiTreeNodeFlags_DefaultOpen))
			{
				const math::Vector4& toon = lm.GetLightingData().toonParams;
				float threshold  = toon.x;
				float softness   = toon.y;
				float shadowTone = toon.z;
				float detailMix  = toon.w;
				bool  changed    = false;
				changed |= ImGui::SliderFloat("Threshold (N.L)##toon", &threshold, -1.0f, 1.0f, "%.3f");
				changed |= ImGui::SliderFloat("Softness##toon", &softness, 0.001f, 0.5f, "%.3f");
				changed |= ImGui::SliderFloat("Shadow Tone##toon", &shadowTone, 0.0f, 1.0f, "%.3f");
				if (changed)
					lm.SetToonParams(threshold, softness, shadowTone);

				// 法線の凹凸を混ぜる割合 (トゥーン設計.md §8)
				if (ImGui::SliderFloat("Detail Mix##toon", &detailMix, 0.0f, 1.0f, "%.3f"))
					lm.SetToonDetail(detailMix);

				// 金属のハイライト (metallic > 0 の物だけ。範囲は SetToonHighlight の丸めと同じ)
				const math::Vector4& hl = lm.GetLightingData().toonHighlight;
				float hlThreshold = hl.x;
				float hlSoftness  = hl.y;
				float hlIntensity = hl.z;
				float hlWhiteMix  = hl.w;
				bool  hlChanged   = false;
				hlChanged |= ImGui::SliderFloat("Highlight Threshold##toon", &hlThreshold, 0.05f, 1.0f, "%.3f");
				hlChanged |= ImGui::SliderFloat("Highlight Softness##toon", &hlSoftness, 0.001f, 0.5f, "%.3f");
				hlChanged |= ImGui::SliderFloat("Highlight Intensity##toon", &hlIntensity, 0.0f, 16.0f, "%.3f");
				hlChanged |= ImGui::SliderFloat("Highlight White Mix##toon", &hlWhiteMix, 0.0f, 1.0f, "%.3f");
				if (hlChanged)
					lm.SetToonHighlight(hlThreshold, hlSoftness, hlIntensity, hlWhiteMix);
			}
		}
	}
}
#endif
