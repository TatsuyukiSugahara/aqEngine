#include "aq.h"
#include "SpringBoneComponentSystem.h"
#include "Component/AnimationComponentSystem.h"
#include "Util/SimpleJson.h"
#include <algorithm>
#include <cmath>
#include <limits>


namespace aq
{
	namespace ecs
	{
		namespace
		{
			/** 押し出し → 長さを戻す、をくり返す回数の上限 */
			static constexpr uint32_t MAX_COLLISION_ITERATION_COUNT = 3;

			/** これより短い長さ・距離は向きが決まらないとみなす [m] */
			static constexpr float MIN_LENGTH = 1.0e-6f;

			/** 刻みの下限 [秒] (コードから入れた設定が 0 以下でも回り続けないように) */
			static constexpr float MIN_SUB_STEP = 1.0e-4f;


			/** 点を行列で移す (行ベクトル。アフィン変換の前提で w で割らない) */
			aq::math::Vector3 TransformPoint(const aq::math::Vector3& p, const aq::math::Matrix4x4& m)
			{
				return aq::math::Vector3(
					p.x * m._11 + p.y * m._21 + p.z * m._31 + m._41,
					p.x * m._12 + p.y * m._22 + p.z * m._32 + m._42,
					p.x * m._13 + p.y * m._23 + p.z * m._33 + m._43);
			}


			/** 行列の位置の成分 */
			aq::math::Vector3 GetTranslation(const aq::math::Matrix4x4& m)
			{
				return aq::math::Vector3(m._41, m._42, m._43);
			}


			/** 骨のローカルの行列 (AnimationClip::ComposeGlobal と同じ式。キーの無い骨は単位行列) */
			aq::math::Matrix4x4 MakeBoneLocalMatrix(const aq::graphics::BoneLocalPose& bonePose)
			{
				if (!bonePose.hasKey) return aq::math::Matrix4x4::Identity;

				aq::math::Matrix4x4 scaleMat, rotMat, transMat, local;
				scaleMat.MakeScaling(bonePose.scale);
				rotMat.MakeRotationFromQuaternion(bonePose.rotation);
				transMat.MakeTranslation(bonePose.translation);
				local.Mull(scaleMat, rotMat);
				local.Mull(local, transMat);
				return local;
			}


			/** モデル → ワールド (SkeletalMesh::Update と同じ式: localMatrix × 大きさ × 回転 × 位置) */
			aq::math::Matrix4x4 MakeModelToWorld(const aq::math::Matrix4x4& localMatrix, const Transform& transform)
			{
				aq::math::Matrix4x4 scaleMatrix, rotationMatrix, translationMatrix,
				                    localScaleMatrix, localRotationMatrix, worldMatrix;
				scaleMatrix.MakeScaling(transform.scale);
				rotationMatrix.MakeRotationFromQuaternion(transform.rotation);
				translationMatrix.MakeTranslation(transform.position);
				localScaleMatrix.Mull(localMatrix, scaleMatrix);
				localRotationMatrix.Mull(localScaleMatrix, rotationMatrix);
				worldMatrix.Mull(localRotationMatrix, translationMatrix);
				return worldMatrix;
			}


			/** 頭 → 点の向きを length にそろえた点 (向きが決まらなければ fallback) */
			aq::math::Vector3 RestoreLength(const aq::math::Vector3& head, const aq::math::Vector3& point,
			                                const float length, const aq::math::Vector3& fallback)
			{
				aq::math::Vector3 dir = point - head;
				const float dirLength = dir.Length();
				if (dirLength < MIN_LENGTH) return fallback;
				return head + dir * (length / dirLength);
			}


			/** 単位ベクトル from を to へ向ける最短の回転 (どちらも正規化済み) */
			aq::math::Quaternion MakeFromToRotation(const aq::math::Vector3& from, const aq::math::Vector3& to)
			{
				const float d = from.Dot(to);
				if (d >= 1.0f - 1.0e-7f) return aq::math::Quaternion::Identity;

				if (d <= -1.0f + 1.0e-6f) {
					// 真反対: from に垂直な軸で半回転
					aq::math::Vector3 axis;
					axis.Cross(from, aq::math::Vector3(1.0f, 0.0f, 0.0f));
					if (!axis.TryNormalize()) {
						axis.Cross(from, aq::math::Vector3(0.0f, 1.0f, 0.0f));
						axis.Normalize();
					}
					return aq::math::Quaternion(axis.x, axis.y, axis.z, 0.0f);
				}

				// (from × to, 1 + from・to) を正規化すると、軸 from × to・角度 acos(d) の回転になる
				aq::math::Vector3 axis;
				axis.Cross(from, to);
				aq::math::Quaternion q(axis.x, axis.y, axis.z, 1.0f + d);
				const float len = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
				return aq::math::Quaternion(q.x / len, q.y / len, q.z / len, q.w / len);
			}


