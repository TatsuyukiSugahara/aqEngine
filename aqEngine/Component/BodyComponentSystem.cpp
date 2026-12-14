#include "aq.h"
#include "BodyComponentSystem.h"
#include "Component/TerrainComponent.h"
#include "Component/DecalComponent.h"
#include "Component/ParticleComponentSystem.h"
#include "Component/InstancedStaticMeshComponentSystem.h"
#include "Component/InstancedPointListComponentSystem.h"
#include "Rendering/Occlusion/IOcclusionTester.h"

namespace aq
{
	namespace ecs
	{
		namespace
		{
			// ボックスの頂点データ
			//const aq::math::Vector3 BOX_VERTEX_BUFFER[] = {
			//	aq::math::Vector3(0.5f, 0.5f, 0.5f),
			//	aq::math::Vector3(0.5f, 0.5f, -0.5f),
			//	aq::math::Vector3(0.5f, -0.5f, 0.5f),
			//	aq::math::Vector3(0.5f, -0.5f, -0.5f),
			//	aq::math::Vector3(-0.5f, 0.5f, 0.5f),
			//	aq::math::Vector3(-0.5f, 0.5f, -0.5f),
			//	aq::math::Vector3(-0.5f, -0.5f, 0.5f),
			//	aq::math::Vector3(-0.5f, -0.5f, -0.5f),
			//};

			// 面ごとに頂点を複製し、面法線を持たせた 24 頂点。頂点を 8 個で共有すると
			// 面法線が作れず、ランバート陰影を使う InstancedSimple で立体感が出ないため。
			// 各面の 4 頂点は「巻き順そのままの並び」で置いてあるので、
			// インデックスは面ごとに (0,1,2)(0,2,3) の固定パターンでよい。
			const aq::graphics::VertexData BOX_VERTEX_BUFFER[] = {
				// +X 面 (x=+0.5)
				{ aq::math::Vector3(0.5f, -0.5f, 0.5f), aq::math::Vector3(1.0f, 0.0f, 0.0f), aq::math::Vector2(0.0f, 0.0f) },
				{ aq::math::Vector3(0.5f, -0.5f, -0.5f), aq::math::Vector3(1.0f, 0.0f, 0.0f), aq::math::Vector2(0.0f, 0.0f) },
				{ aq::math::Vector3(0.5f, 0.5f, -0.5f), aq::math::Vector3(1.0f, 0.0f, 0.0f), aq::math::Vector2(0.0f, 0.0f) },
				{ aq::math::Vector3(0.5f, 0.5f, 0.5f), aq::math::Vector3(1.0f, 0.0f, 0.0f), aq::math::Vector2(0.0f, 0.0f) },
				// -X 面 (x=-0.5)
				{ aq::math::Vector3(-0.5f, 0.5f, 0.5f), aq::math::Vector3(-1.0f, 0.0f, 0.0f), aq::math::Vector2(0.0f, 0.0f) },
				{ aq::math::Vector3(-0.5f, 0.5f, -0.5f), aq::math::Vector3(-1.0f, 0.0f, 0.0f), aq::math::Vector2(0.0f, 0.0f) },
				{ aq::math::Vector3(-0.5f, -0.5f, -0.5f), aq::math::Vector3(-1.0f, 0.0f, 0.0f), aq::math::Vector2(0.0f, 0.0f) },
				{ aq::math::Vector3(-0.5f, -0.5f, 0.5f), aq::math::Vector3(-1.0f, 0.0f, 0.0f), aq::math::Vector2(0.0f, 0.0f) },
				// +Y 面 (y=+0.5)
				{ aq::math::Vector3(0.5f, 0.5f, 0.5f), aq::math::Vector3(0.0f, 1.0f, 0.0f), aq::math::Vector2(0.0f, 0.0f) },
				{ aq::math::Vector3(0.5f, 0.5f, -0.5f), aq::math::Vector3(0.0f, 1.0f, 0.0f), aq::math::Vector2(0.0f, 0.0f) },
				{ aq::math::Vector3(-0.5f, 0.5f, -0.5f), aq::math::Vector3(0.0f, 1.0f, 0.0f), aq::math::Vector2(0.0f, 0.0f) },
				{ aq::math::Vector3(-0.5f, 0.5f, 0.5f), aq::math::Vector3(0.0f, 1.0f, 0.0f), aq::math::Vector2(0.0f, 0.0f) },
				// -Y 面 (y=-0.5)
				{ aq::math::Vector3(0.5f, -0.5f, 0.5f), aq::math::Vector3(0.0f, -1.0f, 0.0f), aq::math::Vector2(0.0f, 0.0f) },
				{ aq::math::Vector3(-0.5f, -0.5f, 0.5f), aq::math::Vector3(0.0f, -1.0f, 0.0f), aq::math::Vector2(0.0f, 0.0f) },
				{ aq::math::Vector3(-0.5f, -0.5f, -0.5f), aq::math::Vector3(0.0f, -1.0f, 0.0f), aq::math::Vector2(0.0f, 0.0f) },
				{ aq::math::Vector3(0.5f, -0.5f, -0.5f), aq::math::Vector3(0.0f, -1.0f, 0.0f), aq::math::Vector2(0.0f, 0.0f) },
				// +Z 面 (z=+0.5)
				{ aq::math::Vector3(0.5f, 0.5f, 0.5f), aq::math::Vector3(0.0f, 0.0f, 1.0f), aq::math::Vector2(0.0f, 0.0f) },
				{ aq::math::Vector3(-0.5f, 0.5f, 0.5f), aq::math::Vector3(0.0f, 0.0f, 1.0f), aq::math::Vector2(0.0f, 0.0f) },
				{ aq::math::Vector3(-0.5f, -0.5f, 0.5f), aq::math::Vector3(0.0f, 0.0f, 1.0f), aq::math::Vector2(0.0f, 0.0f) },
				{ aq::math::Vector3(0.5f, -0.5f, 0.5f), aq::math::Vector3(0.0f, 0.0f, 1.0f), aq::math::Vector2(0.0f, 0.0f) },
				// -Z 面 (z=-0.5)
				{ aq::math::Vector3(0.5f, 0.5f, -0.5f), aq::math::Vector3(0.0f, 0.0f, -1.0f), aq::math::Vector2(0.0f, 0.0f) },
				{ aq::math::Vector3(0.5f, -0.5f, -0.5f), aq::math::Vector3(0.0f, 0.0f, -1.0f), aq::math::Vector2(0.0f, 0.0f) },
				{ aq::math::Vector3(-0.5f, -0.5f, -0.5f), aq::math::Vector3(0.0f, 0.0f, -1.0f), aq::math::Vector2(0.0f, 0.0f) },
				{ aq::math::Vector3(-0.5f, 0.5f, -0.5f), aq::math::Vector3(0.0f, 0.0f, -1.0f), aq::math::Vector2(0.0f, 0.0f) },
			};

