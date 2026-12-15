#include "aq.h"
#include "AnimationClip.h"
#include <cmath>


namespace aq
{
	namespace graphics
	{
		void AnimationClip::Initialize(res::RefAnimationResource resource)
		{
			resource_ = resource;
		}


		float AnimationClip::GetDuration() const
		{
			if (!resource_ || !resource_->IsCompleted()) return 0.0f;
			return resource_->GetDuration();
		}


		bool AnimationClip::IsValid() const
		{
			return resource_ != nullptr && !resource_->IsFailed();
		}


		bool AnimationClip::IsLoaded() const
		{
			return resource_ && resource_->IsCompleted();
		}


		void AnimationClip::CalcBoneMatrices(float                             time,
		                                      const std::vector<res::BoneData>& bones,
		                                      std::vector<math::Matrix4x4>&     outMatrices) const
		{
			LocalPose pose;
			if (!SampleLocalPose(time, bones, pose)) return;
			ComposeSkinning(pose, bones, outMatrices);
		}


		bool AnimationClip::SampleLocalPose(float                             time,
		                                     const std::vector<res::BoneData>& bones,
		                                     LocalPose&                        outPose) const
		{
			if (!IsLoaded()) return false;

			const res::AnimationClipData* clipData = resource_->GetClipData();
			if (!clipData) return false;

			const uint32_t boneCount = static_cast<uint32_t>(bones.size());
			if (boneCount == 0) return false;

			// 時刻をループさせる
			float t = time;
			if (clipData->duration > 0.0f) {
				t = std::fmod(t, clipData->duration);
				if (t < 0.0f) t += clipData->duration;
			}

			// キーの無い骨は単位行列扱い (位置 0・回転なし・大きさ 1)
			const BoneLocalPose identityPose = {
				math::Vector3(0.0f, 0.0f, 0.0f),
				math::Quaternion(0.0f, 0.0f, 0.0f, 1.0f),
				math::Vector3(1.0f, 1.0f, 1.0f),
				false
			};
			outPose.assign(boneCount, identityPose);

			for (uint32_t boneNo = 0; boneNo < boneCount; ++boneNo) {
				if (boneNo >= clipData->boneKeyframes.size()) continue;
				const auto& kfs = clipData->boneKeyframes[boneNo];
				if (kfs.empty()) continue;

				// 時刻 t を挟む 2 つのキーフレームを探す
				int32_t prevIdx = 0;
				int32_t nextIdx = 0;
				if (kfs.size() > 1) {
					if (t <= kfs.front().time) {
						prevIdx = 0;
						nextIdx = 0;
					}
					else if (t >= kfs.back().time) {
						prevIdx = static_cast<int32_t>(kfs.size()) - 1;
						nextIdx = prevIdx;
					}
					else {
						nextIdx = 1;
						while (nextIdx < static_cast<int32_t>(kfs.size()) && kfs[nextIdx].time < t) {
							++nextIdx;
						}
						if (nextIdx >= static_cast<int32_t>(kfs.size())) {
							nextIdx = static_cast<int32_t>(kfs.size()) - 1;
						}
						prevIdx = nextIdx - 1;
					}
				}

				math::Vector3    trans = kfs[prevIdx].translation;
				math::Quaternion rot   = kfs[prevIdx].rotation;
				math::Vector3    scale = kfs[prevIdx].scale;

				if (prevIdx != nextIdx) {
					const float dt = kfs[nextIdx].time - kfs[prevIdx].time;
					const float alpha = (dt > 0.0f)
						? std::clamp((t - kfs[prevIdx].time) / dt, 0.0f, 1.0f)
						: 0.0f;

					// 線形補間 (位置・スケール)
					trans.x = kfs[prevIdx].translation.x + alpha * (kfs[nextIdx].translation.x - kfs[prevIdx].translation.x);
					trans.y = kfs[prevIdx].translation.y + alpha * (kfs[nextIdx].translation.y - kfs[prevIdx].translation.y);
					trans.z = kfs[prevIdx].translation.z + alpha * (kfs[nextIdx].translation.z - kfs[prevIdx].translation.z);
					scale.x = kfs[prevIdx].scale.x + alpha * (kfs[nextIdx].scale.x - kfs[prevIdx].scale.x);
					scale.y = kfs[prevIdx].scale.y + alpha * (kfs[nextIdx].scale.y - kfs[prevIdx].scale.y);
					scale.z = kfs[prevIdx].scale.z + alpha * (kfs[nextIdx].scale.z - kfs[prevIdx].scale.z);

					// 球面線形補間 (回転クォータニオン)
					DirectX::XMVECTOR q0 = DirectX::XMLoadFloat4(
						reinterpret_cast<const DirectX::XMFLOAT4*>(&kfs[prevIdx].rotation));
					DirectX::XMVECTOR q1 = DirectX::XMLoadFloat4(
						reinterpret_cast<const DirectX::XMFLOAT4*>(&kfs[nextIdx].rotation));
					q0 = DirectX::XMQuaternionNormalize(q0);
					q1 = DirectX::XMQuaternionNormalize(q1);
					if (DirectX::XMVectorGetX(DirectX::XMVector4Dot(q0, q1)) < 0.0f) {
						q1 = DirectX::XMVectorNegate(q1);
					}
					const DirectX::XMVECTOR qr = DirectX::XMQuaternionNormalize(
						DirectX::XMQuaternionSlerp(q0, q1, alpha));
					DirectX::XMStoreFloat4(reinterpret_cast<DirectX::XMFLOAT4*>(&rot), qr);
				}

				BoneLocalPose& bonePose = outPose[boneNo];
				bonePose.translation = trans;
				bonePose.rotation    = rot;
				bonePose.scale       = scale;
				bonePose.hasKey      = true;
			}
			return true;
		}


