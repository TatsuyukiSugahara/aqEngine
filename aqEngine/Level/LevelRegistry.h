#pragma once
#include "Level/LevelData.h"
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>


namespace aq
{
	namespace level
	{
		// path（または GUID 文字列）を正本に LevelData を解決・キャッシュするレジストリ。
		// ecs::PrefabRegistry と対になる（Prefab は PrefabId キャッシュキーを持つが、Level は当面
		// 正規化パス文字列を直接キーにする）。多重ロードはキャッシュから返す。
		class LevelRegistry
		{
		// ── メンバ変数 ──
		private:
			std::unordered_map<std::string, std::shared_ptr<const LevelData>> cache_;

		// ── メンバ関数 ──
		public:
			static LevelRegistry& Get();

			// path を解決して LevelData を返す。未ロードなら LevelSerializer::Load で読み込みキャッシュする。
			// 失敗時は nullptr。
			std::shared_ptr<const LevelData> Load(std::string_view pathOrId);

			// 構築済み LevelData を文字列キーで登録する（ファイルを介さない動的生成・テスト用）。
			// 既存キーがあればそれを返す（再登録しない）。
			std::shared_ptr<const LevelData> Register(std::string_view key, std::shared_ptr<const LevelData> data);

			// key の登録（キャッシュ）を外す。key は正規化してから引く。無ければ何もしない。
			// エディタのプレビューが前回の in-memory 登録を外すのに使う（エディタ全体設計 7.8 節「5.」）。
			void Unregister(std::string_view key);

			// path（GUID なら解決後のパス）のキャッシュを外す。無ければ何もしない。
			// Unregister との違い: Unregister は in-memory 登録の任意のキーをそのまま正規化して外す。
			// Invalidate はファイルのパスとして Load と同じく GUID を解決してから外す。
			// エディタのファイル操作の後に古いパスで呼ぶ（設計書/エディタ/E13_アセットGUID.md 5.）。
			// 保持者の shared_ptr<const LevelData> の寿命は影響を受けない。
			void Invalidate(std::string_view path);

			// key が登録（キャッシュ）されているか。key は正規化してから引く（検査用）。
			bool IsRegistered(std::string_view key) const;

			// キャッシュを全消去する。
			void Clear();

			// path 正規化（バックスラッシュ→スラッシュ）。大文字小文字は変更しない。
			static std::string Normalize(std::string_view pathOrId);

		private:
			LevelRegistry() = default;
		};
	}
}
