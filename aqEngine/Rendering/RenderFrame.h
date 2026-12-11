#pragma once
#include <memory>
#include <vector>
#include "Math/Matrix.h"
#include "Math/Vector.h"
#include "Math/Bounds.h"
#include "Graphics/Meshlet.h"
#include "Graphics/IBuffer.h"
#include "Graphics/IGpuBuffer.h"
#include "Graphics/IShader.h"
#include "Graphics/ISamplerState.h"
#include "Graphics/IShaderResourceView.h"
#include "Graphics/Lighting.h"
#include "Shadow/ShadowData.h"
#include "Ocean/OceanData.h"


namespace aq
{
	namespace rendering
	{
		/** Camera snapshot copied on the game thread. */
		struct CameraData
		{
			math::Matrix4x4 viewMatrix;
			math::Matrix4x4 projectionMatrix;
			math::Vector3   position;
			float           nearZ = 0.1f;
			float           farZ  = 1000.0f;
		};


		/** テクスチャスロット番号 (t0-t3) */
		enum class TextureSlot : uint32_t
		{
			Albedo            = 0,
			Normal            = 1,
			Specular          = 2,  // forward (Blinn-Phong) 用
			MetallicRoughness = 2,  // PBR 用 alias: R=metallic, G=roughness
			Emissive          = 3,
			Count,
		};


		/**
		 * One draw call worth of data.
		 *
		 * All GPU resources are held via shared_ptr so the render thread can safely
		 * consume this struct one frame after it was built.  StaticMesh::FillRenderItem
		 * uses the aliasing constructor so that shader/texture ResourceBase owners are
		 * kept alive transitively.
		 *
		 * Constant buffer data (world/view/proj) is stored as plain matrices; the actual
		 * IConstantBuffer is allocated per-draw from FrameContext::perDrawCBPool at
		 * execute time, not bound to the mesh.
		 */
		struct RenderItem
		{
			std::shared_ptr<graphics::IVertexBuffer>  vertexBuffer;
			std::shared_ptr<graphics::IIndexBuffer>   indexBuffer;
			std::shared_ptr<graphics::ISamplerState>  samplerState;
			std::shared_ptr<graphics::IShader>        vs;
			std::shared_ptr<graphics::IShader>        ps;
			/** G-Buffer パス専用 PS。nullptr = forward-only アイテム。 */
			std::shared_ptr<graphics::IShader>        gbufferPS;

			std::shared_ptr<graphics::IShaderResourceView>
				textures[static_cast<uint32_t>(TextureSlot::Count)];

			uint32_t                  indexCount  = 0;
			math::Matrix4x4           worldMatrix;
			uint32_t                  layer       = 0;
			graphics::MaterialCBData  materialCB;
			bool                      castShadow    = false;
			bool                      receiveShadow = false;

			// 半透明(forward パスでアルファ合成する)。true のアイテムは forwardItems 内で
			// 不透明の後にまとめて描かれる。シャドウパスとオフスクリーン(俯瞰)パスからは除外する。
			bool                      translucent   = false;

			// カリング用ローカル空間 AABB。hasBounds == false のアイテムは
			// バウンディング未確定としてフラスタムカリングの対象外 (常に可視) とする。
			math::AABB                localBounds;
			bool                      hasBounds     = false;

			// トライアングル(クラスタ)カリング用。clusters/reorderedIndices はリソースを
			// alias した共有ポインタ (コピー安価)。cullIndexBuffer は compact 描画用の動的IB。
			// いずれか nullptr ならクラスタカリングせず通常描画する。
			std::shared_ptr<graphics::IIndexBuffer>                        cullIndexBuffer;
			std::shared_ptr<const std::vector<graphics::MeshCluster>>      clusters;
			std::shared_ptr<const std::vector<uint32_t>>                   reorderedIndices;