			// 全面を外向き（CCW/右手系＝このエンジンの表面）に統一する。
			// 巻き順は 8 頂点版と同一。壊すと箱の一部の面がカリングされて欠けて見える。
			constexpr uint32_t BOX_INDEX_BUFFER[] = {
				0,1,2,     0,2,3,		// +X 面 (x=+0.5)
				4,5,6,     4,6,7,		// -X 面 (x=-0.5)
				8,9,10,    8,10,11,		// +Y 面 (y=+0.5)
				12,13,14,  12,14,15,	// -Y 面 (y=-0.5)
				16,17,18,  16,18,19,	// +Z 面 (z=+0.5)
				20,21,22,  20,22,23,	// -Z 面 (z=-0.5)
			};

			aq::math::Matrix4x4 MakeZUpModelLocalMatrix(float modelScale)
			{
				aq::math::Matrix4x4 axisMatrix, scaleMatrix, localMatrix;
				axisMatrix.MakeRotationX(-1.57079632679f);
				scaleMatrix.MakeScaling(aq::math::Vector3(modelScale));
				localMatrix.Mull(axisMatrix, scaleMatrix);
				return localMatrix;
			}


			// 全箱で共有するキューブ VB/IB。weak_ptr で保持し、寿命は各箱(StaticMesh の shared_ptr)が持つ。
			// Level の箱は実行時破棄されないため実行中は常に生存し、終了時(全箱破棄=デバイス破棄前)に
			// 自然解放される。これで 1 箱ごとの committed バッファ生成/破棄が無くなり、メモリが O(1) に
			// なり、実行時破棄でも GPU 使用中バッファ解放(device removed)が起きなくなる。
			std::weak_ptr<aq::graphics::IVertexBuffer> g_sharedBoxVB;
			std::weak_ptr<aq::graphics::IIndexBuffer>  g_sharedBoxIB;

			void GetSharedBoxMesh(std::shared_ptr<aq::graphics::IVertexBuffer>& outVB,
			                      std::shared_ptr<aq::graphics::IIndexBuffer>&  outIB)
			{
				outVB = g_sharedBoxVB.lock();
				outIB = g_sharedBoxIB.lock();
				if (outVB && outIB) { return; }

				outVB = aq::graphics::GraphicsDevice::Get().CreateVertexBuffer(
					ArraySize(BOX_VERTEX_BUFFER), sizeof(aq::graphics::VertexData), BOX_VERTEX_BUFFER);
				outIB = aq::graphics::GraphicsDevice::Get().CreateIndexBuffer(
					ArraySize(BOX_INDEX_BUFFER), BOX_INDEX_BUFFER);
				g_sharedBoxVB = outVB;
				g_sharedBoxIB = outIB;
			}


			// XZ セル座標を 1 個の 64bit キーへ詰める。負のセル座標も扱えるよう
			// uint32_t へ再解釈してから連結する(符号拡張で衝突させないため)。
			uint64_t MakeCellKey(const int32_t cx, const int32_t cz)
			{
				return (static_cast<uint64_t>(static_cast<uint32_t>(cx)) << 32)
				     |  static_cast<uint64_t>(static_cast<uint32_t>(cz));
			}


			// 点とワールド空間 AABB の最短距離の 2 乗。点を箱の内側へクランプして差分を取る
			// (箱の内側なら 0)。距離カリングは 2 乗のまま比較して sqrt を省く。
			float DistanceSqPointToAABB(const aq::math::Vector3& point, const aq::math::AABB& box)
			{
				const float minX = box.center.x - box.extent.x, maxX = box.center.x + box.extent.x;
				const float minY = box.center.y - box.extent.y, maxY = box.center.y + box.extent.y;
				const float minZ = box.center.z - box.extent.z, maxZ = box.center.z + box.extent.z;
				const float dx = point.x - std::fmin(std::fmax(point.x, minX), maxX);
				const float dy = point.y - std::fmin(std::fmax(point.y, minY), maxY);
				const float dz = point.z - std::fmin(std::fmax(point.z, minZ), maxZ);
				return dx * dx + dy * dy + dz * dz;
			}


			/**
			 * 描画と同じ境界(FillRenderItem が載せる localBounds × ワールド行列)をワールドの AABB にする。
			 * 読み込み前(FillRenderItem が false)・境界の無いメッシュは false
			 */
			template <typename TMesh>
			bool ComputeRenderWorldBounds(const TMesh& mesh, aq::math::AABB& out)
			{
				aq::rendering::RenderItem item;
				if (!mesh.FillRenderItem(item) || !item.hasBounds) return false;
				out = item.localBounds.Transformed(item.worldMatrix);
				return true;
			}
		}


		BoxStaticMeshComponent::BoxStaticMeshComponent()
			: componentState_(ComponentState::Loading)
		{
		}


		void BoxStaticMeshComponent::Update()
		{
			switch (componentState_)
			{
				case ComponentState::Loading:
				{
					// 全箱で 1 つのキューブ VB/IB を共有する(個別生成しない)。
					std::shared_ptr<aq::graphics::IVertexBuffer> vb;
					std::shared_ptr<aq::graphics::IIndexBuffer>  ib;
					GetSharedBoxMesh(vb, ib);
					if (useGroundDisc_) { usePBR_ = false; }   // 地面の円を優先する
					staticMesh_.InitializeShared(vb, ib, ArraySize(BOX_INDEX_BUFFER),
						useGroundDisc_ ? aq::graphics::StaticMesh::ShaderType::GroundDisc
						: usePBR_     ? aq::graphics::StaticMesh::ShaderType::PBRLit
						              : aq::graphics::StaticMesh::ShaderType::SimpleBox);
					if (useGroundDisc_)
					{
						staticMesh_.SetForwardTranslucent(true);
						staticMesh_.SetParameter(1, aq::math::Vector4(discFill_, discRingWidth_, 0.0f, 0.0f));
					}
					if (usePBR_)
					{
						// PBR の材質値は InitializeShared (= SetShaderType) の後に入れる
						staticMesh_.SetMetallic(pbrMetallic_);
						staticMesh_.SetRoughness(pbrRoughness_);
						ApplyPBRBaseColor();
						staticMesh_.SetMaterialFlag(aq::graphics::MatFlag_OccluderFade, occluderFade_);
						staticMesh_.SetMaterialFlag(aq::graphics::MatFlag_Toon, toon_);
					}
					// 共有箱は ±0.5 の単位キューブ。MeshResource 経由ではないので明示指定する
					// (これでフラスタムカリングの対象になる)。
					staticMesh_.SetLocalBounds(aq::math::AABB(
						aq::math::Vector3(0.0f, 0.0f, 0.0f),
						aq::math::Vector3(0.5f, 0.5f, 0.5f)));
					// 初期化前に SetColor された値もここで初めてマテリアルへ反映される。
					staticMesh_.SetParameter(0, color_);
					componentState_ = ComponentState::Completed;
					break;
				}
				case ComponentState::Completed:
				{
					break;
				}
			}
		}


