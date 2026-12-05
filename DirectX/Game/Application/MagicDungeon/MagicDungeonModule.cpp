#include "stdafx.h"
#include "MagicDungeonModule.h"
#include "MagicDungeon/Flow/DungeonFlow.h"
#include "ECS/ActorComponentSystem.h"
#include "ECS/ActorSteeringComponentSystem.h"
#include "ECS/CameraSteeringComponentSystem.h"
#include "ECS/SpeedCharacterComponentSystem.h"
#include "ECS/AutoCameraComponentSystem.h"
#include "ECS/CoinComponentSystem.h"
#include "UI/Font/FontAssetCache.h"

namespace app
{
	namespace md
	{
		namespace
		{
			/** 仮の画面が使う日本語フォント(全文字版。AquaDash の ASCII 専用 UI フォントとは別) */
			static const char* UI_FONT_PATH = "Assets/Font/CorporateLogo/atlas.json";

			/** 画面の背景の単色塗りに使う白テクスチャ(1x1) */
			static const char* WHITE_TEXTURE_PATH = "Assets/UI/Textures/white.png";


			/**
			 * AquaDash の System が登録されていたらログに出す。登録されていれば true
			 */
			template <typename TSystem>
			bool IsAquaDashSystemRegistered(const char* name)
			{
				const bool registered = aq::ecs::EntityContext::Get().HasSystem<TSystem>();
				if (registered) {
					aq::StartupMarkf("[md] NG: AquaDash の System が登録されている: %s", name);
				}
				return registered;
			}
		}


		// unique_ptr<DungeonFlow> の破棄に完全型が必要なため、ここで定義する。
		MagicDungeonModule::MagicDungeonModule()
		{
		}


		MagicDungeonModule::~MagicDungeonModule()
		{
		}


		bool MagicDungeonModule::OnInitialize(aq::AppHost& host)
		{
			GameInput::Initialize();

			// 画面のフォントと背景テクスチャの先読み。未ロードの間はテキストが描画されないので、早く始めておく。
			// 状態機械の生成と開始は OnPlayBegin。
			aq::ui::FontAssetCache::Get().Load(UI_FONT_PATH);
			aq::res::ResourceManager::Get().Load<aq::res::GPUResource>(WHITE_TEXTURE_PATH);

			// 標準の描画構成(Shadow + Deferred + PostProcess + Sky)。影・IBL などは既定のまま。
			{
				auto builder = host.BuildStandardPipeline();

				// Build 失敗(nullptr)は黙って続けると全描画が消えるので、初期化失敗として返す。
				if (!host.SetRenderPipeline(builder.Build(aq::Engine::Get().GetRenderWidth(),
				                                          aq::Engine::Get().GetRenderHeight()))) {
					return false;
				}
			}

			return true;
		}


		void MagicDungeonModule::OnPlayBegin()
		{
			// 再生のたびに作り直す。画面の登録とタイトルの表示は DungeonFlow::Initialize。
			flow_ = std::make_unique<DungeonFlow>();
			flow_->Initialize();
		}


		void MagicDungeonModule::OnPlayEnd()
		{
			if (flow_) {
				flow_->Finalize();
				flow_.reset();
			}
		}


		void MagicDungeonModule::OnFinalize()
		{
			if (flow_) {
				flow_->Finalize();
				flow_.reset();
			}
			GameInput::Finalize();
		}


		void MagicDungeonModule::OnUpdate()
		{
			if (flow_) {
				flow_->Update(aq::Engine::GetDeltaTime());
			}
		}


		void MagicDungeonModule::OnRegister()
		{
			// P0 時点ではエンジン標準以外の System は登録しない(固有の System は P1 以降で足す)。
			// AquaDash の System が同じワールドで動かないことを、登録の有無を直接確かめてログに残す
			// (エンジンに登録済み System を列挙する口が無いため、AquaDash の System を 1 つずつ問い合わせる)。
			uint32_t aquaDashCount = 0;
			aquaDashCount += IsAquaDashSystemRegistered<app::ecs::CharacterSteeringSystem>("CharacterSteeringSystem") ? 1 : 0;
			aquaDashCount += IsAquaDashSystemRegistered<app::ecs::ActorStateMachineSystem>("ActorStateMachineSystem") ? 1 : 0;
			aquaDashCount += IsAquaDashSystemRegistered<app::ecs::PlayerInputSystem>("PlayerInputSystem") ? 1 : 0;
			aquaDashCount += IsAquaDashSystemRegistered<app::ecs::SpeedCharacterSystem>("SpeedCharacterSystem") ? 1 : 0;
			aquaDashCount += IsAquaDashSystemRegistered<app::ecs::CoinSystem>("CoinSystem") ? 1 : 0;
			aquaDashCount += IsAquaDashSystemRegistered<app::ecs::CameraSteeringSystem>("CameraSteeringSystem") ? 1 : 0;
			aquaDashCount += IsAquaDashSystemRegistered<app::ecs::AutoCameraSystem>("AutoCameraSystem") ? 1 : 0;
			aquaDashCount += IsAquaDashSystemRegistered<app::ecs::CameraEffectSystem>("CameraEffectSystem") ? 1 : 0;

			aq::StartupMark("[md] 登録した System なし(エンジン標準のみ)");
			aq::StartupMarkf("[md] AquaDash の System の登録数: %u (期待値 0)", aquaDashCount);
		}
	}
}
