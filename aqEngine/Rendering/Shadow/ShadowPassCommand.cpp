#include "aq.h"
#include "ShadowPassCommand.h"
#include "ShadowData.h"
#include "Rendering/FrameContext.h"
#include "Graphics/RenderContext.h"
#include "Graphics/GraphicsTypes.h"


namespace aq
{
	namespace rendering
	{
		// ----------------------------------------------------------------
		// ShadowBeginCommand
		// ----------------------------------------------------------------

		ShadowBeginCommand::ShadowBeginCommand(graphics::IDepthMap&     depthMap,
		                                           uint32_t                 resolution,
		                                           uint32_t                 slice,
		                                           graphics::IConstantBuffer& lightSliceCB)
			: depthMap_(&depthMap)
			, resolution_(resolution)
			, slice_(slice)
			, lightSliceCB_(&lightSliceCB)
		{}


		void ShadowBeginCommand::Execute(graphics::RenderContext& ctx, FrameContext& fc) const
		{
			// 前フレームで t4 に bind したシャドウ SRV を先に解放してから DSV として使う
			ctx.PSUnsetShaderResource(4);
			ctx.OMSetDepthOnlyTargetSlice(*depthMap_, slice_);
			ctx.RSSetViewport(0.f, 0.f, static_cast<float>(resolution_), static_cast<float>(resolution_));
			ctx.ClearDepthMapSlice(*depthMap_, slice_);

			// b2: lightSlice インデックスをシャドウ VS に渡す
			ShadowSliceCBData sliceData{ slice_ };
			ctx.UpdateSubresource(*lightSliceCB_, sliceData);
			ctx.VSSetConstantBuffer(2, *lightSliceCB_);
		}


		// ----------------------------------------------------------------
		// ShadowCastCommand
		// ----------------------------------------------------------------

		ShadowCastCommand::ShadowCastCommand(const RenderItem& item,
		                                     std::shared_ptr<graphics::IShader> shadowVS)
			: item_(item)
			, shadowVS_(std::move(shadowVS))
		{}


		void ShadowCastCommand::Execute(graphics::RenderContext& ctx, FrameContext& fc) const
		{
			// b0: world 行列のみ使用 (既存プールを再利用、view/proj は未使用)
			graphics::IConstantBuffer* drawCB = fc.perDrawCBPool->Allocate();
			if (!drawCB) return;
			graphics::VSConstantBuffer drawData;
			drawData.world = item_.worldMatrix;
			ctx.UpdateSubresource(*drawCB, drawData);
			ctx.VSSetConstantBuffer(0, *drawCB);

			// b3: シャドウ CB (lightViewProj など)
			if (fc.shadowCB) {
				ctx.VSSetConstantBuffer(3, *fc.shadowCB);
			}

			ctx.IASetVertexBuffer(*item_.vertexBuffer);
			ctx.IASetIndexBuffer(*item_.indexBuffer);
			ctx.IASetPrimitiveTopology(graphics::PrimitiveTopology::TriangleList);
			ctx.VSSetShader(*shadowVS_);
			ctx.PSUnsetShader();
			ctx.IASetInputLayout(*shadowVS_);
			AQ_DRAW_STAT(Shadow, shadowVS_.get(), nullptr, nullptr, item_.vertexBuffer.get(), 0u);
			ctx.DrawIndexed(item_.indexCount);
		}


		// ----------------------------------------------------------------
		// InstancedShadowCastCommand
		// ----------------------------------------------------------------

		InstancedShadowCastCommand::InstancedShadowCastCommand(const InstancedRenderItem& item)
			: item_(item)
		{}


		void InstancedShadowCastCommand::Execute(graphics::RenderContext& ctx, FrameContext& fc) const
		{
			if (!item_.shadowVS) { return; }
			if (item_.instanceCount == 0 || !item_.vertexBuffer || !item_.instanceBuffer || !item_.indexBuffer) { return; }

			// b0: world は per-instance ストリーム(I_WORLD0..3)から取るので identity で送る
			graphics::IConstantBuffer* drawCB = fc.perDrawCBPool->Allocate();
			if (!drawCB) { return; }
			graphics::VSConstantBuffer drawData;
			drawData.world = math::Matrix4x4::Identity;
			ctx.UpdateSubresource(*drawCB, drawData);
			ctx.VSSetConstantBuffer(0, *drawCB);

			// b3: シャドウ CB (lightViewProj など)。b2 は ShadowBeginCommand が束ねた lightSlice のまま
			if (fc.shadowCB) {
				ctx.VSSetConstantBuffer(3, *fc.shadowCB);
			}

			ctx.IASetVertexBuffer(*item_.vertexBuffer);              // slot0: 共有ジオメトリ
			ctx.IASetVertexBufferSlot(1, *item_.instanceBuffer);    // slot1: per-instance ワールド行列 + 色
			ctx.IASetIndexBuffer(*item_.indexBuffer);
			ctx.IASetPrimitiveTopology(graphics::PrimitiveTopology::TriangleList);
			ctx.VSSetShader(*item_.shadowVS);
			ctx.PSUnsetShader();
			ctx.IASetInputLayout(*item_.shadowVS);
			AQ_DRAW_STAT(Shadow, item_.shadowVS.get(), nullptr, nullptr, item_.vertexBuffer.get(), 0u);
			ctx.DrawIndexedInstanced(item_.indexCount, item_.instanceCount);
		}


		// ----------------------------------------------------------------
		// ShadowEndCommand
		// ----------------------------------------------------------------

		ShadowEndCommand::ShadowEndCommand(graphics::IDepthMap& depthMap,
		                                   RenderTargetHandle   prevHandle,
		                                   float                prevW,
		                                   float                prevH)
			: depthMap_(&depthMap)
			, prevHandle_(prevHandle)
			, prevW_(prevW)
			, prevH_(prevH)
		{}


		void ShadowEndCommand::Execute(graphics::RenderContext& ctx, FrameContext& fc) const
		{
			// 直前の RT を Execute 時に解決して復元 (DSV がアンバインドされ SRV として使用可能になる)
			auto* prevRT = graphics::GraphicsDevice::Get().GetRenderTarget(prevHandle_);
			ctx.OMSetRenderTargets(1, prevRT);
			ctx.RSSetViewport(0.f, 0.f, prevW_, prevH_);

			// t4: シャドウマップ SRV、s1: 比較サンプラー
			if (auto* srv = depthMap_->GetSRV()) {
				ctx.PSSetShaderResource(4, *srv);
			}
			if (auto* sampler = depthMap_->GetSampler()) {
				ctx.PsSetSampler(1, *sampler);
			}
		}
	}
}
