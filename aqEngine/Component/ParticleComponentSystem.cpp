#include "aq.h"
#include "ParticleComponentSystem.h"
#include "Particle/ParticleRandom.h"
#include "Resource/Resource.h"
#include "Component/HierarchicalTransformComponent.h"
#include "Graphics/GraphicsDevice.h"
#include "Graphics/IShader.h"
#include <algorithm>
#include <cmath>
#include <mutex>
#ifdef AQ_DEBUG_IMGUI
#include <imgui/imgui.h>
#endif


namespace aq
{
	namespace ecs
	{
		// 焼き込み済みデータ型 (EmitterData / ScalarValue / 各 enum) は
		// aq::particle に定義されている。この翻訳単位に限って取り込む。
		using namespace aq::particle;

		namespace
		{
			using aq::math::Vector3;
			using aq::math::Vector4;

			constexpr float DEG2RAD = 3.14159265358979f / 180.0f;
			constexpr float TWO_PI  = 6.28318530717959f;
			constexpr float GRAVITY = 9.81f;


			/** エミッタ正規化時間 emitterNormT を求める。looping は折り返し、非ループはクランプ。 */
			float NormT(const EmitterData& e, float playbackTime)
			{
				float t   = playbackTime - e.startDelay;
				if (t < 0.0f) t = 0.0f;
				float dur = e.duration > 0.0f ? e.duration : 1.0f;
				if (e.looping)      t = std::fmod(t, dur);
				else if (t > dur)   t = dur;
				return t / dur;
			}


			/** shape から生成位置 (エミッタローカル) と初期方向 (単位) を求める。 */
			void SampleShape(const ShapeModule& shape, uint32_t seed, Vector3& outPos, Vector3& outDir)
			{
				if (!shape.enabled) {
					outPos = shape.position;
					outDir = Vector3(0.0f, 1.0f, 0.0f);
					return;
				}

				const float u1 = RandomUnit(seed, 0xA001u);
				const float u2 = RandomUnit(seed, 0xA002u);
				const float u3 = RandomUnit(seed, 0xA003u);

				switch (shape.type) {
				case ShapeType::Sphere:
				{
					// 単位球上の一様方向 + 半径 (radiusThickness で殻厚を近似)
					const float z = u1 * 2.0f - 1.0f;
					const float a = u2 * TWO_PI;
					const float r = std::sqrt(std::max(0.0f, 1.0f - z * z));
					outDir = Vector3(r * std::cos(a), z, r * std::sin(a));
					const float inner = 1.0f - std::max(0.0f, std::min(1.0f, shape.radiusThickness));
					const float rr = shape.radius * (inner + (1.0f - inner) * std::cbrt(u3));
					outPos = outDir * rr;
					break;
				}
				case ShapeType::Box:
				{
					outPos = Vector3((u1 - 0.5f) * shape.boxSize.x,
					                 (u2 - 0.5f) * shape.boxSize.y,
					                 (u3 - 0.5f) * shape.boxSize.z);
					outDir = Vector3(0.0f, 1.0f, 0.0f);
					break;
				}
				case ShapeType::Circle:
				{
					const float a  = u1 * TWO_PI;
					const float rr = std::sqrt(u2) * shape.radius;
					outPos = Vector3(std::cos(a) * rr, 0.0f, std::sin(a) * rr);
					outDir = Vector3(std::cos(a), 0.0f, std::sin(a));
					if (outDir.IsZero()) outDir = Vector3(0.0f, 1.0f, 0.0f);
					break;
				}
				case ShapeType::Cone:
				default:
				{
					// 底面ディスクから放出、+Y を軸に angle だけ外向きへ傾ける
					const float a  = u1 * TWO_PI;
					const float rr = std::sqrt(u2) * shape.radius;
					outPos = Vector3(std::cos(a) * rr, 0.0f, std::sin(a) * rr);
					Vector3 radial(std::cos(a), 0.0f, std::sin(a));
					const float ang = shape.angle * DEG2RAD;
					const float s = std::sin(ang);
					outDir = Vector3(radial.x * s, std::cos(ang), radial.z * s);
					outDir.Normalize();
					break;
				}
				}

				outPos = outPos + shape.position;
			}


			/** エミッタのローカル回転 (localRotationEuler, 度) を行列化する。 */
			DirectX::XMMATRIX EmitterRotation(const EmitterData& e)
			{
				return DirectX::XMMatrixRotationRollPitchYaw(
					e.localRotationEuler.x * DEG2RAD,
					e.localRotationEuler.y * DEG2RAD,
					e.localRotationEuler.z * DEG2RAD);
			}


			/** ベクトルを回転する (方向のみ・平行移動なし)。 */
			Vector3 RotateVec(const DirectX::XMMATRIX& m, const Vector3& v)
			{
				Vector3 out;
				DirectX::XMStoreFloat3(&out.vector,
					DirectX::XMVector3TransformNormal(DirectX::XMLoadFloat3(&v.vector), m));
				return out;
			}