		bool BoxStaticMeshComponent::GetWorldBounds(aq::math::AABB& out) const
		{
			if (!IsCompleted()) return false;
			return ComputeRenderWorldBounds(staticMesh_, out);
		}


		void BoxStaticMeshComponent::SetColor(const aq::math::Vector4& color)
		{
			color_ = color;
			// 初期化前は保持のみ。Update の初期化完了時にまとめて反映する。
			if (componentState_ == ComponentState::Completed)
			{
				staticMesh_.SetParameter(0, color_);
				if (usePBR_)
				{
					ApplyPBRBaseColor();
				}
			}
		}


		void BoxStaticMeshComponent::SetPBRMaterial(const float metallic, const float roughness)
		{
			// シェーダ種別は初期化時にしか決められない (StaticMesh::InitializeShared)
			if (componentState_ != ComponentState::Loading)
			{
				return;
			}
			usePBR_       = true;
			pbrMetallic_  = metallic;
			pbrRoughness_ = roughness;
		}


		void BoxStaticMeshComponent::SetOccluderFade(const bool enable)
		{
			occluderFade_ = enable;
			// 初期化前は保持のみ。Update の初期化完了時にまとめて反映する。
			if (componentState_ == ComponentState::Completed && usePBR_)
			{
				staticMesh_.SetMaterialFlag(aq::graphics::MatFlag_OccluderFade, occluderFade_);
			}
		}


		void BoxStaticMeshComponent::SetToon(const bool enable)
		{
			toon_ = enable;
			// 初期化前は保持のみ。Update の初期化完了時にまとめて反映する。
			if (componentState_ == ComponentState::Completed && usePBR_)
			{
				staticMesh_.SetMaterialFlag(aq::graphics::MatFlag_Toon, toon_);
			}
		}


		void BoxStaticMeshComponent::SetGroundDisc()
		{
			// シェーダ種別は初期化時にしか決められない
			if (componentState_ != ComponentState::Loading)
			{
				return;
			}
			useGroundDisc_ = true;
		}


		void BoxStaticMeshComponent::SetDiscParams(const float fill, const float ringWidth)
		{
			discFill_      = fill;
			discRingWidth_ = ringWidth;
			// 初期化前は保持のみ。Update の初期化完了時に反映する。
			if (componentState_ == ComponentState::Completed && useGroundDisc_)
			{
				staticMesh_.SetParameter(1, aq::math::Vector4(discFill_, discRingWidth_, 0.0f, 0.0f));
			}
		}


		void BoxStaticMeshComponent::ApplyPBRBaseColor()
		{
			auto toByte = [](const float v)
				{
					const float c = std::fmin(std::fmax(v, 0.0f), 1.0f);
					return static_cast<uint8_t>(c * 255.0f + 0.5f);
				};
			const uint8_t pixel[4] = { toByte(color_.x), toByte(color_.y), toByte(color_.z), toByte(color_.w) };

			aq::graphics::Texture2DDesc desc;
			desc.width     = 1;
			desc.height    = 1;
			desc.mipLevels = 1;
			desc.format    = aq::graphics::PixelFormat::R8G8B8A8_Unorm;

			aq::graphics::ImageData data;
			data.pixels     = pixel;
			data.rowPitch   = 4;
			data.slicePitch = 4;

			// 描画項目は shared_ptr で SRV を写すので、差し替えても実行待ちのコマンドは古いテクスチャを保持できる
			std::shared_ptr<aq::graphics::IShaderResourceView> srv =
				aq::graphics::GraphicsDevice::Get().CreateTexture2D(desc, data);
			if (srv)
			{
				staticMesh_.SetTextureOverride(aq::rendering::TextureSlot::Albedo, std::move(srv));
			}
		}


		aq::graphics::InstancedStaticMesh* BoxStaticMeshComponent::RegisterInstancedMesh(const char* name)
		{
			return RegisterInstancedMesh(name, aq::graphics::StaticMesh::ShaderType::InstancedSimple);
		}


		aq::graphics::InstancedStaticMesh* BoxStaticMeshComponent::RegisterInstancedMesh(const char* name,
		                                                                                const aq::graphics::StaticMesh::ShaderType shaderType)
		{
			// 箱ジオメトリはこの翻訳単位の無名 namespace にあるため、ゲーム側からは
			// このヘルパ経由でしかインスタンス用の共有メッシュを作れない。
			auto* mesh = aq::graphics::InstancedStaticMesh::RegisterFromData(
				name,
				BOX_VERTEX_BUFFER, ArraySize(BOX_VERTEX_BUFFER), sizeof(aq::graphics::VertexData),
				BOX_INDEX_BUFFER,  ArraySize(BOX_INDEX_BUFFER),
				shaderType);
			if (mesh == nullptr) { return nullptr; }

			// ±0.5 の単位キューブ。per-instance フラスタムカリングの対象にするため明示指定する。
			mesh->SetLocalBounds(aq::math::AABB(
				aq::math::Vector3(0.0f, 0.0f, 0.0f),
				aq::math::Vector3(0.5f, 0.5f, 0.5f)));
			return mesh;
		}

		/*******************************************/
		BakedData InstancedPointListComponent::BuildBakedData(const std::vector<InstancePoint>& points,
		                                                     const aq::math::Matrix4x4& entityWorld,
		                                                     const aq::math::AABB& meshLocalBounds,
		                                                     const float cellSize)
		{
			// 純 CPU 計算。GPU リソース・ECS・シングルトンに触れないのでワーカースレッドから呼べる。
			BakedData baked;
			if (points.empty()) { return baked; }

			// 1. 全点のワールド行列を先に作る(gather と同じ S·R·T × エンティティ行列)。
			std::vector<aq::math::Matrix4x4> worlds(points.size());
			for (size_t i = 0; i < points.size(); ++i)
			{
				const InstancePoint& p = points[i];
				aq::math::Matrix4x4 ls, lr, lt, lsr, local;
				ls.MakeScaling(p.scale);
				lr.MakeRotationFromQuaternion(p.rotation);
				lt.MakeTranslation(p.position);
				lsr.Mull(ls, lr);
				local.Mull(lsr, lt);
				worlds[i].Mull(local, entityWorld);
			}

			// 2. ワールド並進の XZ でセルへ分類する(cellSize <= 0 なら全点を1セルにまとめる)。
			std::unordered_map<uint64_t, std::vector<uint32_t>> buckets;
			for (uint32_t i = 0; i < static_cast<uint32_t>(worlds.size()); ++i)
			{
				int32_t cx = 0;
				int32_t cz = 0;
				if (cellSize > 0.0f)
				{
					cx = static_cast<int32_t>(std::floor(worlds[i]._41 / cellSize));
					cz = static_cast<int32_t>(std::floor(worlds[i]._43 / cellSize));
				}
				buckets[MakeCellKey(cx, cz)].push_back(i);
			}

			// 3. セルごとに連続領域へ並べ、セルのワールド AABB(メッシュの大きさ込み)を求める。
			baked.instances.reserve(points.size());
			baked.cells.reserve(buckets.size());
			for (const auto& bucket : buckets)
			{
				if (bucket.second.empty()) { continue; }   // 空セルは持たない

				BakedCell cell;
				cell.offset = static_cast<uint32_t>(baked.instances.size());
				cell.count  = static_cast<uint32_t>(bucket.second.size());

				aq::math::AABBBuilder builder;
				for (const uint32_t index : bucket.second)
				{
					const aq::math::Matrix4x4& world = worlds[index];
					const aq::math::AABB worldBox = meshLocalBounds.Transformed(world);
					builder.Add(worldBox.center - worldBox.extent);
					builder.Add(worldBox.center + worldBox.extent);

					// 格納形式は AddInstance と同一(転置済みワールド行列 + 色)。
					aq::graphics::InstancedStaticMesh::InstanceData data;
					data.world = world;
					data.world.Transpose();
					data.color = points[index].color;
					baked.instances.push_back(data);
				}
				cell.bounds = builder.Build();
				baked.cells.push_back(cell);
			}
			return baked;
		}


