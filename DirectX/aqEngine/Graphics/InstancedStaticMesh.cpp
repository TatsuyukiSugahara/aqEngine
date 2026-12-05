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
				default:                                        return "aqEngine/Assets/Shader/InstancedSimple.fx";
				}
			}
		}


		void InstancedStaticMesh::Initialize(const void* vertexBuffer, uint32_t vertexNum, uint32_t vertexStride,
		                                     const void* indexBuffer,  uint32_t indexNum,
		                                     StaticMesh::ShaderType shaderType)
		{
			vertexBuffer_ = GraphicsDevice::Get().CreateVertexBuffer(vertexNum, vertexStride, vertexBuffer);
			indexBuffer_  = GraphicsDevice::Get().CreateIndexBuffer(indexNum, indexBuffer);
			indexCount_   = indexNum;

			const char* path = InstancedShaderPath(shaderType);
			vs_ = aq::res::ResourceManager::Get().LoadShader(path, "VSMain", IShader::ShaderType::VS);
			ps_ = aq::res::ResourceManager::Get().LoadShader(path, "PSMain", IShader::ShaderType::PS);
		}


		void InstancedStaticMesh::Initialize(aq::res::RefMeshResource meshResource, aq::res::RefGPUResource albedo,
		                                     StaticMesh::ShaderType shaderType)
		{
			// メッシュは非同期ロード。VB/IB は完了後 FlushInstances(BuildGeometryIfReady)で構築する。
			pendingMesh_    = meshResource;
			albedoResource_ = albedo;

			const char* path = InstancedShaderPath(shaderType);
			vs_ = aq::res::ResourceManager::Get().LoadShader(path, "VSMain", IShader::ShaderType::VS);
			ps_ = aq::res::ResourceManager::Get().LoadShader(path, "PSMain", IShader::ShaderType::PS);

			if (albedo) {
				SamplerDesc desc;
				desc.filter   = FilterMode::MinMagMipLinear;
				desc.addressU = AddressMode::Wrap;
				desc.addressV = AddressMode::Wrap;
				desc.addressW = AddressMode::Wrap;
				sampler_ = GraphicsDevice::Get().CreateSamplerState(desc);
			}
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
			windStrength_  = strength;
			windFrequency_ = frequency;

			// 風向は必ず正規化して持つ(シェーダ側は正規化済み前提)。ゼロベクトルなら既定の +X に戻す。
			windDirection_ = direction;
			if (!windDirection_.TryNormalize()) {
				windDirection_.Set(1.0f, 0.0f, 0.0f);
			}
			windEnabled_ = true;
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
						SamplerDesc desc;
						desc.filter   = FilterMode::MinMagMipLinear;
						desc.addressU = AddressMode::Wrap;
						desc.addressV = AddressMode::Wrap;
						desc.addressW = AddressMode::Wrap;
						sampler_ = GraphicsDevice::Get().CreateSamplerState(desc);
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
			if (!vs_ || !ps_ || !vs_->IsCompleted() || !ps_->IsCompleted()) { return false; }

			IShader* vs = vs_->GetShader();
			IShader* ps = ps_->GetShader();
			if (!vs || !ps) { return false; }

			out.vertexBuffer   = vertexBuffer_;
			out.instanceBuffer = instanceBuffer_;
			out.indexBuffer    = indexBuffer_;
			out.vs = std::shared_ptr<IShader>(vs_, vs);   // リソースを alias して寿命を繋ぐ
			out.ps = std::shared_ptr<IShader>(ps_, ps);

			// アルベドテクスチャ(任意)。完了後に SRV を alias して渡す。
			if (albedoResource_ && albedoResource_->IsCompleted()) {
				IShaderResourceView* srv = albedoResource_->GetShaderResourceView();
				if (srv) { out.albedo = std::shared_ptr<IShaderResourceView>(albedoResource_, srv); }
			}
			out.sampler = sampler_;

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
