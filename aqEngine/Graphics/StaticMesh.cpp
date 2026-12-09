#include "aq.h"
#include "StaticMesh.h"
#include "MeshRenderHelper.h"


namespace aq
{
	namespace graphics
	{
		namespace
		{
			struct ShaderInformation
			{
				const char* vsFilePath;
				const char* vsFuncName;
				const char* psFilePath;
				const char* psFuncName;
				// G-Buffer パス専用 PS。nullptr = forward-only（ディファード不要）
				const char* gbufferPSFilePath;
				const char* gbufferPSFuncName;
			};
			ShaderInformation shaderInformations[] = {
				{ "aqEngine/Assets/Shader/Model.fx",             "VSMain", "aqEngine/Assets/Shader/Model.fx",             "PSMain", nullptr,                                       nullptr  },  // NormalModel
				{ "aqEngine/Assets/Shader/SimpleBox.fx",         "VSMain", "aqEngine/Assets/Shader/SimpleBox.fx",         "PSMain", nullptr,                                       nullptr  },  // SimpleBox
				{ "aqEngine/Assets/Shader/ModelLit.fx",          "VSMain", "aqEngine/Assets/Shader/ModelLit.fx",          "PSMain", nullptr,                                       nullptr  },  // ModelLit (forward-only; GBuffer は PBRLit へ移行)
				{ "aqEngine/Assets/Shader/TerrainLit.fx",        "VSMain", "aqEngine/Assets/Shader/TerrainLit.fx",        "PSMain", nullptr,                                       nullptr  },  // TerrainLit (forward-only)
				{ "aqEngine/Assets/Shader/OceanLit.fx",          "VSMain", "aqEngine/Assets/Shader/OceanLit.fx",          "PSMain", nullptr,                                       nullptr  },  // OceanLit
				{ "aqEngine/Assets/Shader/ModelLit.fx",          "VSMain", "aqEngine/Assets/Shader/ModelLit.fx",          "PSMain", "aqEngine/Assets/Shader/PBRGBuffer.fx",        "PSMain" },  // PBRLit
				{ "aqEngine/Assets/Shader/TerrainLit.fx",        "VSMain", "aqEngine/Assets/Shader/TerrainLit.fx",        "PSMain", "aqEngine/Assets/Shader/TerrainPBRGBuffer.fx", "PSMain" },  // TerrainPBRLit
				{ "aqEngine/Assets/Shader/InstancedSimple.fx",   "VSMain", "aqEngine/Assets/Shader/InstancedSimple.fx",   "PSMain", nullptr,                                       nullptr  },  // InstancedSimple
				{ "aqEngine/Assets/Shader/InstancedModelTex.fx", "VSMain", "aqEngine/Assets/Shader/InstancedModelTex.fx", "PSMain", nullptr,                                       nullptr  },  // InstancedTextured
				// InstancedGrass は InstancedStaticMesh 側でシェーダを引くのでここでは使わない。enum の添字を合わせる埋め草
				{ "aqEngine/Assets/Shader/InstancedGrass.fx",    "VSMain", "aqEngine/Assets/Shader/InstancedGrass.fx",    "PSMain", nullptr,                                       nullptr  },  // InstancedGrass (埋め草)
				{ "aqEngine/Assets/Shader/GroundDisc.fx",        "VSMain", "aqEngine/Assets/Shader/GroundDisc.fx",        "PSMain", nullptr,                                       nullptr  },  // GroundDisc
				// InstancedPBRLit も InstancedStaticMesh 側でシェーダを引くのでここでは使わない。enum の添字を合わせる埋め草
				{ "aqEngine/Assets/Shader/InstancedSimple.fx",   "VSMain", "aqEngine/Assets/Shader/InstancedSimple.fx",   "PSMain", nullptr,                                       nullptr  },  // InstancedPBRLit (埋め草)
			};
			static_assert(sizeof(shaderInformations) / sizeof(shaderInformations[0]) == static_cast<size_t>(StaticMesh::ShaderType::InstancedPBRLit) + 1,
			              "shaderInformations と StaticMesh::ShaderType の数を合わせること");
		}


