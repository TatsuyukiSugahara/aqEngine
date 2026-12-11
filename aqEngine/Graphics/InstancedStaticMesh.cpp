#include "aq.h"
#include "InstancedStaticMesh.h"


namespace aq
{
	namespace graphics
	{
		namespace
		{
			static constexpr uint32_t INITIAL_CAPACITY = 1024;   // 動的VBの初期容量(インスタンス数)
			static constexpr int      RETIRE_FRAMES     = 8;      // 旧VBを保持するフレーム数(in-flight ぶん)

			// 登録済みメッシュ(weak_ptr。寿命はコンポーネント側 or 名前レジストリの shared_ptr が持つ)。
			std::vector<std::weak_ptr<InstancedStaticMesh>> g_registry;

			// 名前レジストリ(shared_ptr 保持=アプリ寿命で生存)。キーは名前の 32bit ハッシュ。
			std::unordered_map<uint32_t, std::shared_ptr<InstancedStaticMesh>> g_named;

			// InvalidatePath で名前レジストリから外したメッシュ(in-flight ぶん保持してから解放する)。
			// 名前レジストリが唯一の強参照なので、外した直後に破棄すると GPU が描画中の VB/IB/インスタンスVB を
			// 即解放して device removed になりうる(エンジンにフェンス連動の遅延解放が無い)。
			// 外した後は誰も AddInstance しないので Flush で instanceCount_=0 になり描画から外れ、
			// RETIRE_FRAMES 後に解放する(旧インスタンスVB の局所遅延破棄と同じ流儀)。
			struct RetiredMesh
			{
				std::shared_ptr<InstancedStaticMesh> mesh;
				int                                  framesLeft;
			};
			std::vector<RetiredMesh> g_retiredNamed;

			const char* InstancedShaderPath(StaticMesh::ShaderType type)
			{
				switch (type)
				{
				case StaticMesh::ShaderType::InstancedTextured: return "aqEngine/Assets/Shader/InstancedModelTex.fx";
				case StaticMesh::ShaderType::InstancedGrass:    return "aqEngine/Assets/Shader/InstancedGrass.fx";
				// InstancedPBRLit の forward 用(アルベドが無いとき)。アルベドがあるときの InstancedModelTex と
				// G-Buffer・影のシェーダは SetupShaders で別に読む
				case StaticMesh::ShaderType::InstancedPBRLit:   return "aqEngine/Assets/Shader/InstancedSimple.fx";
				default:                                        return "aqEngine/Assets/Shader/InstancedSimple.fx";
				}
			}

			// InstancedPBRLit の G-Buffer 用(VS + PS)・影用(VS)・forward 用のテクスチャ付き(アルベドがあるとき)
			static constexpr const char* INSTANCED_GBUFFER_SHADER_PATH  = "aqEngine/Assets/Shader/InstancedPBRGBuffer.fx";
			static constexpr const char* INSTANCED_SHADOW_SHADER_PATH   = "aqEngine/Assets/Shader/ShadowDepthInstanced.fx";
			static constexpr const char* INSTANCED_TEXTURED_SHADER_PATH = "aqEngine/Assets/Shader/InstancedModelTex.fx";

			// InstancedPBRLit の材質の既定値(インスタンス描画のライティング設計.md §4)
			static constexpr float DEFAULT_PBR_METALLIC  = 0.0f;
			static constexpr float DEFAULT_PBR_ROUGHNESS = 0.8f;
			static constexpr float DEFAULT_PBR_SPECULAR  = 0.5f;

			// SetMaterialFlag で立てられるフラグ。
			static constexpr uint32_t ALLOWED_PBR_FLAGS = PBRFlag_ReceiveShadow | PBRFlag_NoDecal | PBRFlag_OccluderFade | PBRFlag_Toon;


			std::shared_ptr<ISamplerState> CreateWrapSampler()
			{
				SamplerDesc desc;
				desc.filter   = FilterMode::MinMagMipLinear;
				desc.addressU = AddressMode::Wrap;
				desc.addressV = AddressMode::Wrap;
				desc.addressW = AddressMode::Wrap;
				return GraphicsDevice::Get().CreateSamplerState(desc);
			}