			// GPU 駆動クラスタカリング用バッファ (全て揃っていれば GPU パスを使う)
			std::shared_ptr<graphics::IGpuBuffer> gpuClusters;     // 構造化SRV (MeshCluster)
			std::shared_ptr<graphics::IGpuBuffer> gpuSrcIndices;   // RAW SRV (並べ替えインデックス)
			std::shared_ptr<graphics::IGpuBuffer> gpuOutIndices;   // RAW UAV + IB (compact 出力)
			std::shared_ptr<graphics::IGpuBuffer> gpuArgs;         // RAW UAV + 間接引数
			uint32_t                              clusterCount = 0;
			bool                                  useGpuCull   = false;  // build時に確定 (カリングパスと描画の整合)

			// SkeletalMesh 用ボーン行列。nullptr = StaticMesh (スキンなし)
			// shared_ptr で共有することでフレーム跨ぎのコピーコストを抑える
			std::shared_ptr<std::vector<math::Matrix4x4>> boneMatrices;
		};


		// 海描画1件分のデータ (RenderItem + OceanCB)
		struct OceanRenderItem
		{
			RenderItem          base;
			ocean::OceanCBData  oceanCB;
		};


		/**
		 * 投影デカール用 定数バッファ (b0)。
		 * perDrawCBPool (= sizeof(VSConstantBuffer) = 192B) から Allocate するため
		 * サイズを 192B に固定する。Decal.fx の cbuffer DecalCB と一致させること。
		 */
		struct DecalCBData
		{
			math::Matrix4x4 worldToDecal;   // ワールド座標 → デカールローカル ([-0.5,0.5]^3)
			math::Vector4   color;          // rgb=色ティント, a=不透明度
			math::Vector4   forward;        // xyz=投影軸(ワールド), w=角度フェード下限 (cosθ)
			math::Vector4   pad[6];         // 192B へのパディング
		};
		static_assert(sizeof(DecalCBData) == 192,
		              "DecalCBData must match perDrawCBPool slot size (192B)");


		// デカール描画1件分のデータ。
		struct DecalRenderItem
		{
			std::shared_ptr<graphics::IShaderResourceView> texture;  // デカールテクスチャ (t0)
			DecalCBData                                    cb;
		};


		/**
		 * インスタンス描画1件分のデータ(1メッシュを instanceCount 個まとめて1ドロー)。
		 * 共有ジオメトリ(slot0)+ per-instance ワールド行列の動的VB(slot1)+ IB を参照する。
		 * instanceBuffer は「今フレームぶんの行列を書き込み済み」の動的VB(フレームリング)。
		 */
		struct InstancedRenderItem
		{
			std::shared_ptr<graphics::IVertexBuffer> vertexBuffer;    // 共有ジオメトリ(slot0)
			std::shared_ptr<graphics::IVertexBuffer> instanceBuffer;  // per-instance ワールド行列(slot1・動的)
			std::shared_ptr<graphics::IIndexBuffer>  indexBuffer;
			std::shared_ptr<graphics::IShader>       vs;
			std::shared_ptr<graphics::IShader>       ps;
			std::shared_ptr<graphics::IShaderResourceView> albedo;   // アルベドテクスチャ(t0・任意)
			std::shared_ptr<graphics::ISamplerState>       sampler;  // サンプラー(s0・任意)
			uint32_t                                 indexCount    = 0;
			uint32_t                                 instanceCount = 0;

			// 風揺れ(草など)。時刻はゲームスレッドで採ってここへ載せる(レンダースレッドから
			// エンジンのシングルトンを読まないため)。windEnabled が false なら b2 は bind しない。
			bool          windEnabled = false;            // b2 の WindCB を積むか
			math::Vector4 windParams;                     // x=経過時間[s], y=揺れ幅[m], z=周波数, w=未使用
			math::Vector4 windDirection;                  // xyz=風向, w=未使用

