#pragma once
#include <string>
#include <vector>
#include "ECS/ECS.h"
#include "Graphics/AnimationClip.h"

namespace aq { namespace util { class JsonValue; } }


namespace aq
{
	namespace ecs
	{
		struct HierarchicalTransformComponent;
		class SkeletalMeshComponent;
		class AnimationComponent;


		/**
		 * 揺れもの (スプリングボーン) の設定
		 *
		 * 長さはメートル。設計書/揺れもの設計.md §2・§2.2
		 */
		struct SpringBoneSettings
		{
			/** 鎖 1 本 (根の骨から子が 1 本の間たどる。骨 2 本以上) */
			struct ChainSettings
			{
				std::string       root;                                          ///< 根の骨の名前
				float             stiffness    = 1.0f;                           ///< 目標の向きへ戻す強さ (0 以上)
				float             drag         = 0.4f;                           ///< 抵抗 (0〜1)
				float             gravityPower = 0.0f;                           ///< 重力の強さ (0 以上)
				aq::math::Vector3 gravityDir   = aq::math::Vector3(0.0f, -1.0f, 0.0f); ///< 重力の向き (ワールド)
				float             hitRadius    = 0.0f;                           ///< 鎖の骨の当たりの半径 (0 以上)
				float             tipLength    = 0.0f;                           ///< 端の骨の先端の長さ (0 以上。hasTipLength のときだけ使う)
				bool              hasTipLength = false;                          ///< false なら端の骨の 1 つ前の骨の長さを使う
				float             moveInfluence = 1.0f;                          ///< 移動の効き (0〜1)。キャラの移動・回転のうち揺れに効かせる割合 (残りは先端もキャラと一緒に運ぶ)
			};

			/** 当たり (球。tail があればカプセル) */
			struct ColliderSettings
			{
				std::string       bone;                ///< 付ける骨の名前
				aq::math::Vector3 offset;              ///< 中心 (骨のローカルの空間)
				aq::math::Vector3 tail;                ///< カプセルの 2 点目 (骨のローカルの空間。hasTail のときだけ使う)
				float             radius  = 0.0f;      ///< 半径 (0 以上)
				bool              hasTail = false;     ///< カプセルか
			};

			float                         subStep       = 1.0f / 60.0f; ///< 積分の刻み [秒] (> 0)
			float                         maxDeltaTime  = 1.0f / 15.0f; ///< 1 フレームでためる時間の上限 [秒] (>= subStep)
			float                         resetDistance = 1.0f;         ///< 根が 1 フレームでこれより動いたらやり直す [m]
			std::vector<ChainSettings>    chains;
			std::vector<ColliderSettings> colliders;
		};


		/**
		 * JSON から揺れものの設定を作る (設計書/揺れもの設計.md §2.2)
		 *
		 * @param json  設定の JSON (オブジェクト)
		 * @param out   読めたときだけ書き換える
		 * @param error 読めなかったときの理由
		 * @return 読めたら true。知らないキー・型の違い・範囲外・必須のキーが無いときは false
		 */
		bool ParseSpringBoneSettings(const aq::util::JsonValue& json, SpringBoneSettings& out, std::string& error);




		/**
		 * 揺れもの (スプリングボーン)
		 *
		 * AnimationComponent が混ぜ終えた表示の姿勢を目標にして、鎖の骨のローカルの回転をばねで揺らし、
		 * スキニング行列を作り直して SkeletalMesh に差し替える (AnimationComponent へは書き戻さない)。
		 * 設定と、鎖・当たりを骨の番号に解いた物と、骨ごとの今と前の先端 (ワールド) を持つ。
		 * 設計書/揺れもの設計.md
		 */
		class SpringBoneComponent : public aq::ecs::IComponent
		{
			ecsComponent(aq::ecs::SpringBoneComponent);

		public:
			/** 関節 (鎖の骨 1 本) のデバッグ用の値 (ワールド。最後の Update の値) */
			struct JointDebugInfo
			{
				int32_t           boneIndex;    ///< 骨の番号
				uint32_t          chainIndex;   ///< 設定の鎖の番号
				aq::math::Vector3 head;         ///< 骨の頭
				aq::math::Vector3 targetTip;    ///< 目標の先端 (アニメの姿勢での先端。最後に作った物)
				aq::math::Vector3 currentTip;   ///< 覚えた先端 (今)
				aq::math::Vector3 displayTip;   ///< 表示の先端 (揺れのあとの骨の行列で求めた先端)
				float             hitRadius;    ///< 当たりの半径 (ワールド)
			};