			// アルベドの無い InstancedPBRLit の t0 に差す 1x1 の白(基本色 = t0 × インスタンスの色 を色だけにする)。
			// 作り方は BoxStaticMeshComponent::ApplyPBRBaseColor と同じ。
			std::shared_ptr<IShaderResourceView> CreateWhiteTexture()
			{
				static constexpr uint8_t WHITE_PIXEL[4] = { 255, 255, 255, 255 };

				Texture2DDesc desc;
				desc.width     = 1;
				desc.height    = 1;
				desc.mipLevels = 1;
				desc.format    = PixelFormat::R8G8B8A8_Unorm;

				ImageData data;
				data.pixels     = WHITE_PIXEL;
				data.rowPitch   = 4;
				data.slicePitch = 4;
				return GraphicsDevice::Get().CreateTexture2D(desc, data);
			}
		}


		void InstancedStaticMesh::Initialize(const void* vertexBuffer, uint32_t vertexNum, uint32_t vertexStride,
		                                     const void* indexBuffer,  uint32_t indexNum,
		                                     StaticMesh::ShaderType shaderType)
		{
			vertexBuffer_ = GraphicsDevice::Get().CreateVertexBuffer(vertexNum, vertexStride, vertexBuffer);
			indexBuffer_  = GraphicsDevice::Get().CreateIndexBuffer(indexNum, indexBuffer);
			indexCount_   = indexNum;

			// 自作頂点(箱など)にはアルベドを渡す口が無い
			SetupShaders(shaderType, false);
		}


		void InstancedStaticMesh::Initialize(aq::res::RefMeshResource meshResource, aq::res::RefGPUResource albedo,
		                                     StaticMesh::ShaderType shaderType)
		{
			// メッシュは非同期ロード。VB/IB は完了後 FlushInstances(BuildGeometryIfReady)で構築する。
			pendingMesh_    = meshResource;
			albedoResource_ = albedo;

			SetupShaders(shaderType, true);

			if (albedo && !sampler_) {
				sampler_ = CreateWrapSampler();
			}
		}


		void InstancedStaticMesh::SetupShaders(const StaticMesh::ShaderType shaderType, const bool mayHaveAlbedo)
		{
			shaderType_ = shaderType;

			auto& resourceManager = aq::res::ResourceManager::Get();
			const char* path = InstancedShaderPath(shaderType);
			vs_ = resourceManager.LoadShader(path, "VSMain", IShader::ShaderType::VS);
			ps_ = resourceManager.LoadShader(path, "PSMain", IShader::ShaderType::PS);

			if (!IsPBRLit()) { return; }

			// forward 用(G-Buffer の無い構成)。アルベドはモデルの非同期ロードの後で分かることがあるので、
			// アルベドを持ちうるメッシュは InstancedModelTex も読んでおき、FillInstancedRenderItem で選ぶ
			if (mayHaveAlbedo) {
				texturedVS_ = resourceManager.LoadShader(INSTANCED_TEXTURED_SHADER_PATH, "VSMain", IShader::ShaderType::VS);
				texturedPS_ = resourceManager.LoadShader(INSTANCED_TEXTURED_SHADER_PATH, "PSMain", IShader::ShaderType::PS);
			}

			gbufferVS_ = resourceManager.LoadShader(INSTANCED_GBUFFER_SHADER_PATH, "VSMain", IShader::ShaderType::VS);
			gbufferPS_ = resourceManager.LoadShader(INSTANCED_GBUFFER_SHADER_PATH, "PSMain", IShader::ShaderType::PS);
			shadowVS_  = resourceManager.LoadShader(INSTANCED_SHADOW_SHADER_PATH,  "VSMain", IShader::ShaderType::VS);

			// G-Buffer の PS は常に t0 を読むので、アルベドが無くても白とサンプラーを差す
			whiteTexture_ = CreateWhiteTexture();
			if (!sampler_) {
				sampler_ = CreateWrapSampler();
			}

			pbrMaterialCB_           = PBRMaterialCBData{};
			pbrMaterialCB_.metallic  = DEFAULT_PBR_METALLIC;
			pbrMaterialCB_.roughness = DEFAULT_PBR_ROUGHNESS;
			pbrMaterialCB_.specular  = DEFAULT_PBR_SPECULAR;
			pbrMaterialCB_.flags     = PBRFlag_ReceiveShadow;
			pbrMaterialCB_.dither    = 1.0f;
			castShadow_              = true;
		}


