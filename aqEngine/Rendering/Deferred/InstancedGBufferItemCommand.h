#pragma once
#include "Rendering/IRenderCommand.h"
#include "Rendering/RenderFrame.h"


namespace aq
{
	namespace rendering
	{
		/**
		 * インスタンス描画の G-Buffer パス 1 ドローコール(インスタンス描画のライティング設計.md)。
		 * item.gbufferVS + item.gbufferPS で MRT (GBuffer0-3) に書く。束ね方は GBufferItemCommand と同じで、
		 * b0(view / proj。world は per-instance ストリームから取るので単位行列)・b1(ライト)・b3(影)・
		 * b2(材質)・t0(アルベド。無ければ 1x1 の白)・s0 を束ね、t1〜t3 は外す。
		 * slot0 = 共有ジオメトリ・slot1 = per-instance で DrawIndexedInstanced する。
		 * item.gbufferPS が nullptr のアイテムは呼び出し元がスキップすること。
		 */
		class InstancedGBufferItemCommand final : public IRenderCommand
		{
		private:
			InstancedRenderItem item_;
			CameraData          camera_;


		public:
			InstancedGBufferItemCommand(const InstancedRenderItem& item, const CameraData& camera);
			void Execute(graphics::RenderContext& ctx, FrameContext& fc) const override;
		};
	}
}
