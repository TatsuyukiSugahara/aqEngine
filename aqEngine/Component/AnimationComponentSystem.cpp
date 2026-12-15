#include "aq.h"
#include "AnimationComponentSystem.h"
#include "ECS/EntityContext.h"
#include "Util/SimpleJson.h"
#ifdef AQ_DEBUG_IMGUI
#include "ECS/ImGuiFieldVisitor.h"   // fieldwidget::MakeAssetRefDisplay(クリップのパスの表示)
#include <imgui/imgui.h>
#endif


namespace aq
{
	namespace ecs
	{
#ifdef AQ_DEBUG_IMGUI
		namespace
		{
			/**
			 * クリップのパスを GUID の参照に直す(設計書/エディタ/E13_アセットGUID.md 4.)
			 *
			 * `"x.fbx#クリップ"` は `"<guid>#クリップ"` に、`.tka` のパスは `"<guid>"` にする。
			 * 既に GUID の参照か、`#` の前のパスがマニフェストに無ければそのまま返す。
			 */
			std::string ToClipReference(const std::string& path)
			{
				if (path.empty() || aq::res::IsAssetGuidReference(path)) {
					return path;
				}

				const size_t      separator = path.find('#');
				const std::string guid      = aq::res::AssetManifest::FindGuid(std::string_view(path).substr(0, separator));
				if (guid.empty()) {
					return path;
				}
				return (separator == std::string::npos) ? guid : guid + path.substr(separator);
			}
		}
#endif


		namespace
		{
			/**
			 * 0〜1 に切り詰めてから smoothstep で滑らかにする
			 */
			float SmoothStep01(float x)
			{
				const float t = std::clamp(x, 0.0f, 1.0f);
				return t * t * (3.0f - 2.0f * t);
			}


			/**
			 * ローカルの姿勢を混ぜる (dst を src へ weight だけ寄せる)
			 *
			 * 位置・大きさは線形補間、回転は最短の向きの球面補間。
			 * weight が 0 以下なら dst のまま、1 以上なら src をそのまま写す (端で式の誤差を出さない)。
			 * @param dst    混ぜられる姿勢 (結果もここへ)
			 * @param src    寄せる先の姿勢
			 * @param weight src の重み (0〜1)
			 * @param mask   nullptr でなければ、要素が 0 でない骨だけ混ぜる
			 */
			void BlendLocalPose(aq::graphics::LocalPose& dst, const aq::graphics::LocalPose& src, float weight,
			                    const std::vector<uint8_t>* mask)
			{
				if (weight <= 0.0f) return;

				const uint32_t boneCount = static_cast<uint32_t>(std::min(dst.size(), src.size()));
				for (uint32_t boneNo = 0; boneNo < boneCount; ++boneNo) {
					if (mask && (boneNo >= mask->size() || (*mask)[boneNo] == 0)) continue;

					if (weight >= 1.0f) {
						dst[boneNo] = src[boneNo];
						continue;
					}

					aq::graphics::BoneLocalPose&       a = dst[boneNo];
					const aq::graphics::BoneLocalPose& b = src[boneNo];
					a.translation.x += (b.translation.x - a.translation.x) * weight;
					a.translation.y += (b.translation.y - a.translation.y) * weight;
					a.translation.z += (b.translation.z - a.translation.z) * weight;
					a.scale.x       += (b.scale.x - a.scale.x) * weight;
					a.scale.y       += (b.scale.y - a.scale.y) * weight;
					a.scale.z       += (b.scale.z - a.scale.z) * weight;

					DirectX::XMVECTOR q0 = DirectX::XMQuaternionNormalize(DirectX::XMLoadFloat4(&a.rotation.vector));
					DirectX::XMVECTOR q1 = DirectX::XMQuaternionNormalize(DirectX::XMLoadFloat4(&b.rotation.vector));
					if (DirectX::XMVectorGetX(DirectX::XMVector4Dot(q0, q1)) < 0.0f) {
						q1 = DirectX::XMVectorNegate(q1);
					}
					DirectX::XMStoreFloat4(&a.rotation.vector,
						DirectX::XMQuaternionNormalize(DirectX::XMQuaternionSlerp(q0, q1, weight)));
					a.hasKey = a.hasKey || b.hasKey;
				}
			}


