#pragma once
#include "ECS/AlignedStorage.h"
#include "ECS/Entity.h"
#include "Level/LevelId.h"
#include "Util/SimpleJson.h"
#include <cstdint>
#include <functional>
#include <string>
#include <vector>


namespace aq
{
	namespace ecs
	{
		struct ComponentMeta;
		struct FieldEditEvent;
		struct FieldItemRect;
		struct PrefabEditNode;
	}

	namespace level
	{
		class LevelEditModel;
	}
}


namespace editor
{
	class EditorContext;




	/**
	 * インスペクター(選択中のノードの名前とコンポーネントの値)。
	 * モデルは const で読むだけで、値を書くのは自分の編集用の写しだけ。
	 * 確定した変更はコマンドとして積み、モデルへの反映は次のフレームの先頭で行われる
	 */
	class InspectorPanel
	{
	private:
		/** 編集用の写し(コンポーネント 1 つ分) */
		struct ComponentCopy
		{
			std::string             typeName;       // 登録されていない型でも JSON のキーを持つ
			aq::ecs::AlignedStorage data;           // 作れなかった(登録されていない・型消去の関数が無い)ときは空
			std::string             readOnlyText;   // drawEditPtr の無い型: 整形した JSON
		};

		/** 右クリックの Revert の対象のフィールド(エディタ E12a) */
		struct FieldTarget
		{
			uint32_t    nodeId = 0;
			std::string typeName;
			std::string key;
			bool        valid = false;
		};

		/** 開いている操作(Begin を受け取り、Commit / Cancel がまだ) */
		struct OpenEdit
		{
			uint32_t            nodeId = 0;
			std::string         typeName;
			std::string         key;
			aq::util::JsonValue before;   // Begin の値(変更前)

			/** 操作中の値をプレビューのエンティティへ書いたか、書いた先と、そのときのプレビュー(取り消しで書き戻すため) */
			bool                    livePreviewed = false;
			aq::ecs::EntityHandle   previewEntity;
			aq::level::LevelId      previewLevelId;
		};


	private:
		/** 編集用の写しと、作ったときの対象・版番号 */
		std::vector<ComponentCopy> copies_;
		uint32_t                   copiesNodeId_  = 0;
		std::vector<std::string>   copiesPath_;              // 仮想の子の道筋(空なら copiesNodeId_ のノードそのもの。エディタ E12b)
		uint32_t                   copiesVersion_ = 0;
		bool                       copiesValid_   = false;   // false なら次に描くときに作り直す

		/** 参照ノードの解決に失敗した(作り直すまで再試行しない) */
		bool        resolveFailed_ = false;
		std::string resolveError_;

		/**
		 * 参照ノードの override と基準(エディタ E12a / E12b)。写しを作り直すとき(版番号が変わったとき)だけ取る。
		 * 印の判定・元に戻す・コンポーネントの追加と削除と復元の候補に使う。仮想の子では、道筋の先の項目と基準の木のその子のもの
		 */
		aq::util::JsonValue overrides_      = aq::util::JsonValue::MakeObject();   // 根は GetReferenceOverrides、仮想の子は patch の項目(足した子は項目そのもの)
		aq::util::JsonValue baseComponents_ = aq::util::JsonValue::MakeObject();   // 基準の木のその子の components(足した子は空)
		aq::util::JsonValue baseTree_       = aq::util::JsonValue::MakeObject();   // ResolveReferenceBase の木(変換が道筋の段の種類を決めるのに使う)

		/** 仮想の子の状態(エディタ E12b。根は足した子でなく読み取り専用でもない) */
		bool                     targetIsAdded_  = false;   // override で足した子(またはその子孫)
		bool                     targetReadOnly_ = false;   // 同名の兄弟・足した参照の子など
		std::string              readOnlyReason_;
		std::vector<std::string> removedChildren_;          // Removed children に出す名前

		/** Prefab への適用(エディタ E12c)。判定は写しを作り直すときだけ行う(ファイルを読むため) */
		bool        applyCanApply_ = false;
		std::string applyReason_;          // 適用できない理由(ツールチップ)
		std::string applyRealPath_;        // 書く実際のパス

		/** 適用の確認のモーダル(右クリックのメニューで要求し、次の Draw の直下で開く) */
		bool        openApplyConfirm_   = false;
		uint32_t    applyConfirmNodeId_ = 0;
		std::string applyConfirmPath_;

		/**
		 * フィールドの右クリックの Revert(エディタ E12a)。右ボタンを押したフレームに控え、離したフレームに
		 * まだ同じフィールドの矩形の上ならポップアップを開く。控えは離したフレームの終わりと、押し直したときに捨てる
		 */
		FieldTarget pressedField_;   // 押したときに控えたフィールド
		FieldTarget popupField_;     // 開いたポップアップの対象

		/** 開いている操作 */
		std::vector<OpenEdit> openEdits_;

		/** このフレームに drawEditPtr を呼んだノードと型(開いている操作が描かれたかの判定に使う) */
		uint32_t                 drawnNodeId_ = 0;
		std::vector<std::string> drawnTypes_;

		/** 名前の入力 */
		char     nameBuffer_[256] = {};
		uint32_t nameNodeId_      = 0;       // nameBuffer_ の対象(0 = 無し)
		bool     isNameActive_    = false;   // 前のフレームで名前の入力が操作中だったか
		bool     isNameDrawn_     = false;   // このフレームに名前の入力を描いたか


	public:
		/** ウィンドウ名。ドッキング配置は editor_layout.ini にこの名前で保存される */
		static constexpr const char* WINDOW_NAME = "Inspector";