			// G-Buffer の経路(InstancedPBRLit のみ。インスタンス描画のライティング設計.md)。
			// gbufferPS が null の項目は今までどおり forward(vs / ps)だけで描く。
			// gbufferPS を持つ項目は、G-Buffer のある構成では G-Buffer だけで描き(b2 = 材質)、
			// 無い構成(Mobile)では forward の vs / ps で描く。
			std::shared_ptr<graphics::IShader>       gbufferVS;   // G-Buffer 用 VS(InstancedPBRGBuffer.fx)
			std::shared_ptr<graphics::IShader>       gbufferPS;   // G-Buffer 用 PS(null = G-Buffer に書かない)
			std::shared_ptr<graphics::IShader>       shadowVS;    // 影用 VS(ShadowDepthInstanced.fx。null = 影を落とさない)
			graphics::PBRMaterialCBData              materialCB;  // b2(G-Buffer の経路のみ)
			// 法線マップ・metallic/roughness マップ(G-Buffer の経路のみ・任意。インスタンス描画のライティング設計.md §9)。
			// 読み終わったマップだけが載り、載ったときだけ materialCB に PBRFlag_HasNormal / PBRFlag_HasMetallicRoughness が立つ
			std::shared_ptr<graphics::IShaderResourceView> normalMap;              // 法線マップ(t1。RG = 接線空間の xy)
			std::shared_ptr<graphics::IShaderResourceView> metallicRoughnessMap;   // metallic/roughness マップ(t2。R = metallic・G = roughness)
			bool                                     castShadow = false;   // shadowVS と両方そろったときだけ影を落とす
		};


		/** パーティクルビルボード頂点 (CPU 展開・ワールド空間)。 */
		struct ParticleVertex
		{
			math::Vector3 position;   // ワールド座標
			math::Vector2 uv;         // テクスチャ UV (フリップブック時は小矩形)
			math::Vector4 color;      // RGBA (over-lifetime 評価済み)
		};


		/**
		 * パーティクル描画 1 エミッタ分。生存粒子ぶんのビルボードを 1 ドローで出す。
		 * vertexBuffer は今フレームの頂点を書き込み済みの動的 VB、indexBuffer は
		 * 静的なクアッドインデックス。blend は additive で切り替える。
		 */
		struct ParticleRenderItem
		{
			std::shared_ptr<graphics::IVertexBuffer> vertexBuffer;
			std::shared_ptr<graphics::IIndexBuffer>  indexBuffer;

			// 今フレームの CPU 頂点。vertexBuffer への書き込みは ParticleDrawCommand が
			// レンダースレッドで行う (ゲームスレッドから Map すると D3D11 は immediate
			// context 競合、D3D12 はフレームインデックス不一致で頂点が破れる)。
			std::shared_ptr<std::vector<ParticleVertex>> vertices;
			std::shared_ptr<graphics::IShader>       vs;
			std::shared_ptr<graphics::IShader>       ps;

			// t0 テクスチャ。nullptr なら手続き円 PS (PSMain)、非 nullptr なら PSTextured を使う。
			// 非 nullptr のとき s0 に samplerState を積む。
			std::shared_ptr<graphics::IShaderResourceView> texture;
			std::shared_ptr<graphics::ISamplerState>       samplerState;

			uint32_t indexCount = 0;
			bool     additive   = false;   // true=Additive, false=AlphaBlend
		};


		/**
		 * One frame's rendering snapshot.
		 * Built by the game thread; consumed by Renderer / RenderThread.
		 */
		struct RenderFrame
		{
			CameraData                   camera;
			graphics::LightingData       lighting;
			ShadowCBData                 shadow;
			std::vector<RenderItem>      items;        // deferred (opaque, gbufferPS あり)
			std::vector<RenderItem>      forwardItems;  // forward  (透明・特殊マテリアル)
			std::vector<OceanRenderItem> oceanItems;   // 海描画用
			std::vector<DecalRenderItem> decalItems;   // 投影デカール (GBuffer へ書き戻し)
			std::vector<InstancedRenderItem> instancedItems;  // インスタンス描画 (forward。gbufferPS を持つ物は G-Buffer)
			std::vector<ParticleRenderItem>  particleItems;   // パーティクル (半透明ビルボード)

			void Clear() { items.clear(); forwardItems.clear(); oceanItems.clear(); decalItems.clear(); instancedItems.clear(); particleItems.clear(); }
		};
	}
}