			/** 点から線分 [a, b] への一番近い点 */
			aq::math::Vector3 ClosestPointOnSegment(const aq::math::Vector3& p, const aq::math::Vector3& a,
			                                        const aq::math::Vector3& b)
			{
				const aq::math::Vector3 ab = b - a;
				const float lengthSq = ab.LengthSq();
				if (lengthSq < MIN_LENGTH * MIN_LENGTH) return a;
				const float t = std::clamp((p - a).Dot(ab) / lengthSq, 0.0f, 1.0f);
				return a + ab * t;
			}


			/** 名前の骨の番号 (無ければ -1) */
			int32_t FindBone(const std::vector<aq::res::BoneData>& bones, const std::string& name)
			{
				const int32_t boneCount = static_cast<int32_t>(bones.size());
				for (int32_t boneNo = 0; boneNo < boneCount; ++boneNo) {
					if (bones[boneNo].name == name) return boneNo;
				}
				return -1;
			}


			/** バインドポーズでの骨の頭 (モデルの空間) */
			aq::math::Vector3 GetBindHead(const aq::res::BoneData& bone)
			{
				aq::math::Matrix4x4 bindGlobal;
				bindGlobal.Inverse(bone.inverseBindPose);
				return GetTranslation(bindGlobal);
			}


			// ─── JSON の読み取り ───────────────────────────────


			/** オブジェクトのキーが allowed の中だけか */
			bool CheckKeys(const aq::util::JsonValue& obj, const std::vector<const char*>& allowed,
			               const std::string& path, std::string& error)
			{
				for (const auto& entry : obj.GetObject()) {
					const bool known = std::any_of(allowed.begin(), allowed.end(),
						[&entry](const char* key)
						{
							return entry.first == key;
						});
					if (!known) {
						error = path + ": 知らないキー \"" + entry.first + "\"";
						return false;
					}
				}
				return true;
			}


			/** 数を読む (required で無ければエラー。省略できるなら out はそのまま) */
			bool ReadNumber(const aq::util::JsonValue& obj, const char* key, const bool required,
			                float& out, const std::string& path, std::string& error)
			{
				if (!obj.Contains(key)) {
					if (!required) return true;
					error = path + "." + key + ": 必須のキーがありません";
					return false;
				}
				const aq::util::JsonValue& value = obj[key];
				if (!value.IsNumber()) {
					error = path + "." + key + ": 数ではありません";
					return false;
				}
				out = value.AsFloat();
				return true;
			}


			/** 3 要素の数の配列を読む */
			bool ReadVector3(const aq::util::JsonValue& obj, const char* key, const bool required,
			                 aq::math::Vector3& out, bool* outFound, const std::string& path, std::string& error)
			{
				if (outFound) *outFound = false;
				if (!obj.Contains(key)) {
					if (!required) return true;
					error = path + "." + key + ": 必須のキーがありません";
					return false;
				}
				const aq::util::JsonValue& value = obj[key];
				if (!value.IsArray() || value.Size() != 3
				    || !value[0].IsNumber() || !value[1].IsNumber() || !value[2].IsNumber()) {
					error = path + "." + key + ": 数 3 つの配列ではありません";
					return false;
				}
				out.Set(value[0].AsFloat(), value[1].AsFloat(), value[2].AsFloat());
				if (outFound) *outFound = true;
				return true;
			}


			/** 文字列を読む (必須) */
			bool ReadString(const aq::util::JsonValue& obj, const char* key, std::string& out,
			                const std::string& path, std::string& error)
			{
				if (!obj.Contains(key)) {
					error = path + "." + key + ": 必須のキーがありません";
					return false;
				}
				const aq::util::JsonValue& value = obj[key];
				if (!value.IsString()) {
					error = path + "." + key + ": 文字列ではありません";
					return false;
				}
				out = value.AsString();
				return true;
			}


			/** 範囲 [minValue, maxValue] に入っているか */
			bool CheckRange(const float value, const float minValue, const float maxValue,
			                const std::string& name, std::string& error)
			{
				if (std::isfinite(value) && value >= minValue && value <= maxValue) return true;
				char buf[160];
				snprintf(buf, sizeof(buf), ": 範囲外 (%g。%g 〜 %g)", value, minValue, maxValue);
				error = name + buf;
				return false;
			}