		void InstancedPointListComponent::BakeStatic(const aq::math::Matrix4x4& entityWorld,
		                                             const aq::math::AABB& meshLocalBounds, const float cellSize)
		{
			SetBakedData(BuildBakedData(instancePoints_, entityWorld, meshLocalBounds, cellSize));
			// ベイク済みデータが正なので、変換元(44B/本)は容量ごと解放する。
			std::vector<InstancePoint>().swap(instancePoints_);
		}

		/*******************************************/
		StaticMeshComponent::StaticMeshComponent()
			: componentState_(ComponentState::Invalid)
			, modelPath_()
			, texturePath_()
			, modelLocalMatrix_(MakeZUpModelLocalMatrix(0.05f))
			, textureLoadRequested_(false)
			, shaderType_(aq::graphics::StaticMesh::ShaderType::ModelLit)
		{
		}


		void StaticMeshComponent::SetModelPath(const char* modelPath, const char* texturePath)
		{
			modelPath_ = modelPath ? modelPath : "";
			texturePath_ = texturePath ? texturePath : "";
			meshResouce_.reset();
			for (auto& r : gpuResources_) r.reset();
			textureLoadRequested_ = false;
			componentState_ = modelPath_.empty() ? ComponentState::Invalid : ComponentState::LoadRequest;
		}
		void StaticMeshComponent::SetModelLocalMatrix(const aq::math::Matrix4x4& localMatrix)
		{
			modelLocalMatrix_ = localMatrix;
			if (componentState_ == ComponentState::Completed) {
				staticMesh_.SetLocalMatrix(modelLocalMatrix_);
			}
		}

		bool StaticMeshComponent::GetWorldBounds(aq::math::AABB& out) const
		{
			if (!IsCompleted()) return false;
			return ComputeRenderWorldBounds(staticMesh_, out);
		}


		void StaticMeshComponent::Update()
		{
			switch (componentState_)
			{
				case ComponentState::Invalid:
				{
					break;
				}
				case ComponentState::LoadRequest:
				{
					meshResouce_ = aq::res::ResourceManager::Get().Load<aq::res::MeshResource>(modelPath_.c_str());
					for (auto& r : gpuResources_) r.reset();
					textureLoadRequested_ = false;
					componentState_ = ComponentState::Loading;
					[[fallthrough]];
				}
				case ComponentState::Loading:
				{
					if (!meshResouce_ || meshResouce_->IsFailed()) {
						componentState_ = ComponentState::Invalid;
						break;
					}
					if (!meshResouce_->IsCompleted()) {
						break;
					}

					// メッシュ完了後にテクスチャリクエストを一括発行
					if (!textureLoadRequested_) {
						using Slot = aq::rendering::TextureSlot;
						auto& rm = aq::res::ResourceManager::Get();
						const auto& mat = meshResouce_->GetMaterial();

						// アルベド: SetModelPath で上書き指定があればそちらを優先
						const std::string& albedoPath = texturePath_.empty() ? mat.albedo : texturePath_;
						if (!albedoPath.empty())
							gpuResources_[static_cast<uint32_t>(Slot::Albedo)] = rm.Load<aq::res::GPUResource>(albedoPath.c_str());

						// 法線マップ: SetNormalMapPath で指定があればそちらを優先(SetTexture が MatFlag_HasNormal を立てる)
						const std::string& normalPath = normalMapPath_.empty() ? mat.normal : normalMapPath_;
						if (!normalPath.empty())
							gpuResources_[static_cast<uint32_t>(Slot::Normal)] = rm.Load<aq::res::GPUResource>(normalPath.c_str());

						// slot 2: PBR は metallicRoughness、forward は specular
						const bool isPBR = shaderType_ == aq::graphics::StaticMesh::ShaderType::PBRLit ||
						                   shaderType_ == aq::graphics::StaticMesh::ShaderType::TerrainPBRLit;
						if (isPBR) {
							if (!metallicRoughnessPath_.empty())
								gpuResources_[static_cast<uint32_t>(Slot::MetallicRoughness)] =
									rm.Load<aq::res::GPUResource>(metallicRoughnessPath_.c_str());
						} else {
							if (!mat.specular.empty())
								gpuResources_[static_cast<uint32_t>(Slot::Specular)] =
									rm.Load<aq::res::GPUResource>(mat.specular.c_str());
						}

						textureLoadRequested_ = true;
					}

					// 全テクスチャの完了を待つ
					bool anyPending = false;
					for (auto& r : gpuResources_) {
						if (!r) continue;
						if (r->IsFailed()) { r.reset(); continue; }
						if (!r->IsCompleted()) { anyPending = true; }
					}
					if (anyPending) break;

					// 初期化: アルベドで Initialize → 追加スロットを SetTexture
					using Slot = aq::rendering::TextureSlot;
					staticMesh_.SetLocalMatrix(modelLocalMatrix_);
					staticMesh_.Initialize(meshResouce_, gpuResources_[static_cast<uint32_t>(Slot::Albedo)], shaderType_);

					for (uint32_t i = static_cast<uint32_t>(Slot::Normal);
					     i < static_cast<uint32_t>(Slot::Count); ++i)
					{
						if (gpuResources_[i])
							staticMesh_.SetTexture(static_cast<Slot>(i), gpuResources_[i]);
					}

					componentState_ = ComponentState::Completed;
					break;
				}
				case ComponentState::Completed:
				{
					break;
				}
			}
		}