			/** 粒子 1 個を生成してプール末尾へ積む。容量超過なら何もしない。 */
			void Spawn(ParticleEmitterRuntime& rt, const EmitterData& e,
			           float normT, const Vector3& origin, bool world,
			           const DirectX::XMMATRIX& emitterRot, const DirectX::XMMATRIX& worldRot)
			{
				if (rt.aliveCount >= rt.position.size()) return;

				const uint32_t s = Hash(rt.seedBase + rt.spawnCounter * 2654435761u);
				++rt.spawnCounter;
				const float* lut = e.curveLutPool.empty() ? nullptr : e.curveLutPool.data();

				const uint32_t i = rt.aliveCount++;
				rt.seed[i] = s;

				float life = e.initial.lifetime.Evaluate(lut, normT, RandomUnit(s, RandomItem::Lifetime));
				if (life <= 0.0f) life = 0.0001f;
				rt.lifetime[i] = life;
				rt.age[i]      = 0.0f;

				const float speed = e.initial.speed.Evaluate(lut, normT, RandomUnit(s, RandomItem::Speed));
				const Vector4 col = e.initial.color.Evaluate(RandomUnit(s, RandomItem::Color));

				// 回転: 3D Start Rotation なら軸別、そうでなければ z ロールのみ
				Vector3 rot;
				if (e.initial.rotation3D) {
					rot = Vector3(
						e.initial.rotationX.Evaluate(lut, normT, RandomUnit(s, RandomItem::RotationX)),
						e.initial.rotationY.Evaluate(lut, normT, RandomUnit(s, RandomItem::RotationY)),
						e.initial.rotationZ.Evaluate(lut, normT, RandomUnit(s, RandomItem::Rotation)));
				} else {
					rot = Vector3(0.0f, 0.0f,
						e.initial.rotation.Evaluate(lut, normT, RandomUnit(s, RandomItem::Rotation)));
				}

				// サイズ: 3D Start Size なら軸別、そうでなければ一様 (xyz 同値)
				Vector3 sz3;
				if (e.initial.size3D) {
					sz3 = Vector3(
						e.initial.sizeX.Evaluate(lut, normT, RandomUnit(s, RandomItem::Size)),
						e.initial.sizeY.Evaluate(lut, normT, RandomUnit(s, RandomItem::SizeY)),
						e.initial.sizeZ.Evaluate(lut, normT, RandomUnit(s, RandomItem::SizeZ)));
				} else {
					const float sz = e.initial.size.Evaluate(lut, normT, RandomUnit(s, RandomItem::Size));
					sz3 = Vector3(sz, sz, sz);
				}

				rt.initialSize[i]  = sz3;
				rt.initialColor[i] = col;
				rt.rotation[i]     = rot;
				rt.size[i]         = sz3;
				rt.color[i]        = col;

				// shape のサンプルはエミッタローカル。エミッタ回転でワールド軸系へ揃え、
				// ルート相対オフセット (localPosition) を加える。
				// (Unity: エミッタが X=270° 等に回っていると、ローカル上向きの放出が
				//  ワールドでは別方向になる。gravity はワールド軸なので回転はここで済ませる)
				Vector3 lpos, ldir;
				SampleShape(e.shape, s, lpos, ldir);
				// localPosition もエンティティのワールド回転で回す(向きを変えても、ルートからの位置関係が保たれる)
				lpos = RotateVec(emitterRot, lpos) + RotateVec(worldRot, e.localPosition);
				ldir = RotateVec(emitterRot, ldir);
				rt.velocity[i] = ldir * speed;
				rt.position[i] = world ? (origin + lpos) : lpos;
			}


			/** swap-remove 用に粒子 src を dst へ移す。 */
			inline void MoveParticle(ParticleEmitterRuntime& rt, uint32_t dst, uint32_t src)
			{
				rt.position[dst]     = rt.position[src];
				rt.velocity[dst]     = rt.velocity[src];
				rt.age[dst]          = rt.age[src];
				rt.lifetime[dst]     = rt.lifetime[src];
				rt.seed[dst]         = rt.seed[src];
				rt.initialSize[dst]  = rt.initialSize[src];
				rt.initialColor[dst] = rt.initialColor[src];
				rt.rotation[dst]     = rt.rotation[src];
				rt.size[dst]         = rt.size[src];
				rt.color[dst]        = rt.color[src];
			}