			/** 鎖 1 本を読む */
			bool ParseChain(const aq::util::JsonValue& json, SpringBoneSettings::ChainSettings& out,
			                const std::string& path, std::string& error)
			{
				if (!json.IsObject()) {
					error = path + ": オブジェクトではありません";
					return false;
				}
				static const std::vector<const char*> KEYS = {
					"root", "stiffness", "drag", "gravityPower", "gravityDir", "hitRadius", "tipLength", "moveInfluence"
				};
				if (!CheckKeys(json, KEYS, path, error)) return false;

				const float maxFloat = std::numeric_limits<float>::max();
				SpringBoneSettings::ChainSettings chain;
				if (!ReadString(json, "root", chain.root, path, error)) return false;
				if (!ReadNumber(json, "stiffness", true, chain.stiffness, path, error)) return false;
				if (!ReadNumber(json, "drag", true, chain.drag, path, error)) return false;
				if (!ReadNumber(json, "gravityPower", true, chain.gravityPower, path, error)) return false;
				if (!ReadVector3(json, "gravityDir", false, chain.gravityDir, nullptr, path, error)) return false;
				if (!ReadNumber(json, "hitRadius", true, chain.hitRadius, path, error)) return false;
				chain.hasTipLength = json.Contains("tipLength");
				if (!ReadNumber(json, "tipLength", false, chain.tipLength, path, error)) return false;
				if (!ReadNumber(json, "moveInfluence", false, chain.moveInfluence, path, error)) return false;

				if (!CheckRange(chain.stiffness, 0.0f, maxFloat, path + ".stiffness", error)) return false;
				if (!CheckRange(chain.drag, 0.0f, 1.0f, path + ".drag", error)) return false;
				if (!CheckRange(chain.moveInfluence, 0.0f, 1.0f, path + ".moveInfluence", error)) return false;
				if (!CheckRange(chain.gravityPower, 0.0f, maxFloat, path + ".gravityPower", error)) return false;
				if (!CheckRange(chain.hitRadius, 0.0f, maxFloat, path + ".hitRadius", error)) return false;
				if (chain.hasTipLength && !CheckRange(chain.tipLength, 0.0f, maxFloat, path + ".tipLength", error)) return false;

				out = std::move(chain);
				return true;
			}


			/** 当たり 1 つを読む */
			bool ParseCollider(const aq::util::JsonValue& json, SpringBoneSettings::ColliderSettings& out,
			                   const std::string& path, std::string& error)
			{
				if (!json.IsObject()) {
					error = path + ": オブジェクトではありません";
					return false;
				}
				static const std::vector<const char*> KEYS = { "bone", "offset", "tail", "radius" };
				if (!CheckKeys(json, KEYS, path, error)) return false;

				SpringBoneSettings::ColliderSettings collider;
				if (!ReadString(json, "bone", collider.bone, path, error)) return false;
				if (!ReadVector3(json, "offset", true, collider.offset, nullptr, path, error)) return false;
				if (!ReadVector3(json, "tail", false, collider.tail, &collider.hasTail, path, error)) return false;
				if (!ReadNumber(json, "radius", true, collider.radius, path, error)) return false;

				if (!CheckRange(collider.radius, 0.0f, std::numeric_limits<float>::max(), path + ".radius", error)) return false;

				out = std::move(collider);
				return true;
			}
		}


