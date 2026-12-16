#pragma once
#include <memory>
#include <vector>
#include <functional>
#include "Resource/Resource.h"
#include "Math/Matrix.h"
#include "IBuffer.h"
#include "IShader.h"
#include "ISamplerState.h"
#include "Lighting.h"
#include "Rendering/RenderFrame.h"


namespace aq
{
	namespace graphics
	{
		/**
		 * スキンのモデルの流れる模様 (立体の水玉) の値 (SkeletalMesh::SetPatternParams。スキンのモデルの色設計.md §5)
		 */
		struct SkeletalPatternParams
		{
			math::Vector3 color    = math::Vector3(1.0f, 1.0f, 1.0f);   // 模様の色
			float         strength = 0.0f;    // 強さ [0,1]。0 で模様なし
			float         cellSize = 0.2f;    // セルの大きさ [m] (0 より大きい)
			float         radius   = 0.3f;    // セルに対する球の半径の割合 (0, 0.5]
			float         softness = 0.05f;   // 縁のぼかし (セルの割合) [0, 0.25]
		};


		/**
		 * スケルタルメッシュ (ボーンによるスキニングあり)
		 *
		 * StaticMesh との違い:
		 *  - SkinnedVertexData (ボーンウェイト/インデックス付き頂点) を使用する
		 *  - AnimationComponent が CalcBoneMatrices() でボーン行列を計算し SetBoneMatrices() で渡す
		 *  - FillRenderItem() でボーン行列を RenderItem に載せる (シェーダー側でスキニング処理)
		 *  - ボーンのないファイル (TKM v100) は StaticMesh で読み込む
		 *  - ボーンのあるファイル (TKM v101) のみ対応
		 */
		class SkeletalMesh
		{
		public:
			enum class ShaderType
			{
				SkeletalModelLit, // SkeletalModelLit.fx (フォワード、スキニング + Blinn-Phong)
				SkeletalPBRLit,   // SkeletalPBRGBuffer.fx (ディファード PBR、スキニング)
			};

		private:
			std::shared_ptr<IVertexBuffer>   vertexBuffer_;
			std::shared_ptr<IIndexBuffer>    indexBuffer_;
			std::shared_ptr<IIndexBuffer>    cullIndexBuffer_;  // クラスタ compact 描画用 動的IB (CPU方式)
			GpuClusterBuffers                gpuClusterBuffers_; // GPU 駆動クラスタカリング用
			uint32_t                         indicesSize_;
			std::shared_ptr<ISamplerState>   samplerState_;
			math::Matrix4x4                  worldMatrix_;
			math::Matrix4x4                  localMatrix_;
			bool                             isInitialized_;

			res::RefSkeletalMeshResource skeletalMeshResource_;
			res::RefShaderResource       vsShaderResource_;
			res::RefShaderResource       psShaderResource_;
			res::RefShaderResource       gbufferPSShaderResource_;

			res::RefGPUResource gpuResources_[static_cast<uint32_t>(rendering::TextureSlot::Count)];

			MaterialCBData    materialCB_;
			PBRMaterialCBData pbrMaterialCB_;
			ShaderType        shaderType_    = ShaderType::SkeletalModelLit;
			bool              castShadow_    = false;
			bool              receiveShadow_ = false;
			bool              translucent_   = false;   // forward の半透明描画 (SetForwardTranslucent)

			// AnimationComponent から毎フレーム更新される。nullptr = バインドポーズ (単位行列)
			std::shared_ptr<std::vector<math::Matrix4x4>> boneMatrices_;

		public:
			SkeletalMesh();
			~SkeletalMesh();

			void Initialize(res::RefSkeletalMeshResource meshResource,
			                res::RefGPUResource          albedoResource,
			                ShaderType shaderType = ShaderType::SkeletalModelLit);

			void SetLocalMatrix(const math::Matrix4x4& localMatrix);
			/** モデルの向き補正などのローカルの行列 (Update でワールドの行列の先頭に掛ける) */
			const math::Matrix4x4& GetLocalMatrix() const { return localMatrix_; }
			void Update(const math::Vector3& translation, const math::Quaternion& rotation, const math::Vector3& scale);

