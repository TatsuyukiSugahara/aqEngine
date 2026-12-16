#pragma once
#include <map>
#include <string>
#include "ECS/ECS.h"
#include "Graphics/AnimationClip.h"

namespace aq { namespace util { class JsonValue; } }


namespace aq
{
	namespace ecs
	{
		class SkeletalMeshComponent;


		class AnimationComponent : public aq::ecs::IComponent
		{
			ecsComponent(aq::ecs::AnimationComponent);

		public:
			struct AnimationSlot
			{
				std::string                   name;   // オーサリング名（serialize/エディタ表示用）
				std::string                   path;
				aq::res::RefAnimationResource resource;
				aq::graphics::AnimationClip   clip;
				bool                          loadRequested = false;
			};

		private:
			std::map<uint32_t, AnimationSlot> slots_;
			uint32_t                          currentHashKey_;
			float                             currentTime_;
			float                             playSpeed_;
			bool                              isPlaying_;
			bool                              isLooping_;

			/**
			 * クロスフェード (切替元の凍結した姿勢と合成する。実行時のみ。blendRemaining_ > 0 の間)
			 * 切替元は、覚えた土台の姿勢 (blendFromPose_) を使う。骨が合わなければ
			 * 切替元のクリップを凍結した時刻でサンプルし直す (blendFromHashKey_・blendFromTime_)
			 * 設計書/アニメの上半身レイヤー設計.md §6
			 */
			uint32_t                          blendFromHashKey_;    // 切替元のクリップ (0 = 無し。姿勢が使えないときのフォールバック)
			float                             blendFromTime_;       // 切替時点で凍結した再生時刻
			float                             blendRemaining_;      // 残りフェード時間 [s]
			float                             blendDuration_;       // フェード全長 [s]
			aq::graphics::LocalPose           blendFromPose_;       // 切替時点の土台の姿勢 (凍結)
			const void*                       blendFromPoseBones_;  // blendFromPose_ を覚えたときの骨の配列
			uint32_t                          blendFromPoseBoneCount_; // blendFromPose_ を覚えたときの骨の数
			bool                              blendFromUsePose_;    // 切替元に blendFromPose_ を使うか

			/**
			 * レイヤー (マスクの骨だけを別のクリップで上書きする。1 本だけ・ループしない。実行時のみ)
			 * 設計書/アニメの上半身レイヤー設計.md
			 */
			uint32_t                          layerHashKey_;        // 0 = レイヤーなし
			float                             layerTime_;           // レイヤーのクリップの再生時刻 [s]
			float                             layerElapsed_;        // PlayLayer からの経過 (フェードインの基準) [s]
			float                             layerBlendSec_;       // 始め・終わりのフェードの長さ [s]
			float                             layerWeight_;         // 最後に使った重み (smoothstep 後。0〜1)
			float                             layerStopRemaining_;  // StopLayer の残りフェード時間 [s] (0 = 止め中でない)
			float                             layerStopDuration_;   // StopLayer のフェード全長 [s]
			float                             layerStopFromWeight_; // StopLayer を呼んだときの重み
			std::string                       layerMaskRootName_;   // マスクの根の骨の名前

			/** マスク (骨ごとに 1 = マスク内。作ったときの骨の配列・数・根の名前と比べて作り直す) */
			std::vector<uint8_t>              layerMask_;
			const void*                       layerMaskBones_;      // 作ったときの骨の配列
			uint32_t                          layerMaskBoneCount_;  // 作ったときの骨の数
			std::string                       layerMaskBuiltRoot_;  // 作ったときの根の名前
			bool                              layerMaskFound_;      // 根の骨が見つかったか