			/** エミッタ 1 本を dt 秒進める。emission → spawn → integrate の順。 */
			void StepEmitter(ParticleEmitterRuntime& rt, const EmitterData& e,
			                 float dt, const Vector3& origin, const DirectX::XMMATRIX& worldRot, bool playing)
			{
				// 停止中は生存粒子の更新も新規放出も行わない (SetPlaying(false) の契約。描画は残る)。
				if (!playing) return;

				const float* lut  = e.curveLutPool.empty() ? nullptr : e.curveLutPool.data();
				const bool   world = (e.simulationSpace == SimulationSpace::World);
				// エミッタの向き = アセットの localRotationEuler の外側に、エンティティのワールド回転を掛ける。
				// 回転が単位ならアセットの向きのまま。Local 空間の粒子は放出時の向きで固定される(あとから回しても付いて来ない)。
				const DirectX::XMMATRIX emitterRot = DirectX::XMMatrixMultiply(EmitterRotation(e), worldRot);

				if (playing) {
					rt.playbackTime += dt;
				}

				// 積分 (生存粒子ごと, u = age/lifetime)
				const float   normTNow   = NormT(e, rt.playbackTime);
				const Vector3 gravityDir(0.0f, -1.0f, 0.0f);
				uint32_t i = 0;
				while (i < rt.aliveCount) {
					rt.age[i] += dt;
					if (rt.age[i] >= rt.lifetime[i]) {
						const uint32_t last = --rt.aliveCount;   // swap-remove
						if (i != last) MoveParticle(rt, i, last);
						continue;
					}
					const float u = rt.age[i] / rt.lifetime[i];

					// 重力
					const float gm = e.gravityModifier.Evaluate(lut, normTNow, RandomUnit(rt.seed[i], RandomItem::GravityModifier));
					if (gm != 0.0f) rt.velocity[i] += gravityDir * (GRAVITY * gm * dt);

					// 速度の時間変化 (追加オフセットとして加算)。
					// space=Local はエミッタ空間なのでエミッタ回転でワールド軸系へ変換する
					// (例: X=270° 回転エミッタのローカル +Z はワールド +Y=上へ)。World はそのまま。
					if (e.velocityOverLifetime.enabled) {
						const float vx = e.velocityOverLifetime.linearX.Evaluate(lut, u, RandomUnit(rt.seed[i], RandomItem::VelocityX));
						const float vy = e.velocityOverLifetime.linearY.Evaluate(lut, u, RandomUnit(rt.seed[i], RandomItem::VelocityY));
						const float vz = e.velocityOverLifetime.linearZ.Evaluate(lut, u, RandomUnit(rt.seed[i], RandomItem::VelocityZ));
						Vector3 v(vx, vy, vz);
						if (e.velocityOverLifetime.space == SimulationSpace::Local)
							v = RotateVec(emitterRot, v);
						rt.position[i] += v * dt;
					}

					rt.position[i] += rt.velocity[i] * dt;

					// サイズの時間変化 (Separate Axes 時は軸別倍率)
					Vector3 sz = rt.initialSize[i];
					if (e.sizeOverLifetime.enabled) {
						if (e.sizeOverLifetime.separateAxes) {
							sz.x *= e.sizeOverLifetime.sizeX.Evaluate(lut, u, RandomUnit(rt.seed[i], RandomItem::SizeOverLifetime));
							sz.y *= e.sizeOverLifetime.sizeY.Evaluate(lut, u, RandomUnit(rt.seed[i], RandomItem::SizeOverLifetimeY));
							sz.z *= e.sizeOverLifetime.sizeZ.Evaluate(lut, u, RandomUnit(rt.seed[i], RandomItem::SizeOverLifetimeZ));
						} else {
							sz = sz * e.sizeOverLifetime.size.Evaluate(lut, u, RandomUnit(rt.seed[i], RandomItem::SizeOverLifetime));
						}
					}
					rt.size[i] = sz;

					// カラーの時間変化
					Vector4 col = rt.initialColor[i];
					if (e.colorOverLifetime.enabled)
						col = col * e.colorOverLifetime.Evaluate(u);
					rt.color[i] = col;

					// 回転の時間変化 (z ロールのみ。軸別は v1 非対応)
					if (e.rotationOverLifetime.enabled)
						rt.rotation[i].z += e.rotationOverLifetime.angularVelocity.Evaluate(lut, u, RandomUnit(rt.seed[i], RandomItem::RotationOverLifetime)) * dt;

					++i;
				}

				// 放出は死亡処理の後 (Unity と同順)。maxParticles 上限に張り付くエミッタ
				// (常駐リング/グロー等) が寿命で死んだ同一フレームに補充され、1 フレームの
				// 明滅 (ちらつき) を防ぐ。
				if (playing) {
					const float normT     = NormT(e, rt.playbackTime);
					const float localTime = rt.playbackTime - e.startDelay;
					const bool  active    = e.looping || (localTime <= e.duration);

					// 連続放出 (rateOverTime)
					if (e.emission.enabled && active && localTime >= 0.0f) {
						const float rate = e.emission.rateOverTime.Evaluate(lut, normT, 0.5f);
						if (rate > 0.0f) {
							rt.emitAccumulator += rate * dt;
							while (rt.emitAccumulator >= 1.0f) {
								rt.emitAccumulator -= 1.0f;
								Spawn(rt, e, normT, origin, world, emitterRot, worldRot);
							}
						}
					}

					// バースト (MVP: ループごとに time 到達で 1 回発火)
					if (active && localTime >= 0.0f && !e.emission.bursts.empty()) {
						const float dur   = e.duration > 0.0f ? e.duration : 1.0f;
						const float loopT = e.looping ? std::fmod(localTime, dur) : localTime;
						if (e.looping && loopT < rt.prevLoopTime) {
							std::fill(rt.burstFired.begin(), rt.burstFired.end(), uint8_t(0));
						}
						for (size_t bi = 0; bi < e.emission.bursts.size(); ++bi) {
							const EmissionBurst& b = e.emission.bursts[bi];
							if (!rt.burstFired[bi] && loopT >= b.time) {
								rt.burstFired[bi] = 1;
								const uint32_t bseed = Hash(rt.seedBase ^ static_cast<uint32_t>(bi * 0x9e3779b9u));
								if (RandomUnit(bseed, 777u) <= b.probability) {
									const float cnt = b.count.Evaluate(lut, normT, RandomUnit(bseed, RandomItem::BurstCount));
									const int n = static_cast<int>(cnt + 0.5f);
									for (int k = 0; k < n; ++k) Spawn(rt, e, normT, origin, world, emitterRot, worldRot);
								}
							}
						}
						rt.prevLoopTime = loopT;
					}
				}
			}
		} // namespace