			void SetTexture(rendering::TextureSlot slot, res::RefGPUResource resource);

			void SetCastShadow(bool v)    { castShadow_ = v; }
			void SetReceiveShadow(bool v) { receiveShadow_ = v; SetMaterialFlag(MatFlag_ReceiveShadow, v); }
			// 投影デカールを受けるか（既定 true）。false で GBuffer に非対象マーカーを書く。
			void SetReceivesDecal(bool v) { SetMaterialFlag(MatFlag_NoDecal, !v); }

			void SetSpecularIntensity(float v) { materialCB_.specularIntensity = v; }
			void SetGloss(float v)             { materialCB_.gloss = v; }
			void SetEmissiveScale(float v)     { materialCB_.emissiveScale = v; pbrMaterialCB_.emissiveScale = v; }

			// PBR 専用 setter
			void SetMetallic(float v)  { pbrMaterialCB_.metallic  = v; }
			void SetRoughness(float v) { pbrMaterialCB_.roughness = v; }
			void SetSpecular(float v)  { pbrMaterialCB_.specular  = v; }
			// 擬似半透明（ディファード）。1.0=不透明, 0.0=透明。SkeletalPBRLit シェーダー時のみ有効。
			void SetTranslucent(float v) { pbrMaterialCB_.dither   = v; }

			/**
			 * テクスチャの色へ一様な色を重ねる (G-Buffer の色 = lerp(テクスチャの色, rgba.rgb, rgba.a))。
			 * a = 0 で重ねない (既定)、a = 1 で一様な色。光と陰はそのまま付く。
			 * SkeletalPBRLit シェーダー時のみ有効 (forward の SkeletalModelLit では何もしない)。読み込みの前に呼んでもよい。
			 * @param rgba 重ねる色 (rgb) と強さ (a。[0,1])
			 */
			void SetTintColor(const math::Vector4& rgba) { pbrMaterialCB_._extra[PBR_SKELETAL_TINT_INDEX] = rgba; }
			const math::Vector4& GetTintColor() const    { return pbrMaterialCB_._extra[PBR_SKELETAL_TINT_INDEX]; }

			/**
			 * 流れる模様 (立体の水玉) を付ける。スキンの前の位置に置くので、骨で動いても体に貼り付いたまま。
			 * G-Buffer の PS と forward の PS の両方で重なる。強さ 0 (既定) で模様なし。読み込みの前に呼んでもよい。
			 * @param params 色・強さ・セルの大きさ・半径・ぼかし (範囲は SkeletalPatternParams のコメント。範囲の外はシェーダの結果が保証されない)
			 */
			void SetPatternParams(const SkeletalPatternParams& params)
			{
				const math::Vector4 shape(params.radius, params.softness, 0.0f, 0.0f);
				const math::Vector4 color(params.color.x, params.color.y, params.color.z, params.strength);
				WritePatternSlot(0, shape);
				WritePatternSlot(1, color);
				math::Vector4 flow = pbrMaterialCB_._extra[PBR_SKELETAL_PATTERN_INDEX + 2];
				flow.w = params.cellSize;
				WritePatternSlot(2, flow);
			}

			/**
			 * 模様の流れの量 [m] (モデル空間) を渡す。呼ぶ側が毎フレーム「流れの速さ × 時間」を足して渡す (エンジンは時計を持たない)。
			 * offset が +Y へ増えると模様は上へ流れる。
			 */
			void SetPatternOffset(const math::Vector3& offset)
			{
				const float cellSize = pbrMaterialCB_._extra[PBR_SKELETAL_PATTERN_INDEX + 2].w;
				WritePatternSlot(2, math::Vector4(offset.x, offset.y, offset.z, cellSize));
			}
			void SetMetallicRoughnessTex(res::RefGPUResource r)
			{
				SetTexture(rendering::TextureSlot::MetallicRoughness, r);
			}