		StaticMesh::StaticMesh()
			: indicesSize_(0)
			, worldMatrix_(math::Matrix4x4::Identity)
			, localMatrix_(math::Matrix4x4::Identity)
			, isInitialized_(false)
		{
		}



		void StaticMesh::Initialize(aq::res::RefMeshResource meshResource,
		                            aq::res::RefGPUResource  albedoResource,
		                            const ShaderType             shaderType)
		{
			meshResource_ = meshResource;
			gpuResources_[static_cast<uint32_t>(rendering::TextureSlot::Albedo)] = albedoResource;
			isInitialized_ = false;

			if (!meshResource_ || meshResource_->GetVerticsSize() == 0 || meshResource_->GetIndicesSize() == 0) {
				return;
			}

			vertexBuffer_ = GraphicsDevice::Get().CreateVertexBuffer(
				meshResource_->GetVerticsSize(),
				sizeof(aq::graphics::VertexData),
				meshResource_->GetVertics()->data()
			);
			indexBuffer_ = GraphicsDevice::Get().CreateIndexBuffer(
				meshResource_->GetIndicesSize(),
				meshResource_->GetIndices()->data()
			);
			indicesSize_ = meshResource_->GetIndicesSize();

			// クラスタカリング用: 並べ替えインデックスで動的IBを作る (CPU 方式の compact 宛先)
			const std::vector<uint32_t>& reordered = meshResource_->GetReorderedIndices();
			if (!reordered.empty())
			{
				cullIndexBuffer_ = GraphicsDevice::Get().CreateDynamicIndexBuffer(
					static_cast<uint32_t>(reordered.size()), IndexFormat::UInt32, reordered.data());
			}
			// GPU 駆動クラスタカリング用バッファ
			gpuClusterBuffers_.Create(meshResource_->GetClusters(), reordered);

			Initialize(shaderType);
		}


		void StaticMesh::Initialize(const void* vertexBuffer, const uint32_t vertexNum,
		                            const void* indexBuffer,  const uint32_t indexNum,
		                            const ShaderType shaderType)
		{
			isInitialized_ = false;
			if (!vertexBuffer || vertexNum == 0 || !indexBuffer || indexNum == 0) {
				return;
			}

			vertexBuffer_ = GraphicsDevice::Get().CreateVertexBuffer(vertexNum, sizeof(aq::graphics::VertexData), vertexBuffer);
			indexBuffer_  = GraphicsDevice::Get().CreateIndexBuffer(indexNum, indexBuffer);
			indicesSize_  = indexNum;

			Initialize(shaderType);
		}


		void StaticMesh::InitializeShared(std::shared_ptr<IVertexBuffer> vertexBuffer,
		                                  std::shared_ptr<IIndexBuffer>  indexBuffer,
		                                  const uint32_t indexCount,
		                                  const ShaderType shaderType)
		{
			isInitialized_ = false;
			if (!vertexBuffer || !indexBuffer || indexCount == 0) return;

			vertexBuffer_ = std::move(vertexBuffer);
			indexBuffer_  = std::move(indexBuffer);
			indicesSize_  = indexCount;

			Initialize(shaderType);
		}


		void StaticMesh::InitializeDynamic(const void* vb, const uint32_t vCount,
		                                   const void* ib, const uint32_t iCount,
		                                   const ShaderType shaderType)
		{
			isInitialized_ = false;
			if (!vb || vCount == 0 || !ib || iCount == 0) return;
			vertexBuffer_ = GraphicsDevice::Get().CreateDynamicVertexBuffer(vCount, sizeof(VertexData), vb);
			indexBuffer_  = GraphicsDevice::Get().CreateIndexBuffer(iCount, ib);
			indicesSize_  = iCount;
			Initialize(shaderType);
		}

		void StaticMesh::UpdateVertices(const VertexData* verts, uint32_t count)
		{
			if (!vertexBuffer_) return;
			vertexBuffer_->Update(verts, count * sizeof(VertexData));
		}