			/** 当たりのデバッグ用の値 (ワールド。最後の Update の値) */
			struct ColliderDebugInfo
			{
				int32_t           boneIndex;    ///< 骨の番号
				aq::math::Vector3 center;       ///< 中心
				aq::math::Vector3 tail;         ///< カプセルの 2 点目 (球なら center と同じ)
				float             radius;       ///< 半径
				bool              isCapsule;    ///< カプセルか
			};


		private:
			/** 解いた関節 (骨の番号の小さい順 = 親が先) */
			struct Joint
			{
				int32_t           boneIndex;
				uint32_t          chainIndex;
				aq::math::Vector3 tipLocal;     ///< 先端 (骨のローカルの空間)
				aq::math::Vector3 gravityDir;   ///< 重力の向き (正規化済み。0 なら重力なし)
				float             stiffness;
				float             drag;
				float             gravityPower;
				float             hitRadius;    ///< 当たりの半径 (モデルの空間)
				float             moveInfluence; ///< 移動の効き (0〜1)
				aq::math::Vector3 currentTip;   ///< 今の先端 (ワールド)
				aq::math::Vector3 prevTip;      ///< 前の先端 (ワールド)
				aq::math::Vector3 lastHead;     ///< 最後に作った頭 (ワールド。デバッグ用)
				aq::math::Vector3 lastTarget;   ///< 最後に作った目標の先端 (ワールド。デバッグ用)
				aq::math::Vector3 lastDisplay;  ///< 最後の表示の先端 (ワールド。デバッグ用)
			};

			/** 解いた当たり */
			struct Collider
			{
				int32_t           boneIndex;
				aq::math::Vector3 offset;       ///< 中心 (骨のローカルの空間)
				aq::math::Vector3 tail;         ///< カプセルの 2 点目 (骨のローカルの空間)
				float             radius;       ///< 半径 (モデルの空間)
				bool              isCapsule;
				aq::math::Vector3 worldCenter;  ///< 今の刻みの中心 (ワールド)
				aq::math::Vector3 worldTail;    ///< 今の刻みの 2 点目 (ワールド)
			};

			/** 1 回の解き方 */
			enum class SolveMode : uint8_t
			{
				Reset,       ///< 先端を目標の先端に置く (積分しない。表示はアニメの姿勢)
				Integrate,   ///< 1 刻み積分して、揺れた先端へ向ける
				Apply,       ///< 積分せず、覚えた先端へ向ける
			};


		private:
			/** 設定 */
			SpringBoneSettings      settings_;
			bool                    settingsDirty_;     ///< 設定を入れ直した (解き直してやり直す)
			bool                    resetRequested_;    ///< Reset() を呼んだ

			/** 解いた鎖と当たり (解いたときの骨の配列・数と比べて解き直す) */
			std::vector<Joint>      joints_;
			std::vector<Collider>   colliders_;
			const void*             resolvedBones_;     ///< 解いたときの骨の配列 (nullptr = まだ)
			uint32_t                resolvedBoneCount_; ///< 解いたときの骨の数

			/** 揺れの状態 */
			float                   accumulatedTime_;   ///< ためた揺れの時間 [秒]
			aq::math::Vector3       prevRootPosition_;  ///< 前のフレームの根の位置 (ワールド)
			aq::math::Vector3       prevModelTranslation_; ///< 前のフレームのモデル → ワールドの位置の成分
			aq::math::Matrix4x4     prevStepModelToWorld_; ///< 前に積分した刻みのモデル → ワールド (移動の効きで先端を運ぶ)
			float                   worldScale_;        ///< 今のフレームのモデル → ワールドの大きさ (一様)
			uint32_t                lastStepCount_;     ///< 最後のフレームで積分した回数
			bool                    hasState_;          ///< 先端を置いたか (false なら次はやり直し)
			bool                    lastFrameReset_;    ///< 最後のフレームでやり直したか

			/** 作業用 (毎フレーム作り直す) */
			aq::graphics::LocalPose      workPose_;
			std::vector<aq::math::Matrix4x4> globals_;


		public:
			SpringBoneComponent();