			/**
			 * forward(SkeletalModelLit)での半透明描画を切り替える。
			 *
			 * enable で RenderItem::translucent を立て、Renderer が不透明の後に
			 * AlphaBlend で描くようにする。alpha はマテリアルパラメータへ載せ、
			 * SkeletalModelLit.fx の PS が出力アルファへ掛ける。
			 * ディファード(SkeletalPBRLit)側のディザ擬似半透明は SetTranslucent(float) で、こちらとは別物。
			 * こちらとは別物。
			 *
			 * @param enable 半透明として描くか。false で従来どおりの不透明描画へ戻る
			 * @param alpha  不透明度 (0, 1]。0 以下はシェーダー側で不透明として扱われる
			 */
			void SetForwardTranslucent(const bool enable, const float alpha);

			// 両 CB に同時反映（SetReceiveShadow 等がロード前に呼ばれても正しく動く）
			void SetMaterialFlag(MaterialFlags flag, bool enable)
			{
				uint32_t bit = static_cast<uint32_t>(flag);
				if (enable) { materialCB_.flags |= bit;  pbrMaterialCB_.flags |= bit;  }
				else        { materialCB_.flags &= ~bit; pbrMaterialCB_.flags &= ~bit; }
			}

			ShaderType GetShaderType() const { return shaderType_; }

			/** トライアングルカリング用クラスタ (バインドポーズ基準)。無ければ nullptr。 */
			const std::vector<graphics::MeshCluster>* GetClusters() const
			{
				return skeletalMeshResource_ ? &skeletalMeshResource_->GetClusters() : nullptr;
			}

			const math::Vector4& GetParameter(uint32_t index) const { return materialCB_.params[index]; }
			void                 SetParameter(uint32_t index, const math::Vector4& v)
			{
				materialCB_.params[index] = v;
				if (index < PBR_SKELETAL_PATTERN_INDEX) pbrMaterialCB_._extra[index] = v;   // [3..5] は模様、[6] は SetTintColor が使う
			}
			void ForEachParameter(const std::function<void(uint32_t, math::Vector4&)>& fn)
			{
				for (uint32_t i = 0; i < MATERIAL_PARAMETER_NUM; ++i)
					fn(i, materialCB_.params[i]);
			}

			// PBR インスペクター用
			float& MetallicRef()      { return pbrMaterialCB_.metallic; }
			float& RoughnessRef()     { return pbrMaterialCB_.roughness; }
			float& SpecularRef()      { return pbrMaterialCB_.specular; }
			float& EmissiveScaleRef() { return pbrMaterialCB_.emissiveScale; }
			float& TranslucentRef()   { return pbrMaterialCB_.dither; }

			/** AnimationComponent からボーン行列を注入する */
			void SetBoneMatrices(std::shared_ptr<std::vector<math::Matrix4x4>> matrices)
			{
				if (matrices && !matrices->empty()) {
					boneMatrices_ = matrices;
				}
			}

			/**
			 * 描画に必要な情報を RenderItem へコピーする。
			 * ロードが完了していない場合は false を返す。
			 */
			bool FillRenderItem(rendering::RenderItem& item) const;

			bool     IsInitialized() const { return isInitialized_; }
			uint32_t GetBoneCount()  const;

			/** SkeletalMeshResource が持つボーン配列を返す (アニメーション計算に使用) */
			const std::vector<res::BoneData>* GetBones() const;

		private:
			void Initialize(ShaderType shaderType);

			/** 模様の値の 1 つを、G-Buffer の CB (_extra[3 + slot]) と forward の CB (params[4 + slot]) の両方へ書く */
			void WritePatternSlot(uint32_t slot, const math::Vector4& v)
			{
				pbrMaterialCB_._extra[PBR_SKELETAL_PATTERN_INDEX + slot]       = v;
				materialCB_.params[SKELETAL_PATTERN_FORWARD_PARAM_INDEX + slot] = v;
			}
		};
	}
}