		void ParticleEmitterRuntime::Init(const EmitterData& data, uint32_t emitterIndex)
		{
			const uint32_t cap = data.maxParticles > 0 ? static_cast<uint32_t>(data.maxParticles) : 1u;
			position.assign(cap, Vector3());
			velocity.assign(cap, Vector3());
			age.assign(cap, 0.0f);
			lifetime.assign(cap, 0.0f);
			seed.assign(cap, 0u);
			initialSize.assign(cap, Vector3());
			initialColor.assign(cap, Vector4(1.0f, 1.0f, 1.0f, 1.0f));
			rotation.assign(cap, Vector3());
			size.assign(cap, Vector3());
			color.assign(cap, Vector4(1.0f, 1.0f, 1.0f, 1.0f));

			aliveCount      = 0;
			playbackTime    = 0.0f;
			emitAccumulator = 0.0f;
			prevLoopTime    = 0.0f;
			spawnCounter    = 0;
			seedBase        = Hash(0x9e3779b9u * (emitterIndex + 1u) + 0x1234567u);
			burstFired.assign(data.emission.bursts.size(), uint8_t(0));
		}


		void ParticleEmitterComponent::SetAsset(const char* path)
		{
			assetPath_ = path ? path : "";
			runtimes_.clear();
			if (assetPath_.empty()) {
				asset_.reset();
				state_ = State::Empty;
				return;
			}
			asset_ = aq::res::ResourceManager::Get().Load<aq::res::ParticleSystemData>(assetPath_.c_str());
			state_ = State::Loading;
		}


		void ParticleEmitterComponent::Restart()
		{
			playing_ = true;
			for (ParticleEmitterRuntime& rt : runtimes_) {
				rt.aliveCount      = 0;
				rt.playbackTime    = 0.0f;
				rt.emitAccumulator = 0.0f;
				rt.prevLoopTime    = 0.0f;
				rt.spawnCounter    = 0;
				std::fill(rt.burstFired.begin(), rt.burstFired.end(), uint8_t(0));
			}
		}


		void ParticleEmitterComponent::EnsureRuntimes()
		{
			if (state_ == State::Ready) return;
			if (!asset_) return;
			if (asset_->IsFailed()) { state_ = State::Empty; return; }
			if (!asset_->IsCompleted()) return;

			const std::vector<EmitterData>& emitters = asset_->GetEmitters();
			runtimes_.resize(emitters.size());
			for (size_t i = 0; i < emitters.size(); ++i)
				runtimes_[i].Init(emitters[i], static_cast<uint32_t>(i));
			state_ = State::Ready;
		}


		namespace
		{
			/** GPU が使い終わるまで保留するバッファ (フレーム数の余裕は、飛行中フレーム + レンダースレッドの遅れ) */
			constexpr uint32_t RETIRE_FRAME_COUNT = 8;

			struct RetiredBuffers
			{
				std::shared_ptr<graphics::IVertexBuffer> vb;
				std::shared_ptr<graphics::IIndexBuffer>  ib;
				uint32_t framesLeft = RETIRE_FRAME_COUNT;
			};

			std::mutex                  gRetiredMutex;
			std::vector<RetiredBuffers> gRetired;
		}


		void ParticleEmitterRenderState::Retire()
		{
			if (!vb && !ib) return;
			RetiredBuffers r;
			r.vb = std::move(vb);
			r.ib = std::move(ib);
			vb.reset();
			ib.reset();
			quadCapacity = 0;
			std::lock_guard<std::mutex> lock(gRetiredMutex);
			gRetired.push_back(std::move(r));
		}


		ParticleEmitterRenderState& ParticleEmitterRenderState::operator=(const ParticleEmitterRenderState& o)
		{
			if (this == &o) return *this;
			Retire();
			vb = o.vb; ib = o.ib;
			quadCapacity = o.quadCapacity; vertsPerParticle = o.vertsPerParticle; idxPerParticle = o.idxPerParticle;
			return *this;
		}


		ParticleEmitterRenderState& ParticleEmitterRenderState::operator=(ParticleEmitterRenderState&& o) noexcept
		{
			if (this == &o) return *this;
			Retire();
			vb = std::move(o.vb); ib = std::move(o.ib);
			quadCapacity = o.quadCapacity; vertsPerParticle = o.vertsPerParticle; idxPerParticle = o.idxPerParticle;
			return *this;
		}


		void ParticleEmitterRenderState::ReleaseRetired()
		{
			// 解放はロックの外で行う (デストラクタが重いことがある)。
			std::vector<RetiredBuffers> release;
			{
				std::lock_guard<std::mutex> lock(gRetiredMutex);
				for (RetiredBuffers& r : gRetired) {
					if (r.framesLeft > 0) --r.framesLeft;
				}
				auto it = std::partition(gRetired.begin(), gRetired.end(), [](const RetiredBuffers& r) { return r.framesLeft > 0; });
				release.assign(std::make_move_iterator(it), std::make_move_iterator(gRetired.end()));
				gRetired.erase(it, gRetired.end());
			}
		}


		void ParticleEmitterComponent::Simulate(float dt, const aq::math::Vector3& worldOrigin,
		                                        const aq::math::Quaternion& worldRotation)
		{
			lastWorldOrigin_ = worldOrigin;
			if (state_ != State::Ready) {
				EnsureRuntimes();
				if (state_ != State::Ready) return;
			}
			const DirectX::XMMATRIX worldRot = DirectX::XMMatrixRotationQuaternion(DirectX::XMLoadFloat4(&worldRotation.vector));
			const std::vector<EmitterData>& emitters = asset_->GetEmitters();
			for (size_t i = 0; i < emitters.size() && i < runtimes_.size(); ++i)
				StepEmitter(runtimes_[i], emitters[i], dt, worldOrigin, worldRot, playing_);
		}


