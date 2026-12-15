#pragma once
#include <memory>
#include <vector>
#include "Resource/Resource.h"
#include "Math/Matrix.h"


namespace aq
{
	namespace graphics
	{
		/**
		 * 骨 1 本のローカルの姿勢(親から見た変換)
		 *
		 * キーの無い骨は hasKey が false で、行列にするときは単位行列として扱う
		 * (位置 0・回転なし・大きさ 1 を入れておく)。
		 */
		struct BoneLocalPose
		{
			math::Vector3    translation;   ///< 位置
			math::Quaternion rotation;      ///< 回転
			math::Vector3    scale;         ///< 大きさ
			bool             hasKey;        ///< キーがあるか(false なら単位行列扱い)
		};


		/** 骨ごとのローカルの姿勢(骨の配列と同じ並び) */
		using LocalPose = std::vector<BoneLocalPose>;




		/**
		 * アニメーションクリップ
		 *
		 * AnimationResource (TKA ファイル) を参照し、指定時刻のスキニング行列を計算する。
		 * 計算されたボーン行列は AnimationComponent が SkeletalMesh に渡す。
		 *
		 * ボーン行列の計算手順:
		 *  1. 各ボーンのキーフレームをサンプリングしてローカルの姿勢を求める (SampleLocalPose)
		 *  2. ルートから末端へ向かってグローバル行列を累積し、
		 *     逆バインドポーズ行列を乗算してスキニング行列を得る (ComposeSkinning)
		 * 姿勢を混ぜる (クロスフェード・レイヤー) ときは 1 と 2 の間で混ぜる。
		 */
		class AnimationClip
		{
		public:
			AnimationClip() = default;
			~AnimationClip() = default;

			void Initialize(res::RefAnimationResource resource);

			/**
			 * 指定時刻のスキニング行列を計算して outMatrices に書き込む。
			 * bones: SkeletalMeshResource::GetBones() で得たボーン配列 (逆バインドポーズ含む)
			 * outMatrices: boneCount 個の行列が書き込まれる
			 */
			void CalcBoneMatrices(float                            time,
			                      const std::vector<res::BoneData>& bones,
			                      std::vector<math::Matrix4x4>&     outMatrices) const;

			/**
			 * 指定時刻の骨ごとのローカルの姿勢を取る (時刻はクリップの長さでループさせる)
			 *
			 * @param time    時刻 [秒]
			 * @param bones   骨の配列 (骨の数だけ使う)
			 * @param outPose 骨の数の姿勢が書き込まれる
			 * @return 取れたら true。クリップが読み込み前・骨が無いときは false (outPose は触らない)
			 */
			bool SampleLocalPose(float                            time,
			                     const std::vector<res::BoneData>& bones,
			                     LocalPose&                        outPose) const;

			/**
			 * ローカルの姿勢から骨ごとのグローバルの行列 (モデルの空間) を作る
			 *
			 * ローカルの行列 (大きさ × 回転 × 位置。キーの無い骨は単位行列) を親から累積する
			 * (親が子より前に並んでいる前提)。ComposeSkinning の前半。
			 * @param pose       骨ごとのローカルの姿勢 (骨の数と同じ要素数)
			 * @param bones      骨の配列 (親の番号)
			 * @param outGlobals 骨の数の行列が書き込まれる
			 */
			static void ComposeGlobal(const LocalPose&                  pose,
			                          const std::vector<res::BoneData>& bones,
			                          std::vector<math::Matrix4x4>&     outGlobals);

			/**
			 * ローカルの姿勢からスキニング行列を作る
			 *
			 * ComposeGlobal でグローバルの行列にし、逆バインドポーズを掛ける。
			 * @param pose        骨ごとのローカルの姿勢 (骨の数と同じ要素数)
			 * @param bones       骨の配列 (親の番号・逆バインドポーズ)
			 * @param outMatrices 骨の数の行列が書き込まれる
			 */
			static void ComposeSkinning(const LocalPose&                  pose,
			                            const std::vector<res::BoneData>& bones,
			                            std::vector<math::Matrix4x4>&     outMatrices);

			float GetDuration() const;
			bool  IsValid()     const;
			bool  IsLoaded()    const;

		private:
			res::RefAnimationResource resource_;
		};
	}
}