			/**
			 * レイヤーの切替元 (PlayLayer を呼んだときの表示の姿勢を凍結し、和のマスクの骨だけ g で寄せる)
			 * g は layerFromRemaining_ / layerFromDuration_ (線形に 1 → 0)。レイヤーが終わっても続く
			 */
			aq::graphics::LocalPose           layerFromPose_;       // 凍結した表示の姿勢
			std::vector<uint8_t>              layerFromMask_;       // 寄せる骨 (古いマスク・新しいマスク・前の layerFromMask_ の和)
			const void*                       layerFromPoseBones_;  // layerFromPose_ を覚えたときの骨の配列
			uint32_t                          layerFromPoseBoneCount_; // layerFromPose_ を覚えたときの骨の数
			float                             layerFromRemaining_;  // 残りの補間時間 [s] (0 = 補間なし)
			float                             layerFromDuration_;   // 補間の全長 [s]
			float                             layerFromWeight_;     // 最後に使った g (0〜1)
			bool                              layerFromMaskPending_; // 新しいレイヤーのマスクをまだ和に入れていない

			/** 直前の Update で混ぜた姿勢 (切り替えの瞬間の切替元にする) */
			aq::graphics::LocalPose           lastBasePose_;        // 土台 (クロスフェードまで。レイヤーの前)
			aq::graphics::LocalPose           lastFinalPose_;       // 表示した姿勢 (レイヤーまで)
			const void*                       lastPoseBones_;       // 覚えたときの骨の配列 (nullptr = まだ無い)
			uint32_t                          lastPoseBoneCount_;   // 覚えたときの骨の数
#ifdef AQ_DEBUG_IMGUI
			// エディタのクリップ候補表示用キャッシュ (モデルパスが変わった時だけ再列挙)。
			std::string                       clipListModel_;
			std::vector<std::string>          clipList_;
#endif

		public:
			AnimationComponent();

			void AddAnimation(uint32_t nameHash, const char* path);
			// 名前から hash を計算し、name も保持する（serialize 対応版）。
			void AddAnimation(const char* name, const char* path);

			/**
			 * 再生を開始する。blendSec の間、切替元の凍結した姿勢とクロスフェードして合成する (0 で即時切替)。
			 * 切替元は直前に表示した土台の姿勢 (同じクリップの流し直し・クロスフェードの途中も同じ)。
			 * まだ姿勢が無い・骨が変わったときは、別クリップからの切替だけ、切替元のクリップを凍結した時刻で混ぜる。
			 */
			void Play(uint32_t nameHash, bool looping = true, float blendSec = 0.15f);
			void Stop() { isPlaying_ = false; }

			/**
			 * 今のクリップの時刻を進めているか。ループしない Play は終わりで false になる。
			 * クリップの読み込み中は時刻が進まないので true のまま (読み込みに失敗したときも true のまま)。
			 */
			bool IsPlaying() const { return isPlaying_; }

			/** 登録したすべてのクリップの読み込みを頼む (最初の再生で読み込みを待って時刻が止まらないように。完了は保証しない) */
			void RequestLoadAll();

			/**
			 * レイヤーを流し始める (ループしない 1 回だけ)
			 *
			 * maskRootBone の骨とその子孫のローカルの姿勢を、このクリップの姿勢で上書きする。
			 * 重みは始めの blendSec で 0 → 1、クリップの終わりの blendSec で 1 → 0 (smoothstep)。
			 * レイヤーの最中 (またはレイヤーの切替元の補間の最中) に呼ぶと、フェードインはせず、
			 * 直前の表示の姿勢から blendSec で新しいレイヤーへ移る (古いマスクと新しいマスクの和の骨)。
			 * 終われば自動で止まる。時刻は playSpeed で進む。名前の骨が無ければ何もしない。
			 * スレッドの約束は Play と同じ (このコンポーネントの Update と同時に呼ばない)。
			 * @param nameHash     登録済みのクリップの名前のハッシュ
			 * @param maskRootBone マスクの根の骨の名前 (例: "Spine")
			 * @param blendSec     始め・終わりのフェードの長さ [秒]
			 * @param startTime    流し始める時刻 [秒] (全身で流していたアニメの続きを移すとき GetCurrentTime() を渡す)
			 */
			void PlayLayer(uint32_t nameHash, const char* maskRootBone, float blendSec, float startTime = 0.0f);

			/**
			 * レイヤーを途中から抜く (今の重みから blendSec で 0 へ。0 以下なら即座に止める)
			 */
			void StopLayer(float blendSec);

