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

			/** クロスフェード (切替元クリップの凍結ポーズと合成する。実行時のみ) */
			uint32_t                          blendFromHashKey_;    // 0 = フェードなし
			float                             blendFromTime_;       // 切替時点で凍結した再生時刻
			float                             blendRemaining_;      // 残りフェード時間 [s]
			float                             blendDuration_;       // フェード全長 [s]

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
			 * 再生を開始する。別クリップからの切替時は blendSec の間、切替元の
			 * 凍結ポーズとクロスフェードして合成する (0 で即時切替)。
			 */
			void Play(uint32_t nameHash, bool looping = true, float blendSec = 0.15f);
			void Stop() { isPlaying_ = false; }

			/**
			 * レイヤーを流し始める (ループしない 1 回だけ)
			 *
			 * maskRootBone の骨とその子孫のローカルの姿勢を、このクリップの姿勢で上書きする。
			 * 重みは始めの blendSec で 0 → 1、クリップの終わりの blendSec で 1 → 0 (smoothstep)。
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

			/**
			 * 土台 (とそのクロスフェード) とレイヤーをローカルの姿勢で混ぜる
			 * @param bones         骨の配列
			 * @param fromWeight    クロスフェードの切替元の重み (0 = 切替元を使わない)
			 * @param layerWeight   レイヤーの重み (0 = レイヤーを使わない)
			 * @param outPose       混ぜたあとのローカルの姿勢
			 * @return 土台の姿勢が取れたら true
			 */
			bool BuildLocalPose(const std::vector<aq::res::BoneData>& bones, float fromWeight, float layerWeight,
			                    aq::graphics::LocalPose& outPose);

		};


		class AnimationSystem : public aq::ecs::SystemBase
		{
		public:
			void Update() override;
		};
	}
}