		void InstancedStaticMesh::AddInstance(const math::Matrix4x4& world)
		{
			// 色指定なしは白。既存呼び出しの互換のため色付き版へ委譲する。
			AddInstance(world, math::Vector4(1.0f, 1.0f, 1.0f, 1.0f));
		}


		void InstancedStaticMesh::AddInstance(const math::Matrix4x4& world, const math::Vector4& color)
		{
			// float4x4(iWorld0..3) が CB 経路と同姿勢になるよう転置して格納する。色は非転置でそのまま。
			InstanceData data;
			data.world = world;
			data.world.Transpose();
			data.color = color;
			pendingInstances_.push_back(data);
		}


		void InstancedStaticMesh::AddInstances(const InstanceData* data, const uint32_t count)
		{
			if (data == nullptr || count == 0) { return; }
			// ベイク済み(転置・色込み)のブロックなので、変換せずそのまま連結する。
			pendingInstances_.insert(pendingInstances_.end(), data, data + count);
		}


		void InstancedStaticMesh::SetWindParams(const float strength, const float frequency, const math::Vector3& direction)
		{
			// G-Buffer の経路では b2 を材質に使うので、風の定数を積めない
			if (IsPBRLit()) {
				aq::StartupMarkf("[InstancedStaticMesh] InstancedPBRLit では風を使えないため SetWindParams を無視します");
				return;
			}

			windStrength_  = strength;
			windFrequency_ = frequency;

			// 風向は必ず正規化して持つ(シェーダ側は正規化済み前提)。ゼロベクトルなら既定の +X に戻す。
			windDirection_ = direction;
			if (!windDirection_.TryNormalize()) {
				windDirection_.Set(1.0f, 0.0f, 0.0f);
			}
			windEnabled_ = true;
		}


		void InstancedStaticMesh::SetPBRMaterial(const float metallic, const float roughness, const float specular)
		{
			if (!IsPBRLit()) { return; }
			pbrMaterialCB_.metallic  = metallic;
			pbrMaterialCB_.roughness = roughness;
			pbrMaterialCB_.specular  = specular;
		}


		void InstancedStaticMesh::SetMaterialFlag(const PBRMaterialFlags flag, const bool enable)
		{
			if (!IsPBRLit()) { return; }

			// 法線マップ等のフラグを直接立てると、束ねていないマップを読む経路になるので受け付けない
			// (法線・metallic/roughness のフラグは、SetNormalMap / SetMetallicRoughnessMap のマップを読み終えたときだけ
			//  FillInstancedRenderItem が描画項目に立てる)
			const uint32_t bit = static_cast<uint32_t>(flag);
			if (bit == 0 || (bit & ~ALLOWED_PBR_FLAGS) != 0) {
				aq::StartupMarkf("[InstancedStaticMesh] InstancedPBRLit で立てられないフラグ (0x%x) のため SetMaterialFlag を無視します", bit);
				return;
			}

			if (enable) { pbrMaterialCB_.flags |= bit; }
			else        { pbrMaterialCB_.flags &= ~bit; }
		}


		void InstancedStaticMesh::SetTranslucent(const float dither)
		{
			if (!IsPBRLit()) { return; }
			pbrMaterialCB_.dither = dither;
		}


		void InstancedStaticMesh::SetCastShadow(const bool cast)
		{
			if (!IsPBRLit()) { return; }
			castShadow_ = cast;
		}


		void InstancedStaticMesh::SetNormalMap(const char* path)
		{
			// G-Buffer の経路(t1 を束ねる)を持たないシェーダでは読まない
			if (!IsPBRLit()) {
				aq::StartupMarkf("[InstancedStaticMesh] InstancedPBRLit 以外では法線マップを使えないため SetNormalMap を無視します");
				return;
			}
			if (!path || path[0] == '\0') {
				normalMapResource_.reset();
				return;
			}
			normalMapResource_ = aq::res::ResourceManager::Get().Load<aq::res::GPUResource>(path);
		}