		bool ParticleEmitterComponent::EnsureShaders()
		{
			auto& rm = aq::res::ResourceManager::Get();
			if (!particleVs_)
				particleVs_ = rm.LoadShader("aqEngine/Assets/Shader/Particle.fx", "VSMain", graphics::IShader::ShaderType::VS);
			if (!particlePs_)
				particlePs_ = rm.LoadShader("aqEngine/Assets/Shader/Particle.fx", "PSMain", graphics::IShader::ShaderType::PS);
			if (!particlePsTextured_)
				particlePsTextured_ = rm.LoadShader("aqEngine/Assets/Shader/Particle.fx", "PSTextured", graphics::IShader::ShaderType::PS);

			// テクスチャ PS は使うエミッタが無ければ未完了でも構わないので必須にしない。
			return particleVs_ && particleVs_->IsCompleted() && particleVs_->GetShader()
			    && particlePs_ && particlePs_->IsCompleted() && particlePs_->GetShader();
		}


		std::string ParticleEmitterComponent::ResolveBundlePath(const std::string& path) const
		{
			// "Assets/…" はコンテンツルート相対としてそのまま使う (Unity パス互換)。
			if (path.rfind("Assets/", 0) == 0 || path.rfind("assets/", 0) == 0)
				return path;

			// それ以外は .particle と同じフォルダ相対 (エクスポータの Textures/・Meshes/ バンドル)。
			// 基準のフォルダは解決後の .particle のパスから取る (assetPath_ が GUID でも正しいフォルダになるように。
			// 設計書/エディタ/E13_アセットGUID.md 2.)。assetPath_ 自体は serialize される正本なので書き換えない。
			const std::string particlePath = aq::res::ResolveAssetReference(assetPath_);
			const size_t slash = particlePath.find_last_of("/\\");
			if (slash == std::string::npos)
				return path;
			return particlePath.substr(0, slash + 1) + path;
		}


		void ParticleEmitterComponent::EnsureTextures()
		{
			const std::vector<EmitterData>& emitters = asset_->GetEmitters();
			if (textures_.size() != emitters.size())
				textures_.resize(emitters.size());

			auto& rm = aq::res::ResourceManager::Get();
			for (size_t i = 0; i < emitters.size(); ++i) {
				const std::string& path = emitters[i].renderer.texture;
				if (!textures_[i] && !path.empty())
					textures_[i] = rm.Load<aq::res::GPUResource>(ResolveBundlePath(path).c_str());
			}

			if (!sampler_) {
				graphics::SamplerDesc desc;
				desc.filter   = graphics::FilterMode::MinMagMipLinear;
				desc.addressU = graphics::AddressMode::Clamp;
				desc.addressV = graphics::AddressMode::Clamp;
				desc.addressW = graphics::AddressMode::Clamp;
				sampler_ = graphics::GraphicsDevice::Get().CreateSamplerState(desc);
			}
		}


		void ParticleEmitterComponent::EnsureMeshes()
		{
			const std::vector<EmitterData>& emitters = asset_->GetEmitters();
			if (meshes_.size() != emitters.size())
				meshes_.resize(emitters.size());

			auto& rm = aq::res::ResourceManager::Get();
			for (size_t i = 0; i < emitters.size(); ++i) {
				const EmitterData& e = emitters[i];
				const std::string& path = e.renderer.mesh;
				if (e.renderer.type == RendererType::Mesh && !meshes_[i] && !path.empty())
					meshes_[i] = rm.Load<aq::res::MeshResource>(ResolveBundlePath(path).c_str());
			}
		}


		void ParticleEmitterComponent::EnsureMeshBuffers(ParticleEmitterRenderState& rs,
			uint32_t vpp, uint32_t ipp, const std::vector<uint32_t>& meshIndices, uint32_t maxParticles)
		{
			if (rs.vb && rs.ib && rs.quadCapacity >= maxParticles
			    && rs.vertsPerParticle == vpp && rs.idxPerParticle == ipp) return;
			if (maxParticles == 0 || vpp == 0 || ipp == 0) return;

			rs.Retire();
			const uint32_t vtxCount = vpp * maxParticles;
			std::vector<aq::rendering::ParticleVertex> zero(vtxCount);
			rs.vb = graphics::GraphicsDevice::Get().CreateDynamicVertexBuffer(
				vtxCount, static_cast<uint32_t>(sizeof(aq::rendering::ParticleVertex)), zero.data());

			// メッシュの index パターンを粒子ごとに頂点オフセットして敷き詰める (巻き順はそのまま)。
			std::vector<uint32_t> idx;
			idx.reserve(static_cast<size_t>(ipp) * maxParticles);
			for (uint32_t p = 0; p < maxParticles; ++p) {
				const uint32_t base = p * vpp;
				for (uint32_t j = 0; j < ipp; ++j)
					idx.push_back(base + meshIndices[j]);
			}
			rs.ib = graphics::GraphicsDevice::Get().CreateIndexBuffer(
				static_cast<uint32_t>(idx.size()), idx.data());

			rs.quadCapacity     = maxParticles;
			rs.vertsPerParticle = vpp;
			rs.idxPerParticle   = ipp;
		}