		bool ParseSpringBoneSettings(const aq::util::JsonValue& json, SpringBoneSettings& out, std::string& error)
		{
			const std::string path = "spring";
			if (!json.IsObject()) {
				error = path + ": オブジェクトではありません";
				return false;
			}
			static const std::vector<const char*> KEYS = {
				"subStep", "maxDeltaTime", "resetDistance", "chains", "colliders"
			};
			if (!CheckKeys(json, KEYS, path, error)) return false;

			const float maxFloat = std::numeric_limits<float>::max();
			SpringBoneSettings settings;
			if (!ReadNumber(json, "subStep", false, settings.subStep, path, error)) return false;
			if (!ReadNumber(json, "maxDeltaTime", false, settings.maxDeltaTime, path, error)) return false;
			if (!ReadNumber(json, "resetDistance", false, settings.resetDistance, path, error)) return false;

			// subStep > 0・maxDeltaTime >= subStep
			if (!std::isfinite(settings.subStep) || settings.subStep <= 0.0f) {
				char buf[96];
				snprintf(buf, sizeof(buf), ".subStep: 範囲外 (%g。0 より大きい)", settings.subStep);
				error = path + buf;
				return false;
			}
			if (!CheckRange(settings.maxDeltaTime, settings.subStep, maxFloat, path + ".maxDeltaTime", error)) return false;
			if (!CheckRange(settings.resetDistance, 0.0f, maxFloat, path + ".resetDistance", error)) return false;

			// 鎖
			if (!json.Contains("chains")) {
				error = path + ".chains: 必須のキーがありません";
				return false;
			}
			const aq::util::JsonValue& chains = json["chains"];
			if (!chains.IsArray()) {
				error = path + ".chains: 配列ではありません";
				return false;
			}
			const uint32_t chainCount = static_cast<uint32_t>(chains.Size());
			settings.chains.resize(chainCount);
			for (uint32_t chainNo = 0; chainNo < chainCount; ++chainNo) {
				const std::string chainPath = path + ".chains[" + std::to_string(chainNo) + "]";
				if (!ParseChain(chains[chainNo], settings.chains[chainNo], chainPath, error)) return false;
			}

			// 当たり
			if (!json.Contains("colliders")) {
				error = path + ".colliders: 必須のキーがありません";
				return false;
			}
			const aq::util::JsonValue& colliders = json["colliders"];
			if (!colliders.IsArray()) {
				error = path + ".colliders: 配列ではありません";
				return false;
			}
			const uint32_t colliderCount = static_cast<uint32_t>(colliders.Size());
			settings.colliders.resize(colliderCount);
			for (uint32_t colliderNo = 0; colliderNo < colliderCount; ++colliderNo) {
				const std::string colliderPath = path + ".colliders[" + std::to_string(colliderNo) + "]";
				if (!ParseCollider(colliders[colliderNo], settings.colliders[colliderNo], colliderPath, error)) return false;
			}

			out = std::move(settings);
			return true;
		}


		/************************************/




		/**
		 * 揺れもの
		 */
		SpringBoneComponent::SpringBoneComponent()
			: settingsDirty_(true)
			, resetRequested_(false)
			, resolvedBones_(nullptr)
			, resolvedBoneCount_(0)
			, accumulatedTime_(0.0f)
			, prevRootPosition_(0.0f, 0.0f, 0.0f)
			, prevModelTranslation_(0.0f, 0.0f, 0.0f)
			, prevStepModelToWorld_(aq::math::Matrix4x4::Identity)
			, worldScale_(1.0f)
			, lastStepCount_(0)
			, hasState_(false)
			, lastFrameReset_(false)
		{
		}


		void SpringBoneComponent::SetSettings(const SpringBoneSettings& settings)
		{
			settings_      = settings;
			settingsDirty_ = true;
		}


