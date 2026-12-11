#include "aq.h"
#include "OutlinePass.h"
#include "Rendering/Pipeline/FullscreenComputeCommand.h"
#ifdef AQ_DEBUG_IMGUI
#include <imgui/imgui.h>
#endif


namespace aq
{
	namespace rendering
	{
		bool OutlinePass::IsSupported() const
		{
			// compute で描くので、compute の無い環境では列から外れる。
			return graphics::IsComputeSupported();
		}


		void OutlinePass::DeclareResources(PassDeclaration& decl) const
		{
			decl.Reads(PassResourceKeys::Scene);
			// ポストプロセスの無い列でも組めるように任意にする(無ければ Scene を直接読む)。
			decl.ReadsOptional(PassResourceKeys::Output);
			// GBuffer を持たない列でも組めるように任意にする(無ければ何もしない)。
			decl.ReadsOptional(PassResourceKeys::GBuffer1);
			// トゥーンだけの形(SetToonOnly)の pixelTag。無ければ toonOnly は効かない。
			decl.ReadsOptional(PassResourceKeys::GBuffer3);
			// DoF を使う列だけにある(無ければ線をぼかさない)。
			decl.ReadsOptional(PassResourceKeys::DoFCoC);
			decl.Writes(PassResourceKeys::Output);
		}


		bool OutlinePass::Setup(PassResources& res, const uint32_t width, const uint32_t height)
		{
			// 法線を書くパスが前に無いなら、何もしないパスとして素通しする
			// (Setup 失敗はパイプライン全体の失敗になるため、ここでは false を返さない)。
			// この判定は Setup で 1 回だけ行い、active_ に保持する(リサイズでは見直さない)。
			active_ = res.Has(PassResourceKeys::GBuffer1);
			if (!active_) {
				aq::StartupMark("[pipeline] OutlinePass: GBuffer1 が無いので無効(フォワードのみの列)");
				return true;
			}

			if (!CreateTargets(width, height)) { return false; }
			Wire(res);
			return true;
		}


		RenderTargetHandle OutlinePass::CreateOutputRT(const uint32_t width, const uint32_t height)
		{
			// 出力 RT。直前の色(トーンマップ後)と同じ LDR。
			graphics::RenderTargetDesc desc;
			desc.width       = width;
			desc.height      = height;
			desc.colorFormat = graphics::PixelFormat::R8G8B8A8_Unorm;
			desc.hasDepth    = false;
			return graphics::GraphicsDevice::Get().CreateOffscreenRenderTarget(desc);
		}


		bool OutlinePass::CreateTargets(const uint32_t width, const uint32_t height)
		{
			auto& gd = graphics::GraphicsDevice::Get();

			shader_ = gd.CreateShader("aqEngine/Assets/Shader/Outline.fx", "main",
			                          graphics::IShader::ShaderType::CS);
			if (!shader_) { return false; }

			outputRT_ = CreateOutputRT(width, height);
			if (!outputRT_.IsValid()) { return false; }

			params_.width  = width;
			params_.height = height;
			constantBuffer_ = gd.CreateConstantBuffer(&params_, sizeof(params_));
			if (!constantBuffer_) { return false; }
			return true;
		}


		bool OutlinePass::PrepareResize(const uint32_t width, const uint32_t height)
		{
			if (!active_) { return true; }

			AbortResize();   // 前回の一時領域が残っていれば捨てる
			pendingOutputRT_ = CreateOutputRT(width, height);
			if (!pendingOutputRT_.IsValid()) { return false; }

			// 一時領域の寸法を CommitResize で params_ へ反映するため、ここで覚えておく。
			pendingWidth_  = width;
			pendingHeight_ = height;
			return true;
		}


		void OutlinePass::CommitResize(PassResources& res)
		{
			if (!active_) { return; }

			graphics::GraphicsDevice::Get().ReleaseOffscreenRenderTarget(outputRT_);
			outputRT_        = pendingOutputRT_;
			pendingOutputRT_ = RenderTargetHandle();

			params_.width  = pendingWidth_;
			params_.height = pendingHeight_;

			Wire(res);
		}


		void OutlinePass::AbortResize()
		{
			graphics::GraphicsDevice::Get().ReleaseOffscreenRenderTarget(pendingOutputRT_);
			pendingOutputRT_ = RenderTargetHandle();
		}