			/**
			 * 覚えた姿勢が今の骨と合うか (覚えたときの骨の配列・数と、姿勢の骨の数を比べる)
			 */
			bool IsPoseForBones(const aq::graphics::LocalPose& pose, const void* poseBones, uint32_t poseBoneCount,
			                    const std::vector<aq::res::BoneData>& bones)
			{
				const uint32_t boneCount = static_cast<uint32_t>(bones.size());
				return poseBones == &bones && poseBoneCount == boneCount && static_cast<uint32_t>(pose.size()) == boneCount;
			}


			/**
			 * マスクの和を取る (dst の要素に src の要素を足す。数が違えば何もしない)
			 */
			void MergeMask(std::vector<uint8_t>& dst, const std::vector<uint8_t>& src)
			{
				if (dst.size() != src.size()) return;

				const uint32_t boneCount = static_cast<uint32_t>(dst.size());
				for (uint32_t boneNo = 0; boneNo < boneCount; ++boneNo) {
					if (src[boneNo] != 0) dst[boneNo] = 1;
				}
			}
		}


		AnimationComponent::AnimationComponent()
			: currentHashKey_(0)
			, currentTime_(0.0f)
			, playSpeed_(1.0f)
			, isPlaying_(false)
			, isLooping_(true)
			, blendFromHashKey_(0)
			, blendFromTime_(0.0f)
			, blendRemaining_(0.0f)
			, blendDuration_(0.0f)
			, blendFromPoseBones_(nullptr)
			, blendFromPoseBoneCount_(0)
			, blendFromUsePose_(false)
			, layerHashKey_(0)
			, layerTime_(0.0f)
			, layerElapsed_(0.0f)
			, layerBlendSec_(0.0f)
			, layerWeight_(0.0f)
			, layerStopRemaining_(0.0f)
			, layerStopDuration_(0.0f)
			, layerStopFromWeight_(0.0f)
			, layerMaskBones_(nullptr)
			, layerMaskBoneCount_(0)
			, layerMaskFound_(false)
			, layerFromPoseBones_(nullptr)
			, layerFromPoseBoneCount_(0)
			, layerFromRemaining_(0.0f)
			, layerFromDuration_(0.0f)
			, layerFromWeight_(0.0f)
			, layerFromMaskPending_(false)
			, lastPoseBones_(nullptr)
			, lastPoseBoneCount_(0)
		{
		}


		void AnimationComponent::AddAnimation(uint32_t nameHash, const char* path)
		{
			AnimationSlot slot;
			slot.path          = path ? path : "";
			slot.loadRequested = false;
			slots_.emplace(nameHash, std::move(slot));
		}


		void AnimationComponent::AddAnimation(const char* name, const char* path)
		{
			const uint32_t nameHash = aqHash32(name ? name : "");
			AnimationSlot slot;
			slot.name          = name ? name : "";
			slot.path          = path ? path : "";
			slot.loadRequested = false;
			slots_[nameHash]   = std::move(slot);   // 同名は上書き
		}


		void AnimationComponent::SerializeTo(util::JsonValue& out) const
		{
			out = util::JsonValue::MakeObject();
			out.Set("playSpeed", util::JsonValue(static_cast<double>(playSpeed_)));

			util::JsonValue clips = util::JsonValue::MakeArray();
			for (const auto& kv : slots_)
			{
				util::JsonValue c = util::JsonValue::MakeObject();
				c.Set("name", util::JsonValue(kv.second.name));
				c.Set("path", util::JsonValue(kv.second.path));
				clips.PushBack(std::move(c));
			}
			out.Set("clips", std::move(clips));

			// 再生中クリップ名を保存 (ロード時に自動再生させる)
			if (isPlaying_ && currentHashKey_ != 0)
			{
				const auto it = slots_.find(currentHashKey_);
				if (it != slots_.end() && !it->second.name.empty())
					out.Set("current", util::JsonValue(it->second.name));
			}
		}