		void InstancedStaticMesh::SetMetallicRoughnessMap(const char* path)
		{
			// G-Buffer の経路(t2 を束ねる)を持たないシェーダでは読まない
			if (!IsPBRLit()) {
				aq::StartupMarkf("[InstancedStaticMesh] InstancedPBRLit 以外では metallic/roughness マップを使えないため SetMetallicRoughnessMap を無視します");
				return;
			}
			if (!path || path[0] == '\0') {
				metallicRoughnessMapResource_.reset();
				return;
			}
			metallicRoughnessMapResource_ = aq::res::ResourceManager::Get().Load<aq::res::GPUResource>(path);
		}


		void InstancedStaticMesh::FlushInstances()
		{
			// 遅延ロード(FBX 等)のジオメトリが完了したら VB/IB を構築する(未完なら描画されない)。
			if (pendingMesh_ && !vertexBuffer_ && pendingMesh_->IsCompleted())
			{
				if (pendingMesh_->GetVerticsSize() > 0 && pendingMesh_->GetIndicesSize() > 0) {
					vertexBuffer_ = GraphicsDevice::Get().CreateVertexBuffer(
						pendingMesh_->GetVerticsSize(), sizeof(VertexData), pendingMesh_->GetVertics()->data());
					indexBuffer_  = GraphicsDevice::Get().CreateIndexBuffer(
						pendingMesh_->GetIndicesSize(), pendingMesh_->GetIndices()->data());
					indexCount_   = pendingMesh_->GetIndicesSize();

					// アルベド未指定なら FBX 等のマテリアルからテクスチャを自動取得する。
					if (!albedoResource_ && pendingMesh_->HasTexturePath()) {
						albedoResource_ = aq::res::ResourceManager::Get().Load<aq::res::GPUResource>(
							pendingMesh_->GetTexturePath().c_str());
					}
					// テクスチャがあるのにサンプラー未作成なら作る。
					if (albedoResource_ && !sampler_) {
						sampler_ = CreateWrapSampler();
					}
				}
			}

			// 遅延破棄待ちの旧VBを計時(0 で解放)。
			for (size_t i = 0; i < retiredBuffers_.size(); )
			{
				if (--retiredBuffers_[i].framesLeft <= 0) {
					retiredBuffers_[i] = retiredBuffers_.back();
					retiredBuffers_.pop_back();
				} else {
					++i;
				}
			}

			// 毎フレーム必ず count を確定する(スキップすると過去フレームの行列で描かれるため)。
			const uint32_t count = static_cast<uint32_t>(pendingInstances_.size());
			instanceCount_ = count;
			if (count == 0) { return; }

			// 容量不足なら2倍成長・縮小なし。旧VBは in-flight 参照中なので遅延破棄へ。
			if (count > instanceCapacity_)
			{
				uint32_t newCapacity = (instanceCapacity_ == 0) ? INITIAL_CAPACITY : instanceCapacity_;
				while (newCapacity < count) { newCapacity *= 2; }

				if (instanceBuffer_) {
					retiredBuffers_.push_back({ instanceBuffer_, RETIRE_FRAMES });
				}
				instanceBuffer_   = GraphicsDevice::Get().CreateDynamicVertexBuffer(
					newCapacity, sizeof(InstanceData), nullptr);
				instanceCapacity_ = newCapacity;
			}

			if (instanceBuffer_) {
				instanceBuffer_->Update(pendingInstances_.data(), count * sizeof(InstanceData));
			}
			pendingInstances_.clear();   // capacity は保持
		}


