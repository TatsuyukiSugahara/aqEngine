#include "aq.h"
#include "InstancedGBufferItemCommand.h"
#include "Rendering/FrameContext.h"
#include "Graphics/RenderContext.h"
#include "Graphics/GraphicsTypes.h"
#include "Graphics/Lighting.h"


namespace aq
{
	namespace rendering
	{
		InstancedGBufferItemCommand::InstancedGBufferItemCommand(const InstancedRenderItem& item, const CameraData& camera)
			: item_(item)
			, camera_(camera)
		{
		}


		void InstancedGBufferItemCommand::Execute(graphics::RenderContext& ctx, FrameContext& fc) const
		{
			if (!item_.gbufferVS || !item_.gbufferPS) { return; }
			if (item_.instanceCount == 0 || !item_.vertexBuffer || !item_.instanceBuffer || !item_.indexBuffer) { return; }

			// b0: view / projection(world は per-instance ストリームから取るので identity で送る)
			graphics::IConstantBuffer* drawCB = fc.perDrawCBPool->Allocate();
			if (!drawCB) { return; }
			graphics::VSConstantBuffer drawData;
			drawData.world      = math::Matrix4x4::Identity;
			drawData.view       = camera_.viewMatrix;
			drawData.projection = camera_.projectionMatrix;
			ctx.UpdateSubresource(*drawCB, drawData);
			ctx.VSSetConstantBuffer(0, *drawCB);
			ctx.PSSetConstantBuffer(0, *drawCB);

			// b1: per-frame lighting
			if (fc.lightingCB) {
				ctx.VSSetConstantBuffer(1, *fc.lightingCB);
				ctx.PSSetConstantBuffer(1, *fc.lightingCB);
			}

			// b3: per-frame shadow
			if (fc.shadowCB) {
				ctx.VSSetConstantBuffer(3, *fc.shadowCB);
				ctx.PSSetConstantBuffer(3, *fc.shadowCB);
			}

			// b2: メッシュ単位の材質(G-Buffer の経路では b2 = 材質。風は使わない)
			graphics::IConstantBuffer* matCB = fc.materialCBPool->Allocate();
			if (matCB) {
				ctx.UpdateSubresource(*matCB, item_.materialCB);
				ctx.PSSetConstantBuffer(2, *matCB);
			}

			// t0: アルベド(無いメッシュは収集側で 1x1 の白を差している)。t1〜t3 は読まないので外す
			if (item_.albedo) { ctx.PSSetShaderResource(0, *item_.albedo); }
			else              { ctx.PSUnsetShaderResource(0); }
			constexpr uint32_t SLOT_COUNT = static_cast<uint32_t>(TextureSlot::Count);
			for (uint32_t slot = 1; slot < SLOT_COUNT; ++slot) {
				ctx.PSUnsetShaderResource(slot);
			}

			// s0: サンプラー
			if (item_.sampler) { ctx.PsSetSampler(0, *item_.sampler); }

			ctx.IASetVertexBuffer(*item_.vertexBuffer);              // slot0: 共有ジオメトリ
			ctx.IASetVertexBufferSlot(1, *item_.instanceBuffer);    // slot1: per-instance ワールド行列 + 色
			ctx.IASetIndexBuffer(*item_.indexBuffer);
			ctx.IASetPrimitiveTopology(graphics::PrimitiveTopology::TriangleList);
			ctx.VSSetShader(*item_.gbufferVS);
			ctx.PSSetShader(*item_.gbufferPS);
			ctx.IASetInputLayout(*item_.gbufferVS);

			AQ_DRAW_STAT(GBuffer, item_.gbufferVS.get(), item_.gbufferPS.get(), item_.albedo.get(), item_.vertexBuffer.get(),
			             7u + static_cast<uint32_t>(TextureSlot::Count) + 1u + 6u);
			ctx.DrawIndexedInstanced(item_.indexCount, item_.instanceCount);
		}
	}
}