		/*******************************************/




		/*******************************************/


		namespace
		{
			aq::math::Matrix4x4 MakeZUpSkeletalLocalMatrix(float modelScale)
			{
				aq::math::Matrix4x4 axisMatrix, scaleMatrix, localMatrix;
				axisMatrix.MakeRotationX(-1.57079632679f);
				scaleMatrix.MakeScaling(aq::math::Vector3(modelScale));
				localMatrix.Mull(axisMatrix, scaleMatrix);
				return localMatrix;
			}
		}


		SkeletalMeshComponent::SkeletalMeshComponent()
			: componentState_(ComponentState::Invalid)
			, modelPath_()
			, texturePath_()
			, modelLocalMatrix_(MakeZUpSkeletalLocalMatrix(0.05f))
			, textureLoadRequested_(false)
		{
		}


		void SkeletalMeshComponent::SetModelPath(const char* modelPath, const char* texturePath)
		{
			modelPath_   = modelPath  ? modelPath  : "";
			texturePath_ = texturePath ? texturePath : "";
			skeletalMeshResource_.reset();
			for (auto& r : gpuResources_) r.reset();
			textureLoadRequested_ = false;
			componentState_ = modelPath_.empty() ? ComponentState::Invalid : ComponentState::LoadRequest;
		}


		void SkeletalMeshComponent::SetModelLocalMatrix(const aq::math::Matrix4x4& localMatrix)
		{
			modelLocalMatrix_ = localMatrix;
			if (componentState_ == ComponentState::Completed) {
				skeletalMesh_.SetLocalMatrix(modelLocalMatrix_);
			}
		}


		bool SkeletalMeshComponent::GetWorldBounds(aq::math::AABB& out) const
		{
			// SkeletalMesh::FillRenderItem がバインドポーズの AABB を 1.5 倍にしたもの(描画のカリングと同じ)
			if (!IsCompleted()) return false;
			return ComputeRenderWorldBounds(skeletalMesh_, out);
		}


		void SkeletalMeshComponent::Update()
		{
			switch (componentState_)
			{
				case ComponentState::Invalid:
					break;

				case ComponentState::LoadRequest:
				{
					skeletalMeshResource_ = aq::res::ResourceManager::Get().Load<aq::res::SkeletalMeshResource>(modelPath_.c_str());
					for (auto& r : gpuResources_) r.reset();
					textureLoadRequested_ = false;
					componentState_ = ComponentState::Loading;
					/* Fallthrough */
				}
				case ComponentState::Loading:
				{
					if (!skeletalMeshResource_ || skeletalMeshResource_->IsFailed()) {
						componentState_ = ComponentState::Invalid;
						break;
					}
					if (!skeletalMeshResource_->IsCompleted()) break;

					if (!textureLoadRequested_) {
						using Slot = aq::rendering::TextureSlot;
						auto& rm = aq::res::ResourceManager::Get();
						const auto& mat = skeletalMeshResource_->GetMaterial();

						const std::string& albedoPath = texturePath_.empty() ? mat.albedo : texturePath_;
						if (!albedoPath.empty())
							gpuResources_[static_cast<uint32_t>(Slot::Albedo)] = rm.Load<aq::res::GPUResource>(albedoPath.c_str());
						// 法線マップ: SetNormalMapPath で指定があればそちらを優先(SetTexture が MatFlag_HasNormal を立てる)
						const std::string& normalPath = normalMapPath_.empty() ? mat.normal : normalMapPath_;
						if (!normalPath.empty())
							gpuResources_[static_cast<uint32_t>(Slot::Normal)] = rm.Load<aq::res::GPUResource>(normalPath.c_str());

						// slot 2: PBR は metallicRoughness、forward は specular
						if (shaderType_ == aq::graphics::SkeletalMesh::ShaderType::SkeletalPBRLit) {
							if (!metallicRoughnessPath_.empty())
								gpuResources_[static_cast<uint32_t>(Slot::MetallicRoughness)] =
									rm.Load<aq::res::GPUResource>(metallicRoughnessPath_.c_str());
						} else {
							if (!mat.specular.empty())
								gpuResources_[static_cast<uint32_t>(Slot::Specular)] =
									rm.Load<aq::res::GPUResource>(mat.specular.c_str());
						}

						textureLoadRequested_ = true;
					}

					bool anyPending = false;
					for (auto& r : gpuResources_) {
						if (!r) continue;
						if (r->IsFailed()) { r.reset(); continue; }
						if (!r->IsCompleted()) anyPending = true;
					}
					if (anyPending) break;

					using Slot = aq::rendering::TextureSlot;
					skeletalMesh_.SetLocalMatrix(modelLocalMatrix_);
					skeletalMesh_.Initialize(
						skeletalMeshResource_,
						gpuResources_[static_cast<uint32_t>(Slot::Albedo)],
						shaderType_);

					for (uint32_t i = static_cast<uint32_t>(Slot::Normal);
					     i < static_cast<uint32_t>(Slot::Count); ++i)
					{
						if (gpuResources_[i])
							skeletalMesh_.SetTexture(static_cast<Slot>(i), gpuResources_[i]);
					}

					componentState_ = ComponentState::Completed;
					break;
				}
				case ComponentState::Completed:
					break;
			}
		}


		/*******************************************/


		RenderSystem* RenderSystem::instance_ = nullptr;
		bool          RenderSystem::instanceGatherDone_    = false;
		bool          RenderSystem::frustumCullingEnabled_ = true;
		uint32_t      RenderSystem::cullingTotalCount_     = 0;
		uint32_t      RenderSystem::cullingVisibleCount_   = 0;

		const aq::rendering::IOcclusionTester* RenderSystem::occlusionTester_ = nullptr;
		bool          RenderSystem::occlusionCullingEnabled_ = true;
		uint32_t      RenderSystem::occludedCount_           = 0;

		bool          RenderSystem::clusterStatsEnabled_  = false;  // 既定OFF: CPU方式は小メッシュで割に合わない
		uint32_t      RenderSystem::clusterTotal_         = 0;
		uint32_t      RenderSystem::clusterVisible_       = 0;
		uint32_t      RenderSystem::clusterTriTotal_      = 0;
		uint32_t      RenderSystem::clusterTriVisible_    = 0;
		uint32_t      RenderSystem::clusterConeUsable_    = 0;
		uint32_t      RenderSystem::clusterBackface_      = 0;


		RenderSystem::RenderSystem()
		{
			instance_ = this;
		}


		RenderSystem::~RenderSystem()
		{
			instance_ = nullptr;
		}