		bool InstancedStaticMesh::FillInstancedRenderItem(rendering::InstancedRenderItem& out, const float time) const
		{
			if (instanceCount_ == 0)                              { return false; }
			if (!vertexBuffer_ || !indexBuffer_ || !instanceBuffer_) { return false; }

			// アルベドテクスチャ(任意)。完了後に SRV を alias して渡す。
			std::shared_ptr<IShaderResourceView> albedo;
			if (albedoResource_ && albedoResource_->IsCompleted()) {
				IShaderResourceView* srv = albedoResource_->GetShaderResourceView();
				if (srv) { albedo = std::shared_ptr<IShaderResourceView>(albedoResource_, srv); }
			}

			// forward 用のシェーダ。InstancedPBRLit はアルベドがあれば InstancedModelTex、無ければ InstancedSimple
			// (アルベドはモデルの非同期ロードの後で分かることがあるので、描画項目を作るたびに選ぶ)
			const bool useTextured = IsPBRLit() && albedo && texturedVS_ && texturedPS_;
			const aq::res::RefShaderResource& vsResource = useTextured ? texturedVS_ : vs_;
			const aq::res::RefShaderResource& psResource = useTextured ? texturedPS_ : ps_;
			if (!vsResource || !psResource || !vsResource->IsCompleted() || !psResource->IsCompleted()) { return false; }

			IShader* vs = vsResource->GetShader();
			IShader* ps = psResource->GetShader();
			if (!vs || !ps) { return false; }

			// G-Buffer 用は読み終わるまで描かない(読み終わる前に forward で描くと、構成によって見た目が一瞬変わる)
			if (IsPBRLit()) {
				if (!gbufferVS_ || !gbufferPS_ || !gbufferVS_->IsCompleted() || !gbufferPS_->IsCompleted()) { return false; }
			}

			out.vertexBuffer   = vertexBuffer_;
			out.instanceBuffer = instanceBuffer_;
			out.indexBuffer    = indexBuffer_;
			out.vs = std::shared_ptr<IShader>(vsResource, vs);   // リソースを alias して寿命を繋ぐ
			out.ps = std::shared_ptr<IShader>(psResource, ps);
			out.albedo  = albedo;
			out.sampler = sampler_;

			// G-Buffer の経路(InstancedPBRLit)。設定は値で写すのでレンダースレッドと競合しない
			if (IsPBRLit())
			{
				IShader* gbufferVS = gbufferVS_->GetShader();
				IShader* gbufferPS = gbufferPS_->GetShader();
				if (gbufferVS && gbufferPS) {
					out.gbufferVS = std::shared_ptr<IShader>(gbufferVS_, gbufferVS);
					out.gbufferPS = std::shared_ptr<IShader>(gbufferPS_, gbufferPS);
				}
				if (shadowVS_ && shadowVS_->IsCompleted()) {
					if (IShader* shadowVS = shadowVS_->GetShader()) {
						out.shadowVS = std::shared_ptr<IShader>(shadowVS_, shadowVS);
					}
				}
				// G-Buffer の PS は t0 × インスタンスの色を基本色にするので、アルベドが無ければ白を差す
				if (!out.albedo) { out.albedo = whiteTexture_; }
				out.materialCB = pbrMaterialCB_;
				out.castShadow = castShadow_;

				// 法線マップ・metallic/roughness マップ。読み終わったものだけを載せ、載せたときだけ
				// 描画項目の材質にフラグを立てる(束ねないマップを読むフラグを立てない。設計書 §9.2)
				if (normalMapResource_ && normalMapResource_->IsCompleted()) {
					if (IShaderResourceView* srv = normalMapResource_->GetShaderResourceView()) {
						out.normalMap = std::shared_ptr<IShaderResourceView>(normalMapResource_, srv);   // リソースを alias して寿命を繋ぐ
						out.materialCB.flags |= PBRFlag_HasNormal;
					}
				}
				if (metallicRoughnessMapResource_ && metallicRoughnessMapResource_->IsCompleted()) {
					if (IShaderResourceView* srv = metallicRoughnessMapResource_->GetShaderResourceView()) {
						out.metallicRoughnessMap = std::shared_ptr<IShaderResourceView>(metallicRoughnessMapResource_, srv);
						out.materialCB.flags |= PBRFlag_HasMetallicRoughness;
					}
				}
			}

			// 風揺れ(草など)。時刻はゲームスレッドで採った値を受け取ってそのまま載せる。
			out.windEnabled = windEnabled_;
			if (windEnabled_) {
				out.windParams.Set(time, windStrength_, windFrequency_, 0.0f);
				out.windDirection.Set(windDirection_.x, windDirection_.y, windDirection_.z, 0.0f);
			}

			out.indexCount     = indexCount_;
			out.instanceCount  = instanceCount_;
			return true;
		}


		std::shared_ptr<InstancedStaticMesh> InstancedStaticMesh::Create()
		{
			auto mesh = std::make_shared<InstancedStaticMesh>();
			g_registry.push_back(mesh);
			return mesh;
		}