		void SpringBoneComponent::Update(const float deltaTime, const HierarchicalTransformComponent& transform,
		                                 SkeletalMeshComponent* skelMeshComp, const AnimationComponent& animation)
		{
			if (!skelMeshComp || !skelMeshComp->IsCompleted()) return;

			aq::graphics::SkeletalMesh* mesh = skelMeshComp->GetSkeletalMesh();
			const std::vector<aq::res::BoneData>* bones = mesh->GetBones();
			if (!bones || bones->empty()) return;

			// アニメが混ぜ終えた表示の姿勢 (骨が合わない・まだ無いなら何もしない)
			const aq::graphics::LocalPose* animPose = animation.GetLastPose(*bones);
			if (!animPose) return;

			// やり直し: 姿勢が取れた最初のフレーム・骨の配列や数が変わった・設定を入れ直した・Reset()
			bool needReset = resetRequested_ || !hasState_;
			resetRequested_ = false;
			if (settingsDirty_ || resolvedBones_ != bones || resolvedBoneCount_ != static_cast<uint32_t>(bones->size())) {
				Resolve(*bones);
				needReset = true;
			}
			if (joints_.empty()) return;

			// モデル → ワールド (SkeletalMesh の worldMatrix_ はこの時点で前のフレームの値なので、ここで作る)
			const aq::math::Matrix4x4 modelToWorld     = MakeModelToWorld(mesh->GetLocalMatrix(), transform.transform);
			const aq::math::Vector3   modelTranslation = GetTranslation(modelToWorld);
			const aq::math::Vector3   rootPosition     = transform.transform.position;
			// 一様な正の大きさだけを扱う (1 行目の長さを大きさとする)
			worldScale_ = aq::math::Vector3(modelToWorld._11, modelToWorld._12, modelToWorld._13).Length();

			// 根が 1 フレームで resetDistance より動いたらやり直す (ワープ)
			if (hasState_ && (rootPosition - prevRootPosition_).Length() > settings_.resetDistance) {
				needReset = true;
			}

			lastStepCount_  = 0;
			lastFrameReset_ = needReset;
			if (needReset) {
				// 先端を目標の先端に置き、前 = 今。ためた時間は 0。このフレームは積分しない
				Solve(*animPose, *bones, modelToWorld, SolveMode::Reset, 0.0f);
				accumulatedTime_      = 0.0f;
				prevStepModelToWorld_ = modelToWorld;
			} else {
				// 揺れの時間 = dt × playSpeed を maxDeltaTime で切ってため、subStep ずつ回す (余りは次へ)
				const float subStep      = std::max(settings_.subStep, MIN_SUB_STEP);
				const float maxDeltaTime = std::max(settings_.maxDeltaTime, subStep);
				const float springTime   = std::clamp(deltaTime * animation.GetPlaySpeed(), 0.0f, maxDeltaTime);
				accumulatedTime_ += springTime;
				uint32_t stepCount = 0;
				while (accumulatedTime_ >= subStep) {
					accumulatedTime_ -= subStep;
					++stepCount;
				}

				if (stepCount == 0) {
					// 積分しないフレームも、覚えた先端へ向ける回転を当て直す (アニメが毎フレーム行列を入れ直すため)
					Solve(*animPose, *bones, modelToWorld, SolveMode::Apply, 0.0f);
				} else {
					// 刻みの中は、モデル → ワールドの位置の成分を前のフレームから今のフレームへ線形に補間する
					// (最後の刻みは今のフレームの位置。その結果がそのまま表示になる)
					for (uint32_t stepNo = 0; stepNo < stepCount; ++stepNo) {
						const float t = static_cast<float>(stepNo + 1) / static_cast<float>(stepCount);
						aq::math::Matrix4x4 stepModelToWorld = modelToWorld;
						const aq::math::Vector3 translation =
							prevModelTranslation_ + (modelTranslation - prevModelTranslation_) * t;
						stepModelToWorld._41 = translation.x;
						stepModelToWorld._42 = translation.y;
						stepModelToWorld._43 = translation.z;
						CarryTips(stepModelToWorld);
						Solve(*animPose, *bones, stepModelToWorld, SolveMode::Integrate, subStep);
					}
				}
				lastStepCount_ = stepCount;
			}

			prevRootPosition_     = rootPosition;
			prevModelTranslation_ = modelTranslation;
			hasState_             = true;

			// 揺れのあとの姿勢でスキニング行列を作り直して差し替える (AnimationComponent へは書き戻さない)
			auto boneMatrices = std::make_shared<std::vector<aq::math::Matrix4x4>>();
			aq::graphics::AnimationClip::ComposeSkinning(workPose_, *bones, *boneMatrices);
			mesh->SetBoneMatrices(boneMatrices);
		}


		bool SpringBoneComponent::GetJointDebugInfo(const uint32_t index, JointDebugInfo& out) const
		{
			if (index >= static_cast<uint32_t>(joints_.size())) return false;

			const Joint& joint = joints_[index];
			out.boneIndex  = joint.boneIndex;
			out.chainIndex = joint.chainIndex;
			out.head       = joint.lastHead;
			out.targetTip  = joint.lastTarget;
			out.currentTip = joint.currentTip;
			out.displayTip = joint.lastDisplay;
			out.hitRadius  = joint.hitRadius * worldScale_;
			return true;
		}


		bool SpringBoneComponent::GetColliderDebugInfo(const uint32_t index, ColliderDebugInfo& out) const
		{
			if (index >= static_cast<uint32_t>(colliders_.size())) return false;

			const Collider& collider = colliders_[index];
			out.boneIndex = collider.boneIndex;
			out.center    = collider.worldCenter;
			out.tail      = collider.isCapsule ? collider.worldTail : collider.worldCenter;
			out.radius    = collider.radius * worldScale_;
			out.isCapsule = collider.isCapsule;
			return true;
		}