	public:
		/** ウィンドウを描く。Edit 以外では編集モデルを出さない */
		void Draw(EditorContext& context);


	private:
		/** 選択中のノードの中身(名前、参照先、コンポーネント、Add Component) */
		void DrawNode(EditorContext& context, const aq::level::LevelEditModel& model, const aq::ecs::PrefabEditNode& node,
		              const uint32_t nodeId, const std::vector<std::string>& childPath);

		/** 名前の入力。Enter か項目から外れたときに、値が変わっていれば RenameNodeCommand を積む */
		void DrawName(EditorContext& context, const aq::ecs::PrefabEditNode& node, const uint32_t nodeId);

		/** 前のフレームまで入力中だった名前を確定する(入力が描かれなくなった・対象が変わったとき) */
		void FinishNameEdit(EditorContext& context);

		/** コンポーネントごとの見出しと中身 */
		void DrawComponents(EditorContext& context, const aq::ecs::PrefabEditNode& node, const uint32_t nodeId);

		/**
		 * Add Component のボタンと、分類ごとのサブメニュー。
		 * 実体ノードは AddComponentCommand、参照ノードは override の components へ既定値を書く SetOverridesCommand(エディタ E12a)
		 */
		void DrawAddComponent(EditorContext& context, const aq::ecs::PrefabEditNode& node, const uint32_t nodeId);

		/** Add Component に出す型か(実体ノードは持っていない型、参照ノードは解決結果にも removedComponents にも無い型) */
		bool CanAddComponent(const aq::ecs::PrefabEditNode& node, const aq::ecs::TypeInfo& type, const aq::ecs::ComponentMeta& meta) const;

		/** 参照ノードの見出しの右クリック(Revert All。エディタ E12a / Apply to Prefab。エディタ E12c) */
		void DrawReferenceContext(EditorContext& context, const uint32_t nodeId);

		/** 参照ノードのコンポーネントの見出しの右クリック(Revert・Remove Component。エディタ E12a) */
		void DrawReferenceComponentContext(EditorContext& context, const uint32_t nodeId, const std::string& typeName,
		                                   const aq::ecs::ComponentMeta* meta);

		/**
		 * 参照ノードのコンポーネントの override されているフィールドの矩形の左に青い帯を描き、
		 * 矩形の上の右クリックでフィールドの Revert を出す(addedComponents の型は帯だけ。エディタ E12a)
		 */
		void DrawFieldMarks(EditorContext& context, const uint32_t nodeId, const std::string& typeName,
		                    const std::vector<aq::ecs::FieldItemRect>& rects);

		/** Prefab への適用の確認のモーダル。Apply で EditorContext へ要求する(エディタ E12c) */
		void DrawApplyConfirmPopup(EditorContext& context);

		/** 参照ノードの末尾の「Removed components」の折りたたみと Restore(エディタ E12a) */
		void DrawRemovedComponents(EditorContext& context, const uint32_t nodeId);

		/** 参照ノード・仮想の子の末尾の「Removed children」の折りたたみと Restore(エディタ E12b) */
		void DrawRemovedChildren(EditorContext& context, const uint32_t nodeId);

		/** 道筋の先の項目への override の変換(引数は override の JSON・基準の木・道筋) */
		using OverrideEditFn = std::function<bool(aq::util::JsonValue&, const aq::util::JsonValue&, const std::vector<std::string>&)>;

		/** 写しを作ったときの基準の木と道筋で edit を当てる SetOverridesCommand を積む */
		void SubmitOverrideEdit(EditorContext& context, const uint32_t nodeId, const char* commandName, const OverrideEditFn& edit);

		/** 基準(この参照ノードの override を当てる前)に typeName があるか */
		bool IsInBase(const std::string& typeName) const;

		/** 写しをモデルから作り直す(参照ノードは EditorContext の仮想の子の木から、道筋の先の子の値で作る) */
		void RebuildCopies(EditorContext& context, const aq::level::LevelEditModel& model, const aq::ecs::PrefabEditNode& node,
		                   const uint32_t nodeId, const std::vector<std::string>& childPath);

		/**
		 * 1 つのコンポーネントのこのフレームの編集イベントを、控えとコマンドにする。
		 * 確定は実体ノードなら SetFieldCommand、参照ノードなら SetOverridesCommand(エディタ E12a)
		 */
		void HandleEditEvents(EditorContext& context, const uint32_t nodeId, const bool isReference, const std::string& typeName,
		                      std::vector<aq::ecs::FieldEditEvent>& events);

		/** 開いている操作のうち、このフレームに描かれなかったものを捨て、写しも作り直させる(プレビューへ書いた値は書き戻す) */
		void DiscardUndrawnEdits(const EditorContext& context);

		/**
		 * 操作中の値をプレビューのエンティティへ書く(モデルとコマンドには触れない。見た目だけを先に変える)。
		 * Edit のとき・プレビューに対応するエンティティがあり、そのコンポーネントを持つときだけ。
		 * 仮想の子を選んでいるときは、参照ノードの部分木の中の子の道筋でエンティティを引く(LevelEditModel::FindPreviewChildEntity)
		 */
		void ApplyLivePreview(const EditorContext& context, OpenEdit& edit, const aq::util::JsonValue& value) const;

		/** ApplyLivePreview で書いた値を Begin の値へ戻す(プレビューが作り直されていれば何もしない) */
		void RestoreLivePreview(const EditorContext& context, const OpenEdit& edit) const;

		/** 開いている操作の位置(無ければ openEdits_.end()) */
		std::vector<OpenEdit>::iterator FindOpenEdit(const uint32_t nodeId, const std::string& typeName, const std::string& key);
	};
}