		void AnimationComponent::DeserializeFrom(const util::JsonValue& in)
		{
			if (in.Contains("playSpeed")) playSpeed_ = in["playSpeed"].AsFloat(playSpeed_);

			// clips があるときだけ作り直す（疎な JSON で既存のクリップを消さない。エディタ全体設計 6.4 節 0）
			if (in.Contains("clips"))
			{
				slots_.clear();
				const util::JsonValue& clips = in["clips"];
				for (size_t i = 0; i < clips.Size(); ++i)
				{
					const util::JsonValue& c = clips[i];
					AddAnimation(c["name"].AsString().c_str(), c["path"].AsString().c_str());
				}
			}

			// 保存された再生中クリップをループ再生する
			if (in.Contains("current"))
			{
				const std::string cur = in["current"].AsString();
				if (!cur.empty()) Play(aqHash32(cur.c_str()), true);
			}
		}


#ifdef AQ_DEBUG_IMGUI
		void AnimationComponent::DrawInspectorImGui(const std::string& fbxModelPath)
		{
			ImGui::DragFloat("Play Speed", &playSpeed_, 0.01f, 0.0f, 10.0f);

			// --- FBX 内クリップの候補表示 (SkeletalMesh のモデルが .fbx のとき) ---
			// model が GUID でも判定できるよう、マニフェストのパスへ直してから拡張子を見る (設計書/エディタ/E13_アセットGUID.md 2.)。
			// 足すクリップのパスは元の model の文字列 + "#クリップ名" を ToClipReference で GUID の参照に直したもの
			// (model が GUID ならそのまま "<guid>#クリップ名"、パスでもマニフェストにあれば "<guid>#クリップ名")。
			const std::string resolvedModelPath = aq::res::ResolveAssetReference(fbxModelPath);
			// 拡張子を大文字小文字問わず判定 (ASCII 前提で |32 して小文字化)。
			bool isFbx = false;
			if (resolvedModelPath.size() >= 4)
			{
				const char* e = resolvedModelPath.c_str() + resolvedModelPath.size() - 4;
				isFbx = e[0] == '.' && (e[1] | 32) == 'f' && (e[2] | 32) == 'b' && (e[3] | 32) == 'x';
			}
			if (isFbx)
			{
				if (resolvedModelPath != clipListModel_)   // モデルが変わった時だけ再列挙 (キャッシュ)
				{
					clipListModel_ = resolvedModelPath;
					aq::res::GetFbxAnimationClipNames(resolvedModelPath, clipList_);
				}

				ImGui::Separator();
				ImGui::TextUnformatted("FBX clips:");
				for (const std::string& clip : clipList_)
				{
					const uint32_t h      = aqHash32(clip.c_str());
					const bool     exists = slots_.find(h) != slots_.end();
					ImGui::PushID(clip.c_str());
					if (ImGui::SmallButton(exists ? "added" : "add"))
					{
						if (!exists) AddAnimation(clip.c_str(), ToClipReference(fbxModelPath + "#" + clip).c_str());
					}
					ImGui::SameLine();
					if (ImGui::SmallButton("play"))   // 未登録なら登録してから再生
					{
						if (!exists) AddAnimation(clip.c_str(), ToClipReference(fbxModelPath + "#" + clip).c_str());
						Play(h, true);
					}
					ImGui::SameLine();
					ImGui::TextUnformatted(clip.c_str());
					ImGui::PopID();
				}
				if (clipList_.empty())
					ImGui::TextDisabled("(no animations in this FBX)");
			}

			// --- 登録済みクリップ一覧 ---
			ImGui::Separator();
			uint32_t removeKey = 0;
			bool     doRemove  = false;
			for (auto& kv : slots_)
			{
				ImGui::PushID(static_cast<int>(kv.first));
				const bool  playing = (kv.first == currentHashKey_ && isPlaying_);
				const char* label   = kv.second.name.empty() ? "(no name)" : kv.second.name.c_str();
				if (ImGui::SmallButton(playing ? "stop" : "play"))
				{
					if (playing) Stop(); else Play(kv.first, true);
				}
				ImGui::SameLine();
				ImGui::TextUnformatted(label);
				ImGui::SameLine();

				// 表示は解決したパス(GUID ならツールチップに GUID、無い GUID は赤で Missing)。
				// 確定した入力は GUID の参照に直せれば直す。表示のまま Enter しても値は変えない(Missing の表示を値にしないため)
				const fieldwidget::AssetRefDisplay display = fieldwidget::MakeAssetRefDisplay(kv.second.path);
				char buf[512];
				// snprintf は切り詰めても必ず NUL 終端する。
				snprintf(buf, sizeof(buf), "%s", display.text.c_str());
				ImGui::SetNextItemWidth(220.0f);
				if (display.missing) ImGui::PushStyleColor(ImGuiCol_Text, fieldwidget::MissingAssetColor());
				const bool committed = ImGui::InputText("##path", buf, sizeof(buf), ImGuiInputTextFlags_EnterReturnsTrue);
				if (display.missing) ImGui::PopStyleColor();
				if (display.isGuid && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
					ImGui::SetTooltip("GUID: %s", kv.second.path.c_str());
				if (committed && display.text != buf)
				{
					kv.second.path          = ToClipReference(buf);
					kv.second.loadRequested = false;   // 次 Update で再ロード
				}
				ImGui::SameLine();
				if (ImGui::SmallButton("x")) { removeKey = kv.first; doRemove = true; }
				ImGui::PopID();
			}
			if (doRemove) slots_.erase(removeKey);

			// --- 手動追加 (パス直接入力) ---
			static char newName[64] = "";
			static char newPath[512] = "";
			ImGui::Separator();
			ImGui::InputText("name##add", newName, sizeof(newName));
			ImGui::InputText("path##add", newPath, sizeof(newPath));
			if (ImGui::Button("+ Add Clip") && newName[0] != '\0')
			{
				AddAnimation(newName, ToClipReference(newPath).c_str());
				newName[0] = '\0';
				newPath[0] = '\0';
			}
		}
#endif


		void AnimationComponent::Play(uint32_t nameHash, bool looping, float blendSec)
		{
			auto it = slots_.find(nameHash);
			if (it == slots_.end()) return;

			// 別クリップからの切替なら、切替元のクリップを凍結した時刻で混ぜられる
			// (覚えた土台の姿勢が使えないときのフォールバック。再生停止後の最終フレームからも同様)
			const bool canBlendFromClip = blendSec > 0.0f && currentHashKey_ != 0 && currentHashKey_ != nameHash
			                              && slots_.find(currentHashKey_) != slots_.end();

			// 直前に表示した土台の姿勢を凍結して切替元にする (同じクリップの流し直し・クロスフェードの途中も)。
			// 骨が今と合うかは Update で使う前に確かめる
			bool canBlendFromPose = blendSec > 0.0f && lastPoseBones_ != nullptr
			                        && static_cast<uint32_t>(lastBasePose_.size()) == lastPoseBoneCount_;

			if (canBlendFromPose)
			{
				blendFromPose_          = lastBasePose_;
				blendFromPoseBones_     = lastPoseBones_;
				blendFromPoseBoneCount_ = lastPoseBoneCount_;
				blendFromUsePose_       = true;
				blendFromHashKey_       = canBlendFromClip ? currentHashKey_ : 0;
				blendFromTime_          = currentTime_;
				blendRemaining_         = blendSec;
				blendDuration_          = blendSec;
			}
			else if (canBlendFromClip)
			{
				blendFromUsePose_ = false;
				blendFromHashKey_ = currentHashKey_;
				blendFromTime_    = currentTime_;
				blendRemaining_   = blendSec;
				blendDuration_    = blendSec;
			}

			currentHashKey_ = nameHash;
			isLooping_      = looping;
			isPlaying_      = true;
			currentTime_    = 0.0f;
		}


		void AnimationComponent::PlayLayer(uint32_t nameHash, const char* maskRootBone, float blendSec, float startTime)
		{
			if (slots_.find(nameHash) == slots_.end()) return;

			// レイヤーの最中か、レイヤーの切替元の補間の最中なら、直前の表示の姿勢を凍結して切替元にする。
			// 寄せる骨は、古いマスク・補間中の layerFromMask_・新しいマスクの和。
			// 新しいマスクは骨が決まる Update で作るので、最初の Update で和に入れる (layerFromMaskPending_)
			const float blend          = std::max(blendSec, 0.0f);
			const bool  isLayerOn      = layerHashKey_ != 0 && layerWeight_ > 0.0f;
			const bool  isLayerFromOn  = layerFromRemaining_ > 0.0f;
			bool        useLayerFrom   = blend > 0.0f && (isLayerOn || isLayerFromOn) && lastPoseBones_ != nullptr
			                             && static_cast<uint32_t>(lastFinalPose_.size()) == lastPoseBoneCount_;

			if (useLayerFrom) {
				std::vector<uint8_t> mask(lastPoseBoneCount_, 0);
				if (isLayerFromOn && layerFromPoseBones_ == lastPoseBones_) {
					MergeMask(mask, layerFromMask_);
				}
				if (isLayerOn && layerMaskFound_ && layerMaskBones_ == lastPoseBones_) {
					MergeMask(mask, layerMask_);
				}
				layerFromMask_.swap(mask);
				layerFromPose_          = lastFinalPose_;
				layerFromPoseBones_     = lastPoseBones_;
				layerFromPoseBoneCount_ = lastPoseBoneCount_;
				layerFromRemaining_     = blend;
				layerFromDuration_      = blend;
				layerFromMaskPending_   = true;
			}

			layerHashKey_        = nameHash;
			layerTime_           = std::max(startTime, 0.0f);
			layerElapsed_        = useLayerFrom ? blend : 0.0f;   // 切替元から移るときはフェードインしない
			layerBlendSec_       = blend;
			layerWeight_         = 0.0f;
			layerStopRemaining_  = 0.0f;
			layerStopDuration_   = 0.0f;
			layerStopFromWeight_ = 0.0f;
			layerMaskRootName_   = maskRootBone ? maskRootBone : "";
		}


		void AnimationComponent::StopLayer(float blendSec)
		{
			if (layerHashKey_ == 0) return;

			// 即座に止めるか、まだ一度も混ぜていなければ、そのまま止める
			if (blendSec <= 0.0f || layerWeight_ <= 0.0f) {
				layerHashKey_       = 0;
				layerWeight_        = 0.0f;
				layerStopRemaining_ = 0.0f;
				return;
			}

			layerStopFromWeight_ = layerWeight_;
			layerStopRemaining_  = blendSec;
			layerStopDuration_   = blendSec;
		}


		void AnimationComponent::RequestLoad(AnimationSlot& slot)
		{
			if (slot.loadRequested || slot.path.empty()) return;

			slot.resource      = aq::res::ResourceManager::Get().Load<aq::res::AnimationResource>(slot.path.c_str());
			slot.clip.Initialize(slot.resource);
			slot.loadRequested = true;
		}


		void AnimationComponent::UpdateLayerMask(const std::vector<aq::res::BoneData>& bones)
		{
			const uint32_t boneCount = static_cast<uint32_t>(bones.size());
			if (layerMaskBones_ == &bones && layerMaskBoneCount_ == boneCount && layerMaskBuiltRoot_ == layerMaskRootName_) {
				return;
			}

			layerMaskBones_     = &bones;
			layerMaskBoneCount_ = boneCount;
			layerMaskBuiltRoot_ = layerMaskRootName_;
			layerMaskFound_     = false;
			layerMask_.assign(boneCount, 0);

			uint32_t rootNo = boneCount;
			for (uint32_t boneNo = 0; boneNo < boneCount; ++boneNo) {
				if (bones[boneNo].name == layerMaskRootName_) {
					rootNo = boneNo;
					break;
				}
			}
			if (rootNo >= boneCount) {
				// 作り直すときだけ通るので、同じ骨・同じ名前ではログは 1 回
				EnginePrintf("[AnimationComponent] レイヤーのマスクの根の骨 \"%s\" が見つかりません\n", layerMaskRootName_.c_str());
				return;
			}

			// 根とその子孫 (親が子より前に並んでいる前提)
			layerMaskFound_   = true;
			layerMask_[rootNo] = 1;
			for (uint32_t boneNo = rootNo + 1; boneNo < boneCount; ++boneNo) {
				const int32_t parentNo = bones[boneNo].parentIndex;
				if (parentNo >= 0 && static_cast<uint32_t>(parentNo) < boneNo && layerMask_[static_cast<uint32_t>(parentNo)] != 0) {
					layerMask_[boneNo] = 1;
				}
			}
		}


		float AnimationComponent::AdvanceLayer(float deltaTime)
		{
			layerWeight_ = 0.0f;
			if (layerHashKey_ == 0) return 0.0f;

			auto it = slots_.find(layerHashKey_);
			if (it == slots_.end() || (it->second.loadRequested && !it->second.clip.IsValid())) {
				layerHashKey_       = 0;
				layerStopRemaining_ = 0.0f;
				return 0.0f;
			}
			RequestLoad(it->second);
			if (!it->second.clip.IsLoaded()) return 0.0f;   // 読み込みを待つ (時刻は進めない)

			const float step = deltaTime * playSpeed_;
			layerTime_    += step;
			layerElapsed_ += step;

			// クリップの終わりで止まる (ループしない)
			const float duration = it->second.clip.GetDuration();
			if (layerTime_ >= duration) {
				layerHashKey_       = 0;
				layerStopRemaining_ = 0.0f;
				return 0.0f;
			}

			// 始めの blendSec で 0 → 1、終わりの blendSec で 1 → 0
			const float fadeIn  = (layerBlendSec_ > 0.0f) ? layerElapsed_ / layerBlendSec_ : 1.0f;
			const float fadeOut = (layerBlendSec_ > 0.0f) ? (duration - layerTime_) / layerBlendSec_ : 1.0f;
			float weight = SmoothStep01(std::min(fadeIn, fadeOut));

			// StopLayer: 呼んだときの重みから 0 へ
			if (layerStopRemaining_ > 0.0f) {
				layerStopRemaining_ -= step;
				if (layerStopRemaining_ <= 0.0f) {
					layerHashKey_       = 0;
					layerStopRemaining_ = 0.0f;
					return 0.0f;
				}
				weight = std::min(weight, layerStopFromWeight_ * SmoothStep01(layerStopRemaining_ / layerStopDuration_));
			}

			layerWeight_ = weight;
			return weight;
		}


		float AnimationComponent::AdvanceBlendFrom(float deltaTime, const std::vector<aq::res::BoneData>& bones)
		{
			if (blendRemaining_ <= 0.0f) return 0.0f;

			// 凍結した土台の姿勢の骨が今と違えば、切替元のクリップを凍結した時刻で混ぜる方へ戻る
			if (blendFromUsePose_ && !IsPoseForBones(blendFromPose_, blendFromPoseBones_, blendFromPoseBoneCount_, bones)) {
				blendFromUsePose_ = false;
			}

			// 切替元の重み (線形に 1 → 0)
			float fromWeight = 0.0f;
			blendRemaining_ -= deltaTime;
			if (blendRemaining_ > 0.0f) {
				bool isFromReady = blendFromUsePose_;
				if (!isFromReady) {
					auto fromIt = slots_.find(blendFromHashKey_);
					isFromReady = fromIt != slots_.end() && fromIt->second.clip.IsLoaded();
				}
				if (isFromReady) {
					fromWeight = blendRemaining_ / blendDuration_;
				}
			}
			if (blendRemaining_ <= 0.0f) {
				blendFromHashKey_ = 0;
				blendFromUsePose_ = false;
			}
			return fromWeight;
		}


		float AnimationComponent::AdvanceLayerFrom(float deltaTime, const std::vector<aq::res::BoneData>& bones)
		{
			layerFromWeight_ = 0.0f;
			if (layerFromRemaining_ <= 0.0f) return 0.0f;

			// 凍結した表示の姿勢の骨が今と違えば捨てる
			if (!IsPoseForBones(layerFromPose_, layerFromPoseBones_, layerFromPoseBoneCount_, bones)
			    || static_cast<uint32_t>(layerFromMask_.size()) != layerFromPoseBoneCount_) {
				layerFromRemaining_   = 0.0f;
				layerFromMaskPending_ = false;
				return 0.0f;
			}

			// 新しいレイヤーのマスク (PlayLayer の根) を和に入れる
			if (layerFromMaskPending_) {
				UpdateLayerMask(bones);
				if (layerMaskFound_) {
					MergeMask(layerFromMask_, layerMask_);
				}
				layerFromMaskPending_ = false;
			}

			// g (線形に 1 → 0)。レイヤーが終わっても・StopLayer で抜けても続ける
			layerFromRemaining_ -= deltaTime;
			if (layerFromRemaining_ <= 0.0f) {
				layerFromRemaining_ = 0.0f;
				return 0.0f;
			}
			layerFromWeight_ = layerFromRemaining_ / layerFromDuration_;
			return layerFromWeight_;
		}


		bool AnimationComponent::ComposeLocalPose(float deltaTime, const std::vector<aq::res::BoneData>& bones,
		                                          aq::graphics::LocalPose& outPose, aq::graphics::LocalPose& outBasePose)
		{
			auto it = slots_.find(currentHashKey_);
			if (it == slots_.end()) return false;
			RequestLoad(it->second);
			if (!it->second.clip.IsLoaded()) return false;

			if (isPlaying_) {
				currentTime_ += deltaTime * playSpeed_;
				const float duration = it->second.clip.GetDuration();
				if (duration > 0.0f) {
					if (isLooping_) {
						while (currentTime_ >= duration) currentTime_ -= duration;
					} else {
						if (currentTime_ >= duration) {
							currentTime_ = duration;
							isPlaying_   = false;
						}
					}
				}
			}

			// レイヤーの時刻と重み
			const float layerWeight = AdvanceLayer(deltaTime);

			// クロスフェードの切替元の重み
			const float fromWeight = AdvanceBlendFrom(deltaTime, bones);

			// レイヤーの切替元の重み g
			const float layerFromWeight = AdvanceLayerFrom(deltaTime, bones);

			// 混ぜ方はいつもローカルの姿勢 (クロスフェードもレイヤーも)
			return BuildLocalPose(bones, fromWeight, layerWeight, layerFromWeight, outPose, outBasePose);
		}


		bool AnimationComponent::BuildLocalPose(const std::vector<aq::res::BoneData>& bones, float fromWeight, float layerWeight,
		                                        float layerFromWeight, aq::graphics::LocalPose& outPose,
		                                        aq::graphics::LocalPose& outBasePose)
		{
			auto it = slots_.find(currentHashKey_);
			if (it == slots_.end()) return false;
			if (!it->second.clip.SampleLocalPose(currentTime_, bones, outPose)) return false;

			// 土台のクロスフェード: 切替元の凍結した姿勢へ fromWeight だけ寄せる
			if (fromWeight > 0.0f) {
				if (blendFromUsePose_) {
					BlendLocalPose(outPose, blendFromPose_, fromWeight, nullptr);
				} else {
					auto fromIt = slots_.find(blendFromHashKey_);
					aq::graphics::LocalPose fromPose;
					if (fromIt != slots_.end() && fromIt->second.clip.SampleLocalPose(blendFromTime_, bones, fromPose)) {
						BlendLocalPose(outPose, fromPose, fromWeight, nullptr);
					}
				}
			}
			outBasePose = outPose;

			// レイヤー: マスクの骨だけレイヤーのクリップの姿勢へ layerWeight だけ寄せる
			if (layerWeight > 0.0f && layerHashKey_ != 0) {
				UpdateLayerMask(bones);
				auto layerIt = slots_.find(layerHashKey_);
				aq::graphics::LocalPose layerPose;
				if (layerMaskFound_ && layerIt != slots_.end()
				    && layerIt->second.clip.SampleLocalPose(layerTime_, bones, layerPose)) {
					BlendLocalPose(outPose, layerPose, layerWeight, &layerMask_);
				}
			}

			// レイヤーの切替元: 最後に、和のマスクの骨だけ凍結した表示の姿勢へ g だけ寄せる
			// (g = 1 ならレイヤーの重み・土台に関係なく直前の表示と同じ)
			if (layerFromWeight > 0.0f) {
				BlendLocalPose(outPose, layerFromPose_, layerFromWeight, &layerFromMask_);
			}
			return true;
		}


		void AnimationComponent::Update(float deltaTime, SkeletalMeshComponent* skelMeshComp)
		{
			auto it = slots_.find(currentHashKey_);
			if (it == slots_.end()) return;
			AnimationSlot& slot = it->second;

			RequestLoad(slot);

			if (!slot.clip.IsLoaded()) return;
			if (!skelMeshComp || !skelMeshComp->IsCompleted()) return;

			const auto* bones = skelMeshComp->GetSkeletalMesh()->GetBones();
			if (!bones || bones->empty()) return;


			// 混ぜ方はいつもローカルの姿勢 (クロスフェードもレイヤーも)。混ぜてから行列にする
			aq::graphics::LocalPose pose;
			aq::graphics::LocalPose basePose;
			if (!ComposeLocalPose(deltaTime, *bones, pose, basePose)) return;

			auto boneMatrices = std::make_shared<std::vector<aq::math::Matrix4x4>>();
			aq::graphics::AnimationClip::ComposeSkinning(pose, *bones, *boneMatrices);

			// 切り替えの瞬間の切替元にするため、混ぜた姿勢と骨を覚える
			lastBasePose_      = std::move(basePose);
			lastFinalPose_     = std::move(pose);
			lastPoseBones_     = bones;
			lastPoseBoneCount_ = static_cast<uint32_t>(bones->size());


			skelMeshComp->GetSkeletalMesh()->SetBoneMatrices(boneMatrices);
		}


		const aq::graphics::LocalPose* AnimationComponent::GetLastPose(const std::vector<aq::res::BoneData>& bones) const
		{
			if (lastPoseBones_ != &bones) return nullptr;
			if (lastPoseBoneCount_ != static_cast<uint32_t>(bones.size())) return nullptr;
			if (static_cast<uint32_t>(lastFinalPose_.size()) != lastPoseBoneCount_) return nullptr;
			return &lastFinalPose_;
		}


		void AnimationSystem::Update()
		{
			const float deltaTime = aq::Engine::GetDeltaTime();
			aq::ecs::ForeachActive<SkeletalMeshComponent, AnimationComponent>([deltaTime](const aq::ecs::Entity&, SkeletalMeshComponent* skeletalMeshComponent, AnimationComponent* animationComponent)
				{
					animationComponent->Update(deltaTime, skeletalMeshComponent);
				});
		}
	}
}