		void SpringBoneComponent::Resolve(const std::vector<aq::res::BoneData>& bones)
		{
			joints_.clear();
			colliders_.clear();
			resolvedBones_     = &bones;
			resolvedBoneCount_ = static_cast<uint32_t>(bones.size());
			settingsDirty_     = false;

			// 骨ごとの子の数と子 (子が 1 本の間たどるのに使う)
			const int32_t boneCount = static_cast<int32_t>(bones.size());
			std::vector<uint32_t> childCounts(bones.size(), 0);
			std::vector<int32_t>  lastChildren(bones.size(), -1);
			for (int32_t boneNo = 0; boneNo < boneCount; ++boneNo) {
				const int32_t parent = bones[boneNo].parentIndex;
				if (parent < 0 || parent >= boneCount) continue;
				++childCounts[parent];
				lastChildren[parent] = boneNo;
			}

			// 鎖
			std::vector<uint8_t> used(bones.size(), 0);
			const uint32_t chainCount = static_cast<uint32_t>(settings_.chains.size());
			for (uint32_t chainNo = 0; chainNo < chainCount; ++chainNo) {
				const SpringBoneSettings::ChainSettings& chain = settings_.chains[chainNo];
				const int32_t root = FindBone(bones, chain.root);
				if (root < 0) {
					aq::StartupMarkf("[aq] spring: bone not found %s", chain.root.c_str());
					continue;
				}

				// 根から子が 1 本の間たどる (子が無いか 2 本以上なら、そこが鎖の端)
				std::vector<int32_t> chainBones = { root };
				int32_t current = root;
				while (childCounts[current] == 1) {
					current = lastChildren[current];
					chainBones.push_back(current);
				}
				if (chainBones.size() < 2) {
					aq::StartupMarkf("[aq] spring: chain needs 2 or more bones %s", chain.root.c_str());
					continue;
				}
				const bool overlapped = std::any_of(chainBones.begin(), chainBones.end(),
					[&used](const int32_t boneNo)
					{
						return used[boneNo] != 0;
					});
				if (overlapped) {
					aq::StartupMarkf("[aq] spring: chain overlaps another chain %s", chain.root.c_str());
					continue;
				}

				aq::math::Vector3 gravityDir = chain.gravityDir;
				if (!gravityDir.TryNormalize()) gravityDir.Set(0.0f, 0.0f, 0.0f);

				const uint32_t chainBoneCount = static_cast<uint32_t>(chainBones.size());
				for (uint32_t k = 0; k < chainBoneCount; ++k) {
					const int32_t           boneNo   = chainBones[k];
					const aq::res::BoneData& bone    = bones[boneNo];
					const aq::math::Vector3 bindHead = GetBindHead(bone);

					// 先端 (バインドポーズ・モデルの空間)
					aq::math::Vector3 tipModel;
					if (k + 1 < chainBoneCount) {
						// 子のある骨は子の頭
						tipModel = GetBindHead(bones[chainBones[k + 1]]);
					} else {
						// 端の骨は、鎖の中の 1 つ前の骨の頭 → 自分の頭の向きに tipLength (省略時は 1 つ前の骨の長さ)
						const aq::math::Vector3 prevHead = GetBindHead(bones[chainBones[k - 1]]);
						aq::math::Vector3 dir = bindHead - prevHead;
						const float prevLength = dir.Length();
						const float tipLength  = chain.hasTipLength ? chain.tipLength : prevLength;
						if (prevLength >= MIN_LENGTH) dir = dir / prevLength;
						tipModel = bindHead + dir * tipLength;
					}

					Joint joint;
					joint.boneIndex    = boneNo;
					joint.chainIndex   = chainNo;
					joint.tipLocal     = TransformPoint(tipModel, bone.inverseBindPose);
					joint.gravityDir   = gravityDir;
					joint.stiffness    = chain.stiffness;
					joint.drag         = chain.drag;
					joint.gravityPower = chain.gravityPower;
					joint.hitRadius    = chain.hitRadius;
					joint.moveInfluence = std::clamp(chain.moveInfluence, 0.0f, 1.0f);
					joint.currentTip   = aq::math::Vector3(0.0f, 0.0f, 0.0f);
					joint.prevTip      = joint.currentTip;
					joint.lastHead     = joint.currentTip;
					joint.lastTarget   = joint.currentTip;
					joint.lastDisplay  = joint.currentTip;
					joints_.push_back(joint);
					used[boneNo] = 1;
				}
			}

			// 親が先 (骨の配列は親が子より前に並んでいる)。鎖をまたいでも親の揺れが子に届くように
			std::stable_sort(joints_.begin(), joints_.end(),
				[](const Joint& a, const Joint& b)
				{
					return a.boneIndex < b.boneIndex;
				});

			// 当たり
			for (const SpringBoneSettings::ColliderSettings& settings : settings_.colliders) {
				const int32_t boneNo = FindBone(bones, settings.bone);
				if (boneNo < 0) {
					aq::StartupMarkf("[aq] spring: bone not found %s", settings.bone.c_str());
					continue;
				}
				Collider collider;
				collider.boneIndex   = boneNo;
				collider.offset      = settings.offset;
				collider.tail        = settings.hasTail ? settings.tail : settings.offset;
				collider.radius      = settings.radius;
				collider.isCapsule   = settings.hasTail;
				collider.worldCenter = aq::math::Vector3(0.0f, 0.0f, 0.0f);
				collider.worldTail   = collider.worldCenter;
				colliders_.push_back(collider);
			}
		}