		void InstancedStaticMesh::FlushAllRegistered()
		{
			// 名前レジストリから外したメッシュを計時(0 で解放)。毎フレーム 1 回ここを通る。
			for (size_t i = 0; i < g_retiredNamed.size(); )
			{
				if (--g_retiredNamed[i].framesLeft <= 0) {
					g_retiredNamed[i] = std::move(g_retiredNamed.back());
					g_retiredNamed.pop_back();
				} else {
					++i;
				}
			}

			for (size_t i = 0; i < g_registry.size(); )
			{
				if (auto mesh = g_registry[i].lock()) {
					mesh->FlushInstances();
					++i;
				} else {
					g_registry[i] = g_registry.back();
					g_registry.pop_back();
				}
			}
		}


		void InstancedStaticMesh::CollectRenderItems(std::vector<rendering::InstancedRenderItem>& out, const float time)
		{
			for (auto& weak : g_registry)
			{
				if (auto mesh = weak.lock()) {
					rendering::InstancedRenderItem item;
					if (mesh->FillInstancedRenderItem(item, time)) {
						out.push_back(std::move(item));
					}
				}
			}
		}


		void InstancedStaticMesh::RegisterNamed(const char* name, std::shared_ptr<InstancedStaticMesh> mesh)
		{
			if (!name || !mesh) { return; }
			g_named[aqHash32(name)] = std::move(mesh);
		}


		void InstancedStaticMesh::ClearNamed()
		{
			g_named.clear();
			g_retiredNamed.clear();
		}


		size_t InstancedStaticMesh::InvalidatePath(const std::string& path)
		{
			if (path.empty()) { return 0; }

			// キーは InstancedStaticMeshComponent::GetMesh が作る解決後のパス。GUID ならマニフェストで直し、
			// ResourceManager と同じく '\\' → '/'・先頭の "./" を外して比べる
			std::string normalized = aq::res::ResolveAssetReference(path);
			std::replace(normalized.begin(), normalized.end(), '\\', '/');
			if (normalized.compare(0, 2, "./") == 0) {
				normalized.erase(0, 2);
			}

			// 名前レジストリはハッシュだけを持つので、正規化前の文字列のキーでも登録されうる。両方を外す
			size_t removed = 0;
			auto retireOne = [&removed](const std::string& key)
				{
					auto it = g_named.find(aqHash32(key.c_str()));
					if (it == g_named.end()) { return; }
					if (it->second) {
						g_retiredNamed.push_back({ std::move(it->second), RETIRE_FRAMES });
					}
					g_named.erase(it);
					++removed;
				};
			retireOne(normalized);
			if (normalized != path) {
				retireOne(path);
			}
			return removed;
		}


		InstancedStaticMesh* InstancedStaticMesh::GetByName(const char* name)
		{
			if (!name) { return nullptr; }
			auto it = g_named.find(aqHash32(name));
			return (it != g_named.end()) ? it->second.get() : nullptr;
		}


		InstancedStaticMesh* InstancedStaticMesh::RegisterFromModel(const char* name, const char* modelPath,
		                                                            const char* texturePath, StaticMesh::ShaderType shaderType)
		{
			if (!name || !modelPath) { return nullptr; }
			if (auto* existing = GetByName(name)) { return existing; }   // 重複登録しない

			auto mesh = Create();
			auto meshResource = aq::res::ResourceManager::Get().Load<aq::res::MeshResource>(modelPath);
			aq::res::RefGPUResource albedo;
			if (texturePath) {
				albedo = aq::res::ResourceManager::Get().Load<aq::res::GPUResource>(texturePath);
			}
			mesh->Initialize(meshResource, albedo, shaderType);
			RegisterNamed(name, mesh);
			return mesh.get();
		}


		InstancedStaticMesh* InstancedStaticMesh::RegisterFromData(const char* name,
		                                                           const void* vertexBuffer, uint32_t vertexNum, uint32_t vertexStride,
		                                                           const void* indexBuffer,  uint32_t indexNum,
		                                                           StaticMesh::ShaderType shaderType)
		{
			if (!name) { return nullptr; }
			if (auto* existing = GetByName(name)) { return existing; }

			auto mesh = Create();
			mesh->Initialize(vertexBuffer, vertexNum, vertexStride, indexBuffer, indexNum, shaderType);
			RegisterNamed(name, mesh);
			return mesh.get();
		}
	}
}