			/** 設定を入れる (次の Update で鎖と当たりを解き直し、やり直す) */
			void SetSettings(const SpringBoneSettings& settings);
			const SpringBoneSettings& GetSettings() const { return settings_; }

			/** 次の Update でやり直す (先端を目標の先端に置く) */
			void Reset() { resetRequested_ = true; }

			/**
			 * 揺らして骨の行列を差し替える (SpringBoneSystem から呼ぶ)
			 *
			 * @param deltaTime     フレームの時間 [秒] (playSpeed を掛ける前)
			 * @param transform     キャラのワールドの変換
			 * @param skelMeshComp  骨入りのモデル (行列を差し替える)
			 * @param animation     混ぜ終えた表示の姿勢と playSpeed を読む
			 */
			void Update(float deltaTime, const HierarchicalTransformComponent& transform,
			            SkeletalMeshComponent* skelMeshComp, const AnimationComponent& animation);


		public:
			/** 解いた関節の数 (デバッグ・評価用) */
			uint32_t GetJointCount() const { return static_cast<uint32_t>(joints_.size()); }

			/** 関節のデバッグ用の値を取る (範囲外なら false) */
			bool GetJointDebugInfo(uint32_t index, JointDebugInfo& out) const;

			/** 解いた当たりの数 (デバッグ・評価用) */
			uint32_t GetColliderCount() const { return static_cast<uint32_t>(colliders_.size()); }

			/** 当たりのデバッグ用の値を取る (範囲外なら false) */
			bool GetColliderDebugInfo(uint32_t index, ColliderDebugInfo& out) const;

			/** 最後のフレームで積分した回数 (0 = 積分しないフレーム) */
			uint32_t GetLastStepCount() const { return lastStepCount_; }

			/** 最後のフレームでやり直したか */
			bool WasResetLastFrame() const { return lastFrameReset_; }


		private:
			/** 鎖と当たりを骨の番号に解く (見つからない骨・骨 1 本の鎖はログを出して使わない) */
			void Resolve(const std::vector<aq::res::BoneData>& bones);

			/**
			 * 1 回解く: アニメの姿勢から作り直し、関節ごとに (積分して) 先端へ向ける回転を当てる
			 * 結果は workPose_ に入る
			 * @param animPose     アニメの表示の姿勢
			 * @param bones        骨の配列
			 * @param modelToWorld モデル → ワールド
			 * @param mode         解き方
			 * @param stepTime     積分の刻み [秒] (Integrate のときだけ使う)
			 */
			void Solve(const aq::graphics::LocalPose& animPose, const std::vector<aq::res::BoneData>& bones,
			           const aq::math::Matrix4x4& modelToWorld, SolveMode mode, float stepTime);

			/**
			 * 移動の効き: 前に積分した刻みから今の刻みへのキャラの変化で、先端を (1 − moveInfluence) だけ運ぶ
			 * @param stepModelToWorld 今の刻みのモデル → ワールド (前の刻みの値としても覚える)
			 */
			void CarryTips(const aq::math::Matrix4x4& stepModelToWorld);

			/** 先端を当たりから押し出す (押し出したら true) */
			bool PushOutFromColliders(const Joint& joint, aq::math::Vector3& tip) const;

			/**
			 * 骨の回転を、頭 → 目標の先端の向きから頭 → 揺れた先端の向きへ回す (親の空間で作る。q' = q × Δ)
			 * @param boneIndex   骨の番号
			 * @param parentWorld 親のワールドの行列 (G[親] × M)
			 * @param head        骨の頭 (ワールド)
			 * @param target      目標の先端 (ワールド)
			 * @param tip         揺れた先端 (ワールド)
			 */
			void RotateBoneToward(int32_t boneIndex, const aq::math::Matrix4x4& parentWorld,
			                      const aq::math::Vector3& head, const aq::math::Vector3& target,
			                      const aq::math::Vector3& tip);
		};




		/**
		 * 揺れものの System
		 *
		 * AnimationSystem・HierarcicalTransformSystem の後、RenderSystem の前に走る (AppHost で順番を付ける)。
		 * ワーカースレッドで走る。書くのは SpringBoneComponent と SkeletalMesh の行列だけ。
		 */
		class SpringBoneSystem : public aq::ecs::SystemBase
		{
		public:
			void Update() override;
		};
	}
}