		void OutlinePass::Wire(PassResources& res)
		{
			if (!active_) { return; }

			normalRT_ = res.Get(PassResourceKeys::GBuffer1);
			tagRT_    = res.Has(PassResourceKeys::GBuffer3) ? res.Get(PassResourceKeys::GBuffer3) : RenderTargetHandle();

			// 自分より前のパスが書いた Output を入力にし、以降の Output は自分の RT にする。
			inputRT_ = res.Get(PassResourceKeys::Output);
			res.Set(PassResourceKeys::Output, outputRT_);
		}


		void OutlinePass::Build(RenderFrame& frame, const PassViewInfo& view,
		                        PassResources& res, RenderCommandList& outList)
		{
			(void)frame;

			if (!active_ || !shader_ || !outputRT_.IsValid()) { return; }

			// ポストプロセスが無い列では Scene(毎フレーム差し替わる)をそのまま読む。
			const RenderTargetHandle input = inputRT_.IsValid() ? inputRT_ : res.Get(PassResourceKeys::Scene);

			// DoFCoC は DoF が動いたフレームだけ掲示板にあるので、毎フレーム見直す(設計書/被写界深度設計.md §0.5)。
			// CB は FullscreenComputeCommand が値でコピーするので、params_ を書き換えずにコピーへ入れて渡す。
			const bool    useCoC = res.Has(PassResourceKeys::DoFCoC);
			OutlineCBData cb     = params_;
			cb.useCoC = useCoC ? 1u : 0u;

			// DoFCoC が無いフレームも t2 を未バインドにしない(API によっては未バインドの SRV が
			// 検証エラーや不定値になる)ため、ダミーとして法線を入れる。useCoC = 0 なのでシェーダは読まない。
			const RenderTargetHandle cocRT     = useCoC ? res.Get(PassResourceKeys::DoFCoC) : normalRT_;

			// トゥーンだけの形は GBuffer3 があるときだけ。無いときは t3 にも法線をダミーで入れ、toonOnly = 0 で渡す
			// (無効な RT を渡すと FullscreenComputeCommand が描画ごと飛ばす)。
			const bool useTag = toonOnly_ && tagRT_.IsValid();
			cb.toonOnly       = useTag ? 1u : 0u;
			if (!enabled_) { cb.intensity = 0.0f; }   // 線を消す。濃さ 0 なら出力は入力の写しになる
			if (toonOnly_ && !useTag && !toonOnlyWarned_) {
				toonOnlyWarned_ = true;
				aq::StartupMark("[pipeline] OutlinePass: GBuffer3 が無いのでトゥーンだけの形は無効");
			}
			const RenderTargetHandle tagInput  = useTag ? tagRT_ : normalRT_;
			const RenderTargetHandle inputs[4] = { input, normalRT_, cocRT, tagInput };

			outList.Enqueue<FullscreenComputeCommand>(
				shader_.get(), inputs, 4u, outputRT_,
				constantBuffer_.get(), &cb, static_cast<uint32_t>(sizeof(cb)),
				static_cast<uint32_t>(view.fullWidth), static_cast<uint32_t>(view.fullHeight));

			// 後続の UI が描けるように出力を RTV として戻す(契約 2)。
			outList.Enqueue<SetRenderTargetCommand>(outputRT_);
		}


#ifdef AQ_DEBUG_IMGUI
		void OutlinePass::RenderContent()
		{
			if (!active_) {
				ImGui::TextDisabled("Disabled (no GBuffer1)");   // ImGui のフォントに日本語が無いので英語で書く
				return;
			}

			bool enabled = enabled_;
			if (ImGui::Checkbox("Enabled##outline", &enabled)) { enabled_ = enabled; }

			// オフにすると、すべての物の角に線が出る(元の輪郭線)
			bool toonOnly = toonOnly_;
			if (ImGui::Checkbox("Toon objects only##outline", &toonOnly)) { toonOnly_ = toonOnly; }

			float color[3] = { params_.color.x, params_.color.y, params_.color.z };
			if (ImGui::ColorEdit3("Color##outline", color)) { params_.color = math::Vector3(color[0], color[1], color[2]); }

			ImGui::SliderFloat("Intensity##outline", &params_.intensity, 0.0f, 1.0f, "%.2f");

			// 1 - dot(n0, n1) は 0〜2。2 にすると折り目の線は出ない(外形だけになる)
			ImGui::SliderFloat("Threshold (1 - N.N)##outline", &params_.threshold, 0.01f, 2.0f, "%.3f");
			ImGui::TextDisabled("Threshold 2.0 = silhouette only (no crease lines)");

			int thickness = static_cast<int>(params_.thickness);
			if (ImGui::SliderInt("Thickness (px)##outline", &thickness, 1, 6)) { params_.thickness = static_cast<int32_t>(thickness); }
		}
#endif
	}
}