		void AnimationClip::ComposeGlobal(const LocalPose&                  pose,
		                                  const std::vector<res::BoneData>& bones,
		                                  std::vector<math::Matrix4x4>&     outGlobals)
		{
			const uint32_t boneCount = static_cast<uint32_t>(std::min(bones.size(), pose.size()));

			// ─── Step 1: ローカル変換行列 (キーの無い骨は単位行列) ─────────────
			std::vector<math::Matrix4x4> localMatrices(boneCount, math::Matrix4x4::Identity);
			for (uint32_t boneNo = 0; boneNo < boneCount; ++boneNo) {
				const BoneLocalPose& bonePose = pose[boneNo];
				if (!bonePose.hasKey) continue;

				// ローカル行列: Scale * Rotate * Translate
				math::Matrix4x4 scaleMat, rotMat, transMat;
				scaleMat.MakeScaling(bonePose.scale);
				rotMat.MakeRotationFromQuaternion(bonePose.rotation);
				transMat.MakeTranslation(bonePose.translation);
				localMatrices[boneNo].Mull(scaleMat, rotMat);
				localMatrices[boneNo].Mull(localMatrices[boneNo], transMat);
			}

			// ─── Step 2: グローバル行列を累積 (親が子より前に並んでいる前提) ───
			outGlobals.resize(boneCount);
			for (uint32_t boneNo = 0; boneNo < boneCount; ++boneNo) {
				if (bones[boneNo].parentIndex < 0) {
					outGlobals[boneNo] = localMatrices[boneNo];
				} else {
					outGlobals[boneNo].Mull(
						localMatrices[boneNo],
						outGlobals[static_cast<uint32_t>(bones[boneNo].parentIndex)]);
				}
			}
		}


		void AnimationClip::ComposeSkinning(const LocalPose&                  pose,
		                                     const std::vector<res::BoneData>& bones,
		                                     std::vector<math::Matrix4x4>&     outMatrices)
		{
			// ─── Step 1・2: グローバル行列 (モデルの空間) ─────────────────────
			ComposeGlobal(pose, bones, outMatrices);

			// ─── Step 3: 逆バインドポーズを乗算してスキニング行列を得る ────────
			const uint32_t boneCount = static_cast<uint32_t>(outMatrices.size());
			for (uint32_t boneNo = 0; boneNo < boneCount; ++boneNo) {
				math::Matrix4x4 skinMatrix;
				skinMatrix.Mull(bones[boneNo].inverseBindPose, outMatrices[boneNo]);
				outMatrices[boneNo] = skinMatrix;
			}
		}
	}
}