		void SpringBoneComponent::Solve(const aq::graphics::LocalPose& animPose, const std::vector<aq::res::BoneData>& bones,
		                                const aq::math::Matrix4x4& modelToWorld, const SolveMode mode, const float stepTime)
		{
			// アニメの姿勢から毎回作り直す (揺れの回転は積み重ねない)
			workPose_ = animPose;
			aq::graphics::AnimationClip::ComposeGlobal(workPose_, bones, globals_);
			const int32_t boneCount = static_cast<int32_t>(globals_.size());

			// 当たりのワールドの位置 (アニメの姿勢の骨で求める)
			for (Collider& collider : colliders_) {
				if (collider.boneIndex >= boneCount) continue;
				aq::math::Matrix4x4 boneWorld;
				boneWorld.Mull(globals_[collider.boneIndex], modelToWorld);
				collider.worldCenter = TransformPoint(collider.offset, boneWorld);
				collider.worldTail   = TransformPoint(collider.tail, boneWorld);
			}

			for (Joint& joint : joints_) {
				const int32_t boneNo = joint.boneIndex;
				if (boneNo >= boneCount) continue;
				const int32_t parent = bones[boneNo].parentIndex;

				// 親が揺れたあとの行列で、この骨の G を作り直す
				const aq::math::Matrix4x4 parentGlobal =
					(parent >= 0 && parent < boneCount) ? globals_[parent] : aq::math::Matrix4x4::Identity;
				globals_[boneNo].Mull(MakeBoneLocalMatrix(workPose_[boneNo]), parentGlobal);

				aq::math::Matrix4x4 parentWorld, boneWorld;
				parentWorld.Mull(parentGlobal, modelToWorld);
				boneWorld.Mull(globals_[boneNo], modelToWorld);

				const aq::math::Vector3 head   = GetTranslation(boneWorld);
				const aq::math::Vector3 target = TransformPoint(joint.tipLocal, boneWorld);
				const float             length = (target - head).Length();
				joint.lastHead   = head;
				joint.lastTarget = target;

				// やり直し・向きの決まらない骨: 先端を目標の先端に置く (回転は変えない)
				if (mode == SolveMode::Reset || length < MIN_LENGTH) {
					joint.currentTip  = target;
					joint.prevTip     = target;
					joint.lastDisplay = target;
					continue;
				}

				if (mode == SolveMode::Integrate) {
					// Verlet: 次 = 今 + (今 − 前) × (1 − drag) + 目標の向き × stiffness × dt + 重力 × gravityPower × dt
					const aq::math::Vector3 targetDir = (target - head) / length;
					aq::math::Vector3 next = joint.currentTip
						+ (joint.currentTip - joint.prevTip) * (1.0f - joint.drag)
						+ targetDir * (joint.stiffness * stepTime)
						+ joint.gravityDir * (joint.gravityPower * stepTime);

					// 長さを戻す → 当たりから押し出す → 長さを戻す、を最大 3 回
					next = RestoreLength(head, next, length, target);
					for (uint32_t iteration = 0; iteration < MAX_COLLISION_ITERATION_COUNT; ++iteration) {
						if (!PushOutFromColliders(joint, next)) break;
						next = RestoreLength(head, next, length, target);
					}

					joint.prevTip    = joint.currentTip;
					joint.currentTip = next;
				}

				// 頭 → 目標の先端の向きから、頭 → 覚えた先端の向きへ回す
				RotateBoneToward(boneNo, parentWorld, head, target, joint.currentTip);
				globals_[boneNo].Mull(MakeBoneLocalMatrix(workPose_[boneNo]), parentGlobal);

				aq::math::Matrix4x4 rotatedWorld;
				rotatedWorld.Mull(globals_[boneNo], modelToWorld);
				joint.lastDisplay = TransformPoint(joint.tipLocal, rotatedWorld);
			}
		}