		void ParticleEmitterComponent::FillMeshEmitter(size_t emitterIndex, ParticleEmitterRenderState& rs,
			const ParticleEmitterRuntime& rt, const EmitterData& e,
			std::vector<aq::rendering::ParticleRenderItem>& out,
			aq::res::RefGPUResource texRes, graphics::IShaderResourceView* srv,
			bool textured, bool additive)
		{
			aq::res::RefMeshResource meshRes = (emitterIndex < meshes_.size()) ? meshes_[emitterIndex] : nullptr;
			if (!meshRes || !meshRes->IsCompleted()) return;   // ロード中は描かない (醜い板を出さない)

			const std::vector<graphics::VertexData>& mv = *meshRes->GetVertics();
			const std::vector<uint32_t>&             mi = *meshRes->GetIndices();
			if (mv.empty() || mi.empty()) return;

			const uint32_t vpp = static_cast<uint32_t>(mv.size());
			const uint32_t ipp = static_cast<uint32_t>(mi.size());
			EnsureMeshBuffers(rs, vpp, ipp, mi, static_cast<uint32_t>(rt.position.size()));
			if (!rs.vb || !rs.ib) return;

			const bool world = (e.simulationSpace == SimulationSpace::World);

			// エミッタのローカル回転 (度)。エフェクト根の回転は現状未適用。
			const DirectX::XMMATRIX emitterRot = DirectX::XMMatrixRotationRollPitchYaw(
				e.localRotationEuler.x * DEG2RAD, e.localRotationEuler.y * DEG2RAD, e.localRotationEuler.z * DEG2RAD);

			std::vector<aq::rendering::ParticleVertex> verts;
			verts.reserve(static_cast<size_t>(rt.aliveCount) * vpp);
			for (uint32_t p = 0; p < rt.aliveCount; ++p) {
				const Vector3 wp = world ? rt.position[p] : (lastWorldOrigin_ + rt.position[p]);
				const Vector3& sz  = rt.size[p];       // 軸別 (3D Start Size 対応)
				const Vector3& prot = rt.rotation[p];   // 軸別 (3D Start Rotation 対応)
				// RollPitchYaw は z→x→y の順に適用され Unity の Euler(ZXY) と同順
				const DirectX::XMMATRIX particleRot = DirectX::XMMatrixRotationRollPitchYaw(
					prot.x * DEG2RAD, prot.y * DEG2RAD, prot.z * DEG2RAD);
				const DirectX::XMMATRIX rot = DirectX::XMMatrixMultiply(particleRot, emitterRot);
				const DirectX::XMMATRIX m =
					DirectX::XMMatrixMultiply(
						DirectX::XMMatrixMultiply(DirectX::XMMatrixScaling(sz.x, sz.y, sz.z), rot),
						DirectX::XMMatrixTranslation(wp.x, wp.y, wp.z));

				const aq::math::Vector4& col = rt.color[p];
				const aq::math::Vector2& usc = e.renderer.uvScale;
				const aq::math::Vector2& uof = e.renderer.uvOffset;
				for (uint32_t k = 0; k < vpp; ++k) {
					aq::rendering::ParticleVertex vv;
					const DirectX::XMVECTOR pp = DirectX::XMVector3TransformCoord(
						DirectX::XMLoadFloat3(&mv[k].position.vector), m);
					DirectX::XMStoreFloat3(&vv.position.vector, pp);
					// マテリアル Tiling/Offset を適用 (uv' = off + uv * scale)
					vv.uv    = aq::math::Vector2(uof.x + mv[k].uv.x * usc.x,
					                             uof.y + mv[k].uv.y * usc.y);
					vv.color = col;
					verts.push_back(vv);
				}
			}

			aq::rendering::ParticleRenderItem item;
			item.vertexBuffer = rs.vb;
			item.indexBuffer  = rs.ib;
			// VB への書き込みはレンダースレッド (ParticleDrawCommand) に委ねる
			item.vertices = std::make_shared<std::vector<aq::rendering::ParticleVertex>>(std::move(verts));
			item.vs = std::shared_ptr<graphics::IShader>(particleVs_, particleVs_->GetShader());
			item.ps = textured
				? std::shared_ptr<graphics::IShader>(particlePsTextured_, particlePsTextured_->GetShader())
				: std::shared_ptr<graphics::IShader>(particlePs_, particlePs_->GetShader());
			if (textured) {
				item.texture      = std::shared_ptr<graphics::IShaderResourceView>(texRes, srv);
				item.samplerState = sampler_;
			}
			item.indexCount = rt.aliveCount * ipp;
			item.additive   = additive;
			out.push_back(std::move(item));
		}


		void ParticleEmitterComponent::EnsureBuffers(ParticleEmitterRenderState& rs, uint32_t quadCap)
		{
			if (rs.vb && rs.ib && rs.quadCapacity >= quadCap) return;
			if (quadCap == 0) return;

			rs.Retire();
			const uint32_t vtxCount = quadCap * 4u;
			std::vector<aq::rendering::ParticleVertex> zero(vtxCount);
			rs.vb = graphics::GraphicsDevice::Get().CreateDynamicVertexBuffer(
				vtxCount, static_cast<uint32_t>(sizeof(aq::rendering::ParticleVertex)), zero.data());

			// 頂点 0=左下 1=右下 2=左上 3=右上。D3D12 は CULL_BACK + FrontCounterClockwise=FALSE
			// (CW が表) のため、カメラから見て時計回りになる巻き順で三角形を張る (裏面カリング回避)。
			std::vector<uint32_t> idx;
			idx.reserve(quadCap * 6u);
			for (uint32_t q = 0; q < quadCap; ++q) {
				const uint32_t b = q * 4u;
				idx.push_back(b + 0); idx.push_back(b + 2); idx.push_back(b + 1);
				idx.push_back(b + 2); idx.push_back(b + 3); idx.push_back(b + 1);
			}
			rs.ib = graphics::GraphicsDevice::Get().CreateIndexBuffer(
				static_cast<uint32_t>(idx.size()), idx.data());

			rs.quadCapacity = quadCap;
		}