		void RenderSystem::Update()
		{
			// フレーム境界のリセット点。Update は毎フレーム 1 回だけ呼ばれ、
			// 同フレームの BuildRenderFrame (オフスクリーン→メイン) より必ず先に走る。
			instanceGatherDone_ = false;

			aq::ecs::Foreach<TransformComponent, HierarchicalTransformComponent, BoxStaticMeshComponent>(
				[](const aq::ecs::Entity&, TransformComponent*, HierarchicalTransformComponent* hierarchicalTransformComponent, BoxStaticMeshComponent* boxStaticMeshComponent)
				{
					boxStaticMeshComponent->Update();
					boxStaticMeshComponent->GetStaticMesh()->Update(
						hierarchicalTransformComponent->transform.position,
						hierarchicalTransformComponent->transform.rotation,
						hierarchicalTransformComponent->transform.scale);
				});

			aq::ecs::Foreach<TransformComponent, HierarchicalTransformComponent, StaticMeshComponent>(
				[](const aq::ecs::Entity&, TransformComponent*, HierarchicalTransformComponent* hierarchicalTransformComponent, StaticMeshComponent* staticMeshComponent)
				{
					staticMeshComponent->Update();
					if (staticMeshComponent->IsCompleted()) {
						staticMeshComponent->GetStaticMesh()->Update(
							hierarchicalTransformComponent->transform.position,
							hierarchicalTransformComponent->transform.rotation,
							hierarchicalTransformComponent->transform.scale);
					}
				});

			aq::ecs::Foreach<TransformComponent, HierarchicalTransformComponent, SkeletalMeshComponent>(
				[](const aq::ecs::Entity&, TransformComponent*, HierarchicalTransformComponent* hierarchicalTransformComponent, SkeletalMeshComponent* skeletalMeshComponent)
				{
					skeletalMeshComponent->Update();
					if (skeletalMeshComponent->IsCompleted()) {
						skeletalMeshComponent->GetSkeletalMesh()->Update(
							hierarchicalTransformComponent->transform.position,
							hierarchicalTransformComponent->transform.rotation,
							hierarchicalTransformComponent->transform.scale);
					}
				});

			aq::ecs::Foreach<TransformComponent, HierarchicalTransformComponent, TerrainComponent>(
				[](const aq::ecs::Entity&, TransformComponent*, HierarchicalTransformComponent* hierarchicalTransformComponent, TerrainComponent* terrainComponent)
				{
					if (terrainComponent->IsCompleted()) {
						terrainComponent->GetChunk()->Update(
							hierarchicalTransformComponent->transform.position,
							hierarchicalTransformComponent->transform.rotation,
							hierarchicalTransformComponent->transform.scale);
					}
				});

			aq::ecs::Foreach<TransformComponent, HierarchicalTransformComponent, OceanComponent>(
				[](const aq::ecs::Entity&, TransformComponent*, HierarchicalTransformComponent* hierarchicalTransformComponent, OceanComponent* oceanComponent)
				{
					if (oceanComponent->IsCompleted()) {
						oceanComponent->GetMesh()->Update(
							hierarchicalTransformComponent->transform.position,
							hierarchicalTransformComponent->transform.rotation,
							hierarchicalTransformComponent->transform.scale);
					}
				});

			aq::ecs::Foreach<DecalComponent>(
				[](const aq::ecs::Entity&, DecalComponent* decalComponent)
				{
					decalComponent->Update();
				});
		}


		void RenderSystem::BuildRenderFrame(aq::rendering::RenderFrame& frame)
		{
			BuildRenderFrame(frame, CameraType::Main);
		}


		void RenderSystem::BuildRenderFrame(aq::rendering::RenderFrame& frame, aq::CameraType cameraType)
		{
			// Main のときだけカリングと統計を有効にする従来挙動を維持する。
			const bool isMain = (cameraType == CameraType::Main);
			BuildRenderFrame(frame, *CameraManager::Get().GetCamera(cameraType), isMain, isMain, isMain);
		}