		void StaticMesh::Initialize(const ShaderType shaderType)
		{
			shaderType_ = shaderType;
			const ShaderInformation& info = shaderInformations[static_cast<uint8_t>(shaderType)];
			vsShaderResource_ = aq::res::ResourceManager::Get().LoadShader(info.vsFilePath, info.vsFuncName, IShader::ShaderType::VS);
			psShaderResource_ = aq::res::ResourceManager::Get().LoadShader(info.psFilePath, info.psFuncName, IShader::ShaderType::PS);

			// G-Buffer PS はディファード対象シェーダーのみロード（パスが nullptr なら forward-only）
			if (info.gbufferPSFilePath != nullptr)
			{
				gbufferPSShaderResource_ = aq::res::ResourceManager::Get().LoadShader(
					info.gbufferPSFilePath, info.gbufferPSFuncName, IShader::ShaderType::PS);
			}
			else
			{
				gbufferPSShaderResource_.reset();
			}

			const bool hasAlbedo = gpuResources_[static_cast<uint32_t>(rendering::TextureSlot::Albedo)] != nullptr;
			if (hasAlbedo)
			{
				SamplerDesc samplerDesc;
				samplerDesc.filter   = FilterMode::MinMagMipLinear;
				samplerDesc.addressU = AddressMode::Clamp;
				samplerDesc.addressV = AddressMode::Clamp;
				samplerDesc.addressW = AddressMode::Clamp;
				samplerState_ = GraphicsDevice::Get().CreateSamplerState(samplerDesc);
			}

			isInitialized_ = vertexBuffer_ && indexBuffer_;
		}


		void StaticMesh::SetLocalMatrix(const math::Matrix4x4& localMatrix)
		{
			localMatrix_ = localMatrix;
		}


		void StaticMesh::Update(const math::Vector3& translation, const math::Quaternion& rotation, const math::Vector3& scale)
		{
			math::Matrix4x4 scaleMatrix, rotationMatrix, translationMatrix, localScaleMatrix, localRotationMatrix;
			scaleMatrix.MakeScaling(scale);
			rotationMatrix.MakeRotationFromQuaternion(rotation);
			translationMatrix.MakeTranslation(translation);
			localScaleMatrix.Mull(localMatrix_, scaleMatrix);
			localRotationMatrix.Mull(localScaleMatrix, rotationMatrix);
			worldMatrix_.Mull(localRotationMatrix, translationMatrix);
		}


		void StaticMesh::SetTexture(rendering::TextureSlot slot, aq::res::RefGPUResource resource)
		{
			const uint32_t idx = static_cast<uint32_t>(slot);
			gpuResources_[idx] = resource;
			textureOverrides_[idx].reset();

			// Normal/Specular/Emissive フラグを自動更新
			MaterialFlags flag = MatFlag_HasNormal;
			switch (slot)
			{
			case rendering::TextureSlot::Normal:   flag = MatFlag_HasNormal;   break;
			case rendering::TextureSlot::Specular: flag = MatFlag_HasSpecular; break;
			case rendering::TextureSlot::Emissive: flag = MatFlag_HasEmissive; break;
			default: return;
			}
			SetMaterialFlag(flag, resource != nullptr);
		}

		void StaticMesh::SetTextureOverride(rendering::TextureSlot slot, std::shared_ptr<IShaderResourceView> srv)
		{
			textureOverrides_[static_cast<uint32_t>(slot)] = std::move(srv);
		}


		void StaticMesh::ClearTextureOverride(rendering::TextureSlot slot)
		{
			textureOverrides_[static_cast<uint32_t>(slot)].reset();
		}


		void StaticMesh::SetLocalBounds(const math::AABB& aabb)
		{
			localBounds_    = aabb;
			hasLocalBounds_ = true;
		}