		void ParticleEmitterComponent::FillParticleItems(
			std::vector<aq::rendering::ParticleRenderItem>& out,
			const aq::math::Vector3& camRight,
			const aq::math::Vector3& camUp,
			const aq::math::Vector3& camForward,
			const aq::math::Vector3& camPos)
		{
			if (state_ != State::Ready) return;
			if (!EnsureShaders()) return;
			EnsureTextures();
			EnsureMeshes();

			const std::vector<EmitterData>& emitters = asset_->GetEmitters();
			if (renderStates_.size() != runtimes_.size())
				renderStates_.resize(runtimes_.size());

			// 距離ソート用 (平方距離で十分。sqrt を避ける)
			auto distSq = [](const Vector3& a, const Vector3& b)
				{
					const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
					return dx * dx + dy * dy + dz * dz;
				};

			std::vector<aq::rendering::ParticleVertex> verts;
			std::vector<Vector3>  wpos;
			std::vector<uint32_t> order;
			for (size_t i = 0; i < runtimes_.size() && i < emitters.size(); ++i) {
				ParticleEmitterRuntime& rt = runtimes_[i];
				if (rt.aliveCount == 0) continue;

				const EmitterData& e     = emitters[i];
				const float*       lut   = e.curveLutPool.data();
				const bool         world = (e.simulationSpace == SimulationSpace::World);
				const bool additive      = (e.renderer.blendMode == BlendMode::Additive);

				ParticleEmitterRenderState& rs = renderStates_[i];

				// renderer.texture (ロード完了時のみ束縛。未完了なら手続き円で描く)
				aq::res::RefGPUResource texRes = (i < textures_.size()) ? textures_[i] : nullptr;
				graphics::IShaderResourceView* srv =
					(texRes && texRes->IsCompleted()) ? texRes->GetShaderResourceView() : nullptr;
				const bool textured = (srv != nullptr)
				                    && particlePsTextured_ && particlePsTextured_->IsCompleted()
				                    && particlePsTextured_->GetShader();

				// Mesh レンダラーはメッシュ実体を粒子ごとに変換して描く (P6)。
				if (e.renderer.type == RendererType::Mesh) {
					FillMeshEmitter(i, rs, rt, e, out, texRes, srv, textured, additive);
					continue;
				}

				// --- 以降ビルボード (Billboard / StretchedBillboard) ---
				EnsureBuffers(rs, static_cast<uint32_t>(rt.position.size()));
				if (!rs.vb || !rs.ib) continue;

				// ワールド座標を先に確定 (ソートと頂点生成で共用)
				wpos.resize(rt.aliveCount);
				for (uint32_t p = 0; p < rt.aliveCount; ++p)
					wpos[p] = world ? rt.position[p] : (lastWorldOrigin_ + rt.position[p]);

				// 描画順: Alpha かつ ByDistance のときだけカメラから遠い順 (Additive は順序非依存)
				order.resize(rt.aliveCount);
				for (uint32_t p = 0; p < rt.aliveCount; ++p) order[p] = p;
				if (!additive && e.renderer.sortMode == SortMode::ByDistance) {
					std::sort(order.begin(), order.end(),
						[&](uint32_t a, uint32_t b)
						{
							return distSq(wpos[a], camPos) > distSq(wpos[b], camPos);
						});
				}

				// フリップブック (仕様 §7.9)
				const TextureSheetAnimationModule& tsa = e.textureSheetAnimation;
				const int32_t tilesX      = tsa.tilesX > 0 ? tsa.tilesX : 1;
				const int32_t tilesY      = tsa.tilesY > 0 ? tsa.tilesY : 1;
				const int32_t totalFrames = tilesX * tilesY;
				const int32_t cycles      = tsa.cycles > 0 ? tsa.cycles : 1;
				const bool    flipbook    = tsa.enabled && totalFrames > 1;

				const bool stretched = (e.renderer.type == RendererType::StretchedBillboard);

				verts.clear();
				verts.reserve(rt.aliveCount * 4u);
				for (uint32_t oi = 0; oi < rt.aliveCount; ++oi) {
					const uint32_t p  = order[oi];
					const Vector3& wp = wpos[p];
					const float    hx = rt.size[p].x * 0.5f;   // 横半径 (3D Start Size の x)
					const float    hy = rt.size[p].y * 0.5f;   // 縦半径 (同 y)

					// --- UV 小矩形 (左上原点・行優先。v は上が vMin) ---
					float uMin = 0.0f, uMax = 1.0f, vMin = 0.0f, vMax = 1.0f;
					if (flipbook) {
						// (flipbook 矩形の算出後、下でマテリアル Tiling/Offset を重ねて適用する)
						const float u01 = rt.lifetime[p] > 0.0f ? (rt.age[p] / rt.lifetime[p]) : 0.0f;
						const float sf  = tsa.startFrame.Evaluate(lut, u01, RandomUnit(rt.seed[p], RandomItem::StartFrame));
						const float fo  = tsa.frameOverTime.Evaluate(lut, u01, RandomUnit(rt.seed[p], RandomItem::Frame));
						int32_t frame   = static_cast<int32_t>(std::floor(sf + fo * static_cast<float>(totalFrames * cycles)));
						frame %= totalFrames;
						if (frame < 0) frame += totalFrames;
						const int32_t col = frame % tilesX;
						const int32_t row = frame / tilesX;
						uMin = static_cast<float>(col)        / static_cast<float>(tilesX);
						uMax = static_cast<float>(col + 1)    / static_cast<float>(tilesX);
						vMin = static_cast<float>(row)        / static_cast<float>(tilesY);
						vMax = static_cast<float>(row + 1)    / static_cast<float>(tilesY);
					}

					// マテリアル Tiling/Offset (uv' = off + uv * scale)。細い帯/1装飾の切り出しを再現。
					{
						const aq::math::Vector2& usc = e.renderer.uvScale;
						const aq::math::Vector2& uof = e.renderer.uvOffset;
						uMin = uof.x + uMin * usc.x;  uMax = uof.x + uMax * usc.x;
						vMin = uof.y + vMin * usc.y;  vMax = uof.y + vMax * usc.y;
					}

					// --- クアッドの半径ベクトル ---
					Vector3 r, u;
					if (stretched) {
						// 速度方向に伸ばす。横軸は速度とカメラ前方の外積。
						Vector3     dir   = rt.velocity[p];
						const float speed = dir.Length();
						if (speed > 1.0e-4f) dir.Normalize();
						else                 dir = camUp;

						Vector3 across;
						across.Cross(dir, camForward);
						if (across.Length() > 1.0e-4f) across.Normalize();
						else                           across = camRight;

						const float halfLen = hy * e.renderer.lengthScale
						                    + speed * e.renderer.speedScale * 0.5f;
						r = across * hx;
						u = dir * halfLen;
					} else {
						const float rad = rt.rotation[p].z * DEG2RAD;   // ビルボードは z ロールのみ
						const float cs  = std::cos(rad);
						const float sn  = std::sin(rad);
						r = (camRight * cs + camUp * sn) * hx;   // 回転後の右半径
						u = (camUp * cs - camRight * sn) * hy;   // 回転後の上半径
					}

					// 頂点 0=左下 1=右下 2=左上 3=右上 (EnsureBuffers のインデックス順に一致)
					aq::rendering::ParticleVertex v;
					v.color = rt.color[p];
					v.position = wp - r - u; v.uv = aq::math::Vector2(uMin, vMax); verts.push_back(v);
					v.position = wp + r - u; v.uv = aq::math::Vector2(uMax, vMax); verts.push_back(v);
					v.position = wp - r + u; v.uv = aq::math::Vector2(uMin, vMin); verts.push_back(v);
					v.position = wp + r + u; v.uv = aq::math::Vector2(uMax, vMin); verts.push_back(v);
				}

				aq::rendering::ParticleRenderItem item;
				item.vertexBuffer = rs.vb;
				item.indexBuffer  = rs.ib;
				// VB への書き込みはレンダースレッド (ParticleDrawCommand) に委ねる
				item.vertices = std::make_shared<std::vector<aq::rendering::ParticleVertex>>(std::move(verts));
				item.vs = std::shared_ptr<graphics::IShader>(particleVs_, particleVs_->GetShader());
				item.ps = textured
					? std::shared_ptr<graphics::IShader>(particlePsTextured_, particlePsTextured_->GetShader())
					: std::shared_ptr<graphics::IShader>(particlePs_, particlePs_->GetShader());
				if (textured) {
					item.texture      = std::shared_ptr<graphics::IShaderResourceView>(texRes, srv);
					item.samplerState = sampler_;
				}
				item.indexCount = rt.aliveCount * 6u;
				item.additive   = additive;
				out.push_back(std::move(item));
			}
		}