		void RenderSystem::BuildRenderFrame(aq::rendering::RenderFrame& frame, const aq::Camera& viewCamera,
		                                    const bool enableFrustumCulling, const bool enableOcclusion,
		                                    const bool updateStats, const bool gatherInstances)
		{
			const auto* camera = &viewCamera;
			frame.camera.viewMatrix       = camera->GetViewMatrix();
			frame.camera.projectionMatrix = camera->GetProjectionMatrix();
			frame.camera.position         = camera->GetPosition();
			frame.camera.nearZ            = camera->GetNear();
			frame.camera.farZ             = camera->GetFar();

			// 現在の方針: 同じ描画対象を指定カメラから映す。
			// カメラごとに描画対象を絞りたい場合は RenderItem / Component 側に
			// RenderLayer 等を追加して検討する。

			// --- フラスタムカリング 準備 ---
			// 指定カメラの視錐台でアイテムを絞る。バウンディング未確定 (hasBounds==false)
			// のアイテムは保守的に常に可視とする。影 (castShadow) はライト視錐台で別途
			// 判定すべきため、ここではカメラ視錐台で切らない。
			math::Frustum frustum;
			frustum.FromViewProjection(camera->GetViewProjectionMatrix());
			const bool cullEnabled = frustumCullingEnabled_ && enableFrustumCulling;

			// オクリュージョン用 viewProj (= view * projection) と near/far
			const math::Matrix4x4 viewProj = camera->GetViewProjectionMatrix();
			const float occNear = camera->GetNear();
			const float occFar  = camera->GetFar();
			const bool occEnabled = occlusionCullingEnabled_ && (occlusionTester_ != nullptr)
			                      && enableOcclusion;

			uint32_t cullTotal   = 0;
			uint32_t cullVisible = 0;
			uint32_t occluded    = 0;
			auto isVisible = [&](const aq::rendering::RenderItem& item) -> bool
			{
				if (!cullEnabled || !item.hasBounds) return true;
				if (item.castShadow) return true;  // 影はライト視錐台で別途判定するため切らない
				++cullTotal;
				const math::AABB worldBox = item.localBounds.Transformed(item.worldMatrix);
				if (!frustum.Intersects(worldBox)) return false;  // 視錐台外
				// 視錐台内 → オクリュージョン判定
				if (occEnabled && occlusionTester_->IsOccluded(worldBox, viewProj, occNear, occFar))
				{
					++occluded;
					return false;
				}
				++cullVisible;
				return true;
			};

			// --- クラスタ(メッシュレット)カリング統計 ---
			// 可視アイテムのクラスタを集計し、フラスタム+バックフェース錐で削減可能な
			// 三角形量を計測する (まだ描画は減らさない・潜在効果の可視化)。
			const math::Vector3 camPos = camera->GetPosition();
			const bool clusterStats = clusterStatsEnabled_ && updateStats;
			uint32_t clTotal = 0, clVis = 0, triTotal = 0, triVis = 0;
			uint32_t coneUsable = 0, backfaceCulled = 0;
			auto accumClusters = [&](const aq::rendering::RenderItem& item,
			                         const std::vector<aq::graphics::MeshCluster>* clusters)
			{
				if (!clusterStats || !clusters) return;
				for (const aq::graphics::MeshCluster& cl : *clusters)
				{
					++clTotal;
					triTotal += cl.triCount;
					if (cl.coneCutoff < 2.0f) ++coneUsable;

					const math::AABB worldBox = aq::math::AABB(cl.center, cl.extent).Transformed(item.worldMatrix);
					const bool frustumIn = frustum.Intersects(worldBox);
					bool backface = false;
					if (frustumIn)
					{
						DirectX::XMVECTOR axis = DirectX::XMVector3Normalize(
							DirectX::XMVector3TransformNormal(cl.coneAxis, item.worldMatrix));
						math::Vector3 viewDir(worldBox.center.x - camPos.x,
						                      worldBox.center.y - camPos.y,
						                      worldBox.center.z - camPos.z);
						const float d = DirectX::XMVectorGetX(
							DirectX::XMVector3Dot(DirectX::XMVector3Normalize(viewDir), axis));
						backface = (d >= cl.coneCutoff);
					}
					if (frustumIn && !backface)
					{
						++clVis;
						triVis += cl.triCount;
					}
					else if (backface)
					{
						++backfaceCulled;
					}
				}
			};

			// SimpleBox は forward-only（G-Buffer パスなし）。PBR モードの箱は G-Buffer へ
			// (StaticMeshComponent の PBRLit と同じく、gbufferPS がない間はスキップ)
			aq::ecs::ForeachVisible<BoxStaticMeshComponent>([&frame, &isVisible](const aq::ecs::Entity&, BoxStaticMeshComponent* comp)
				{
					if (!comp->IsCompleted() || !comp->IsVisible()) return;
					aq::rendering::RenderItem item;
					if (!comp->GetStaticMesh()->FillRenderItem(item) || !isVisible(item)) return;
					if (comp->IsPBR())
					{
						if (item.gbufferPS)
							frame.items.push_back(item);
						return;
					}
					frame.forwardItems.push_back(item);
				});

			// 点群インスタンス gather: InstancedStaticMeshComponent の mesh を PointList の各点へ
			// 配置する(1エンティティが多数インスタンスを表す)。点はエンティティローカルとして扱い、
			// エンティティのワールド変換を掛ける(エンティティを回せば群全体が周回する)。
			// ここで積むのは、確定済みの視錐台で per-instance 判定するため。登録メッシュは
			// 最後に一括 Flush する(毎フレーム必ず1回)。
			// 同一フレームで 2 回目以降の要求が来た場合 (オフスクリーンパス + メインパス等) は
			// 1 回目の結果をそのまま使う。Flush は毎フレーム 1 回という不変条件を守るため。
			if (gatherInstances && !instanceGatherDone_)
			{
				instanceGatherDone_ = true;

				aq::ecs::ForeachVisible<HierarchicalTransformComponent, InstancedStaticMeshComponent, InstancedPointListComponent>(
					[&frustum, cullEnabled, camPos](const aq::ecs::Entity&, HierarchicalTransformComponent* hierarchicalTransformComponent,
					   InstancedStaticMeshComponent* meshComponent, InstancedPointListComponent* pointList)
					{
						auto* mesh = meshComponent->GetMesh();
						if (mesh == nullptr) { return; }

						// ベイク済み(静的配置)経路: 行列は事前計算済みなので、セル単位で判定して
						// ブロックごと一括追加する。エンティティのワールド行列はベイク時に
						// 織り込み済みなので、ここでは掛けない(=ベイク後は動かせない)。
						if (pointList->IsBaked())
						{
							const BakedData& baked = pointList->GetBaked();
							const float maxDrawDistance = pointList->GetMaxDrawDistance();
							const float maxDistanceSq   = maxDrawDistance * maxDrawDistance;
							for (const BakedCell& cell : baked.cells)
							{
								if (cullEnabled && !frustum.Intersects(cell.bounds)) { continue; }
								// 距離カリングはセル AABB とカメラ位置の最短距離で行う(0=無制限)。
								if (maxDrawDistance > 0.0f
								 && DistanceSqPointToAABB(camPos, cell.bounds) > maxDistanceSq) { continue; }
								mesh->AddInstances(baked.instances.data() + cell.offset, cell.count);
							}
							return;
						}

						// エンティティのワールド行列(S·R·T)。群全体の位置・向き・スケールを与える。
						aq::math::Matrix4x4 es, er, et, esr, entityWorld;
						es.MakeScaling(hierarchicalTransformComponent->transform.scale);
						er.MakeRotationFromQuaternion(hierarchicalTransformComponent->transform.rotation);
						et.MakeTranslation(hierarchicalTransformComponent->transform.position);
						esr.Mull(es, er);
						entityWorld.Mull(esr, et);

						// 明示ローカル AABB がある場合のみ per-instance フラスタム判定を行う
						// (未設定のメッシュは従来どおり常に積む)。
						const bool instanceCull = cullEnabled && mesh->HasLocalBounds();
						auto isInstanceVisible = [&](const aq::math::Matrix4x4& world) -> bool
						{
							if (!instanceCull) { return true; }
							return frustum.Intersects(mesh->GetLocalBounds().Transformed(world));
						};

						// 姿勢・非一様スケール・色付きの点があればそちらを使う。
						if (!pointList->GetInstancePoints().empty())
						{
							for (const InstancePoint& p : pointList->GetInstancePoints())
							{
								aq::math::Matrix4x4 ls, lr, lt, lsr, local, world;
								ls.MakeScaling(p.scale);
								lr.MakeRotationFromQuaternion(p.rotation);
								lt.MakeTranslation(p.position);
								lsr.Mull(ls, lr);
								local.Mull(lsr, lt);
								world.Mull(local, entityWorld);
								if (!isInstanceVisible(world)) { continue; }
								mesh->AddInstance(world, p.color);
							}
							return;
						}

						// 従来互換: 位置のみ + 全点共通の一様スケール(色は白)。
						const float s = pointList->GetScale();
						for (const aq::math::Vector3& p : pointList->GetPoints())
						{
							// ローカル: メッシュを scale して座標 p へ。世界: local · entityWorld。
							aq::math::Matrix4x4 local, world;
							local.MakeScaling(aq::math::Vector3(s));
							local._41 = p.x;   // 平行移動(行優先: 並進は第4行)
							local._42 = p.y;
							local._43 = p.z;
							world.Mull(local, entityWorld);
							if (!isInstanceVisible(world)) { continue; }
							mesh->AddInstance(world);
						}
					});

				aq::graphics::InstancedStaticMesh::FlushAllRegistered();
			}

			// インスタンス描画アイテム(1メッシュ=1ドロー)。Flush 済みの登録メッシュから収集する。
			// 風揺れ用の経過時間はここ(ゲームスレッド)で採ってアイテムへ載せる。レンダースレッドから
			// Engine のシングルトンを読まないための意図的な採取点(スレッド境界規約)。
			aq::graphics::InstancedStaticMesh::CollectRenderItems(frame.instancedItems, aq::Engine::GetTotalTime());

			// ShaderType で deferred / forward を振り分け
			aq::ecs::ForeachVisible<StaticMeshComponent>([&frame, &isVisible, &accumClusters](const aq::ecs::Entity&, StaticMeshComponent* comp)
				{
					if (!comp->IsCompleted()) return;
					aq::rendering::RenderItem item;
					if (!comp->GetStaticMesh()->FillRenderItem(item)) return;
					if (!isVisible(item)) return;
					accumClusters(item, comp->GetStaticMesh()->GetClusters());

					using ShaderType = aq::graphics::StaticMesh::ShaderType;
					switch (comp->GetStaticMesh()->GetShaderType())
					{
					case ShaderType::ModelLit:
					case ShaderType::TerrainLit:
						// gbufferPS が nullptr になったため常に forward
						frame.forwardItems.push_back(item);
						break;
					case ShaderType::PBRLit:
					case ShaderType::TerrainPBRLit:
						// gbufferPS がない間はスキップ（forward fallback は MaterialCB 誤解釈を招くため禁止）
						if (item.gbufferPS)
							frame.items.push_back(item);
						break;
					case ShaderType::NormalModel:
					case ShaderType::SimpleBox:
					case ShaderType::OceanLit:
					default:
						frame.forwardItems.push_back(item);
						break;
					}
				});

			// Terrain は deferred（ステージオブジェクトのため G-Buffer に書き込む）
			aq::ecs::ForeachVisible<TerrainComponent>([&frame, &isVisible](const aq::ecs::Entity&, TerrainComponent* comp)
				{
					if (!comp->IsCompleted()) return;
					aq::rendering::RenderItem item;
					if (comp->GetChunk()->FillRenderItem(item) && isVisible(item)) {
						if (item.gbufferPS)
							frame.items.push_back(item);
						// gbufferPS 未ロード中はスキップ（MaterialCB 誤解釈を防ぐ）
					}
				});

			// SkeletalMesh: PBR は gbufferPS がない間スキップ、それ以外は gbufferPS 有無で振り分け
			aq::ecs::ForeachVisible<SkeletalMeshComponent>([&frame, &isVisible, &accumClusters](const aq::ecs::Entity&, SkeletalMeshComponent* comp)
				{
					if (!comp->IsCompleted() || !comp->IsVisible()) return;
					aq::rendering::RenderItem item;
					if (!comp->GetSkeletalMesh()->FillRenderItem(item)) return;
					if (!isVisible(item)) return;
					accumClusters(item, comp->GetSkeletalMesh()->GetClusters());

					using ShaderType = aq::graphics::SkeletalMesh::ShaderType;
					const bool isPBR = comp->GetSkeletalMesh()->GetShaderType() == ShaderType::SkeletalPBRLit;

					if (item.gbufferPS)
						frame.items.push_back(item);
					else if (!isPBR)
						frame.forwardItems.push_back(item);
					// isPBR && !gbufferPS: gbufferPS ロード中はスキップ（MaterialCB 誤解釈を防ぐ）
				});

			// 海描画アイテム収集
			const float totalTime = aq::Engine::GetTotalTime();
			aq::ecs::ForeachVisible<OceanComponent>([&frame, totalTime, &frustum, cullEnabled](const aq::ecs::Entity&, OceanComponent* comp)
				{
					if (!comp->IsCompleted()) return;
					aq::rendering::OceanRenderItem item;
					if (!comp->GetMesh()->FillRenderItem(item, comp->GetParams(), totalTime))
						return;

					// オブジェクト単位フラスタムカリング。海は meshResource_ を持たず hasBounds=false の
					// ため isVisible を使えない。ローカルグリッド [0,size]x{0}x[0,size] を、波の最大振幅で
					// Y を、Gerstner 水平変位の保険で XZ をわずかに膨らませた保守 AABB で視錐台判定する。
					if (cullEnabled)
					{
						const auto& p = comp->GetParams();
						float ampMax = 0.0f;
						for (int i = 0; i < 4; ++i)
						{
							const float a = p.waves[i].amplitude;
							ampMax += (a < 0.0f) ? -a : a;
						}
						const float half = p.size * 0.5f;
						const math::AABB local(
							math::Vector3(half, 0.0f, half),
							math::Vector3(half + ampMax, ampMax + 0.01f, half + ampMax));
						const math::AABB worldBox = local.Transformed(item.base.worldMatrix);
						if (!frustum.Intersects(worldBox))
							return;  // 視錐台外 → 描画しない
					}

					frame.oceanItems.push_back(item);
				});

			// 投影デカール収集 (ワールド変換を使って GBuffer へ投影)
			aq::ecs::ForeachVisible<HierarchicalTransformComponent, DecalComponent>(
				[&frame](const aq::ecs::Entity&, HierarchicalTransformComponent* hierarchicalTransformComponent, DecalComponent* decalComponent)
				{
					if (!decalComponent->IsReady()) return;
					aq::rendering::DecalRenderItem item;
					if (decalComponent->FillDecalItem(item, hierarchicalTransformComponent->transform)) {
						frame.decalItems.push_back(item);
					}
				});

			// パーティクル収集 (カメラ向きビルボードを CPU 生成)。
			// カメラの右/上/前方ワールドベクトルと位置は逆ビュー行列の各行から取る。
			// 前方は StretchedBillboard の横軸算出、位置は距離ソートに使う。
			{
				const math::Matrix4x4& invView = camera->GetViewMatrixInverse();
				const math::Vector3 camRight  (invView._11, invView._12, invView._13);
				const math::Vector3 camUp     (invView._21, invView._22, invView._23);
				const math::Vector3 camForward(invView._31, invView._32, invView._33);
				const math::Vector3 camPos    (invView._41, invView._42, invView._43);
				aq::ecs::ForeachVisible<ParticleEmitterComponent>(
					[&frame, &camRight, &camUp, &camForward, &camPos](const aq::ecs::Entity&, ParticleEmitterComponent* emitter)
					{
						emitter->FillParticleItems(frame.particleItems, camRight, camUp, camForward, camPos);
					});
			}

			// カリング統計を記録 (デバッグ表示用。従来どおりメイン相当のビューのみ)
			if (updateStats)
			{
				cullingTotalCount_   = cullTotal;
				cullingVisibleCount_ = cullVisible;
				occludedCount_       = occluded;
				clusterTotal_        = clTotal;
				clusterVisible_      = clVis;
				clusterTriTotal_     = triTotal;
				clusterTriVisible_   = triVis;
				clusterConeUsable_   = coneUsable;
				clusterBackface_     = backfaceCulled;
			}
		}
	}
}