		void SpringBoneComponent::CarryTips(const aq::math::Matrix4x4& stepModelToWorld)
		{
			// キャラの前の刻みから今の刻みへの変化 D = 前の M の逆行列 × 今の M (行ベクトル)
			aq::math::Matrix4x4 prevInverse, delta;
			prevInverse.Inverse(prevStepModelToWorld_);
			delta.Mull(prevInverse, stepModelToWorld);
			prevStepModelToWorld_ = stepModelToWorld;

			// F(p) = p × D + (p − p × D) × moveInfluence を、今の先端と前の先端にそれぞれ当てる (速度も運ばれる)
			for (Joint& joint : joints_) {
				if (joint.moveInfluence >= 1.0f) continue;
				const aq::math::Vector3 carriedCurrent = TransformPoint(joint.currentTip, delta);
				const aq::math::Vector3 carriedPrev    = TransformPoint(joint.prevTip, delta);
				joint.currentTip = carriedCurrent + (joint.currentTip - carriedCurrent) * joint.moveInfluence;
				joint.prevTip    = carriedPrev + (joint.prevTip - carriedPrev) * joint.moveInfluence;
			}
		}


		bool SpringBoneComponent::PushOutFromColliders(const Joint& joint, aq::math::Vector3& tip) const
		{
			bool pushed = false;
			for (const Collider& collider : colliders_) {
				const float radius = (collider.radius + joint.hitRadius) * worldScale_;
				const aq::math::Vector3 closest = collider.isCapsule
					? ClosestPointOnSegment(tip, collider.worldCenter, collider.worldTail)
					: collider.worldCenter;
				const aq::math::Vector3 diff     = tip - closest;
				const float             distance = diff.Length();
				// ちょうど中心にあると押し出す向きが決まらないので、そのままにする
				if (distance >= radius || distance < MIN_LENGTH) continue;

				tip    = closest + diff * (radius / distance);
				pushed = true;
			}
			return pushed;
		}


		void SpringBoneComponent::RotateBoneToward(const int32_t boneIndex, const aq::math::Matrix4x4& parentWorld,
		                                           const aq::math::Vector3& head, const aq::math::Vector3& target,
		                                           const aq::math::Vector3& tip)
		{
			// 親のワールドの行列の逆行列で親の空間の点にする (FBX の鏡映・大きさも行列ごと戻す)
			aq::math::Matrix4x4 worldToParent;
			worldToParent.Inverse(parentWorld);
			const aq::math::Vector3 headInParent = TransformPoint(head, worldToParent);
			aq::math::Vector3 from = TransformPoint(target, worldToParent) - headInParent;
			aq::math::Vector3 to   = TransformPoint(tip, worldToParent) - headInParent;
			if (!from.TryNormalize() || !to.TryNormalize()) return;

			const aq::math::Quaternion delta = MakeFromToRotation(from, to);

			aq::graphics::BoneLocalPose& bonePose = workPose_[boneIndex];
			if (!bonePose.hasKey) {
				// キーの無い骨は単位行列扱いなので、その値で回転を持たせる
				bonePose.translation.Set(0.0f, 0.0f, 0.0f);
				bonePose.rotation = aq::math::Quaternion::Identity;
				bonePose.scale.Set(1.0f, 1.0f, 1.0f);
				bonePose.hasKey   = true;
			}
			// エンジンの規約は local * parent: 先に元の回転、次に親の空間での補正
			bonePose.rotation = bonePose.rotation * delta;
		}


		/************************************/




		/**
		 * 揺れものの System
		 */
		void SpringBoneSystem::Update()
		{
			// AnimationSystem と同じく、止まっているグループ (一時停止・ヒットストップ) は飛ばす
			const float deltaTime = aq::Engine::GetDeltaTime();
			aq::ecs::ForeachActive<HierarchicalTransformComponent, SkeletalMeshComponent, AnimationComponent, SpringBoneComponent>(
				[deltaTime](const aq::ecs::Entity&, HierarchicalTransformComponent* transformComponent,
				            SkeletalMeshComponent* skeletalMeshComponent, AnimationComponent* animationComponent,
				            SpringBoneComponent* springBoneComponent)
				{
					springBoneComponent->Update(deltaTime, *transformComponent, skeletalMeshComponent, *animationComponent);
				});
		}
	}
}