		void ParticleSystem::Update()
		{
			ParticleEmitterRenderState::ReleaseRetired();
			const float deltaTime = aq::Engine::GetDeltaTime();
			aq::ecs::ForeachActive<ParticleEmitterComponent, HierarchicalTransformComponent>(
				[deltaTime](const aq::ecs::Entity&,
				            ParticleEmitterComponent*        emitter,
				            HierarchicalTransformComponent*  htc)
				{
					emitter->Simulate(deltaTime, htc->transform.position, htc->transform.rotation);
				});
		}


#ifdef AQ_DEBUG_IMGUI
		void ParticleSystem::RenderContent()
		{
			int      entityCount = 0, readyCount = 0, shaderCount = 0;
			uint32_t aliveTotal  = 0;
			aq::ecs::Foreach<ParticleEmitterComponent>(
				[&](const aq::ecs::Entity&, ParticleEmitterComponent* e)
				{
					++entityCount;
					if (e->IsReady())      ++readyCount;
					if (e->ShadersReady()) ++shaderCount;
					aliveTotal += e->GetAliveCount();
				});

			ImGui::Text("Emitter entities : %d", entityCount);
			ImGui::Text("Asset ready      : %d / %d", readyCount, entityCount);
			ImGui::Text("Shader ready     : %d / %d", shaderCount, entityCount);
			ImGui::Text("Alive particles  : %u", aliveTotal);

			if (ImGui::Button("Restart all"))
			{
				aq::ecs::Foreach<ParticleEmitterComponent>(
					[](const aq::ecs::Entity&, ParticleEmitterComponent* e) { e->Restart(); });
			}

			ImGui::Separator();
			aq::ecs::Foreach<ParticleEmitterComponent>(
				[](const aq::ecs::Entity&, ParticleEmitterComponent* e)
				{
					ImGui::Text("%-32s ready=%d shader=%d alive=%u",
						e->GetAssetPath().empty() ? "(no asset)" : e->GetAssetPath().c_str(),
						e->IsReady() ? 1 : 0, e->ShadersReady() ? 1 : 0, e->GetAliveCount());
				});
		}
#endif
	}
}