			/** レイヤーを流しているか */
			bool IsLayerActive() const { return layerHashKey_ != 0; }

			float GetCurrentTime() const { return currentTime_; }
			float GetPlaySpeed()   const { return playSpeed_; }
			void  SetPlaySpeed(float speed) { playSpeed_ = speed; }

			/**
			 * 直前の Update で混ぜ終えた表示の姿勢 (レイヤーまで) を取る
			 *
			 * 揺れもの (SpringBoneSystem) が目標の姿勢にする。AnimationSystem の後に読むこと。
			 * @param bones 今の骨の配列
			 * @return 覚えたときの骨の配列・数が bones と同じなら姿勢。まだ無い・骨が違うなら nullptr
			 */
			const aq::graphics::LocalPose* GetLastPose(const std::vector<aq::res::BoneData>& bones) const;

			void Update(float deltaTime, SkeletalMeshComponent* skelMeshComp);

			// JSON シリアライズ（{ playSpeed, clips:[{name,path}] }）。
			// visitor では配列を扱えないため専用実装（.cpp）。
			void SerializeTo(util::JsonValue& out) const;
			void DeserializeFrom(const util::JsonValue& in);
#ifdef AQ_DEBUG_IMGUI
			// Prefab エディタ / Entity インスペクタ共用のクリップ一覧 UI（.cpp）。
			// fbxModelPath が .fbx の場合、その中のクリップ名を候補表示して選ぶだけで登録できる。
			void DrawInspectorImGui(const std::string& fbxModelPath = "");
#endif


		private:
			/** スロットのクリップを読み込み要求する (まだなら) */
			static void RequestLoad(AnimationSlot& slot);

			/** マスクを作る (骨の配列・数・根の名前のどれかが前と変われば作り直す) */
			void UpdateLayerMask(const std::vector<aq::res::BoneData>& bones);

			/** レイヤーの時刻を進めて重みを返す (終われば止める。流していなければ 0) */
			float AdvanceLayer(float deltaTime);

			/** クロスフェードの残りを進めて切替元の重みを返す (切替元の姿勢の骨が合わなければクリップへ戻す) */
			float AdvanceBlendFrom(float deltaTime, const std::vector<aq::res::BoneData>& bones);

			/** レイヤーの切替元の補間を進めて g を返す (骨が合わなければ捨てる。新しいマスクを和に入れる) */
			float AdvanceLayerFrom(float deltaTime, const std::vector<aq::res::BoneData>& bones);

			/**
			 * 時刻を進めて、表示する姿勢を作る (Update の行列にする前まで)
			 * @param deltaTime     進める時間 [秒]
			 * @param bones         骨の配列
			 * @param outPose       表示するローカルの姿勢
			 * @param outBasePose   土台 (クロスフェードまで混ぜた、レイヤーの前) のローカルの姿勢
			 * @return 姿勢が作れたら true
			 */
			bool ComposeLocalPose(float deltaTime, const std::vector<aq::res::BoneData>& bones,
			                      aq::graphics::LocalPose& outPose, aq::graphics::LocalPose& outBasePose);

			/**
			 * 土台 (とそのクロスフェード) とレイヤーをローカルの姿勢で混ぜる
			 * @param bones           骨の配列
			 * @param fromWeight      クロスフェードの切替元の重み (0 = 切替元を使わない)
			 * @param layerWeight     レイヤーの重み (0 = レイヤーを使わない)
			 * @param layerFromWeight レイヤーの切替元の重み g (0 = 使わない。最後に和のマスクの骨だけ寄せる)
			 * @param outPose         混ぜたあとのローカルの姿勢
			 * @param outBasePose     土台 (クロスフェードまで混ぜた、レイヤーの前) のローカルの姿勢
			 * @return 土台の姿勢が取れたら true
			 */
			bool BuildLocalPose(const std::vector<aq::res::BoneData>& bones, float fromWeight, float layerWeight,
			                    float layerFromWeight, aq::graphics::LocalPose& outPose,
			                    aq::graphics::LocalPose& outBasePose);


		};


		class AnimationSystem : public aq::ecs::SystemBase
		{
		public:
			void Update() override;
		};
	}
}