		bool StaticMesh::FillRenderItem(rendering::RenderItem& item) const
		{
			// PBR 系は pbrMaterialCB_ を GPU に送る（memcpy で型安全に転送）
			const bool isPBR = shaderType_ == ShaderType::PBRLit ||
			                   shaderType_ == ShaderType::TerrainPBRLit;
			const bool ok = isPBR
				? FillRenderItemBase(item, isInitialized_,
				      vsShaderResource_, psShaderResource_,
				      vertexBuffer_, indexBuffer_, samplerState_,
				      gpuResources_, indicesSize_, worldMatrix_, pbrMaterialCB_)
				: FillRenderItemBase(item, isInitialized_,
				      vsShaderResource_, psShaderResource_,
				      vertexBuffer_, indexBuffer_, samplerState_,
				      gpuResources_, indicesSize_, worldMatrix_, materialCB_);
			if (!ok)
				return false;

			for (uint32_t slot = 0; slot < static_cast<uint32_t>(rendering::TextureSlot::Count); ++slot)
			{
				if (textureOverrides_[slot])
					item.textures[slot] = textureOverrides_[slot];
			}

			item.castShadow    = castShadow_;
			item.receiveShadow = receiveShadow_;
			item.translucent   = translucent_;

			// カリング用ローカル AABB。MeshResource 経由ならリソースが持つ AABB を使う。
			// 生バッファ初期化 (InitializeShared / InitializeDynamic 等) では meshResource_ が
			// 無いため、SetLocalBounds で明示指定された場合のみバウンディングを渡す。
			// 未指定なら従来どおり hasBounds = false のままでフラスタムカリングの対象外となる。
			if (meshResource_)
			{
				item.localBounds = meshResource_->GetLocalAABB();
				item.hasBounds   = true;

				// クラスタカリング用データ (リソースを alias して寿命を繋ぐ)
				if (cullIndexBuffer_)
				{
					item.cullIndexBuffer  = cullIndexBuffer_;
					item.clusters         = std::shared_ptr<const std::vector<MeshCluster>>(
						meshResource_, &meshResource_->GetClusters());
					item.reorderedIndices = std::shared_ptr<const std::vector<uint32_t>>(
						meshResource_, &meshResource_->GetReorderedIndices());
				}
				// GPU 駆動クラスタカリング用バッファ
				if (gpuClusterBuffers_.Valid())
				{
					item.gpuClusters   = gpuClusterBuffers_.clusters;
					item.gpuSrcIndices = gpuClusterBuffers_.srcIndices;
					item.gpuOutIndices = gpuClusterBuffers_.outIndices;
					item.gpuArgs       = gpuClusterBuffers_.args;
					item.clusterCount  = gpuClusterBuffers_.clusterCount;
				}
			}
			else if (hasLocalBounds_)
			{
				item.localBounds = localBounds_;
				item.hasBounds   = true;
			}

			// ディファード対象なら G-Buffer PS をセット（エイリアシングで寿命を繋げる）
			if (gbufferPSShaderResource_ && gbufferPSShaderResource_->IsCompleted())
			{
				IShader* rawPS = gbufferPSShaderResource_->GetShader();
				item.gbufferPS = rawPS
					? std::shared_ptr<IShader>(gbufferPSShaderResource_, rawPS)
					: nullptr;
			}
			else
			{
				item.gbufferPS.reset();
			}

			// TerrainLit / TerrainPBRLit は t1 (layer0/grass) を必ず sample するため、
			// t1 が未ロードなら描画をスキップする。HasSplatMap の有無に依存しない。
			if (shaderType_ == ShaderType::TerrainLit || shaderType_ == ShaderType::TerrainPBRLit)
			{
				if (!item.textures[static_cast<uint32_t>(rendering::TextureSlot::Normal)])
					return false;
			}

			// HasSplatMap が要求されている場合: t0/t2/t3 のいずれかが未ロードなら
			// フラグを draw item だけ落として grass 単色で安全描画。
			// materialCB_ 本体は変更せず、次フレームに SRV が揃えば自動的に復活する。
			if (materialCB_.flags & static_cast<uint32_t>(MatFlag_HasSplatMap))
			{
				const bool t0 = item.textures[static_cast<uint32_t>(rendering::TextureSlot::Albedo)]   != nullptr;
				const bool t2 = item.textures[static_cast<uint32_t>(rendering::TextureSlot::Specular)] != nullptr;
				const bool t3 = item.textures[static_cast<uint32_t>(rendering::TextureSlot::Emissive)] != nullptr;
				if (!t0 || !t2 || !t3)
					item.materialCB.flags &= ~static_cast<uint32_t>(MatFlag_HasSplatMap);
			}
			return true;
		}
	}
}
