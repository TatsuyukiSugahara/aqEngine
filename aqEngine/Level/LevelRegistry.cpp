#include "aq.h"
#include "Level/LevelRegistry.h"
#include "Level/LevelSerializer.h"


namespace aq
{
	namespace level
	{
		LevelRegistry& LevelRegistry::Get()
		{
			static LevelRegistry instance;
			return instance;
		}


		std::string LevelRegistry::Normalize(std::string_view pathOrId)
		{
			std::string s(pathOrId);
			for (char& c : s) if (c == '\\') c = '/';
			return s;
		}


		std::shared_ptr<const LevelData> LevelRegistry::Load(std::string_view pathOrId)
		{
			// GUID ならマニフェストのパスへ直してからキーを作る(キャッシュのキーは解決後のパス。設計書/エディタ/E13_アセットGUID.md 2.)
			const std::string key = Normalize(res::ResolveAssetReference(pathOrId));

			auto it = cache_.find(key);
			if (it != cache_.end()) return it->second;

			std::shared_ptr<const LevelData> data = LevelSerializer::Load(key.c_str());
			if (data) cache_[key] = data;
			return data;
		}


		std::shared_ptr<const LevelData> LevelRegistry::Register(std::string_view key, std::shared_ptr<const LevelData> data)
		{
			const std::string k = Normalize(key);

			auto it = cache_.find(k);
			if (it != cache_.end()) return it->second;

			cache_[k] = data;
			return data;
		}


		void LevelRegistry::Unregister(std::string_view key)
		{
			cache_.erase(Normalize(key));
		}


		void LevelRegistry::Invalidate(std::string_view path)
		{
			// キーは Load と同じく解決後のパス
			cache_.erase(Normalize(res::ResolveAssetReference(path)));
		}


		bool LevelRegistry::IsRegistered(std::string_view key) const
		{
			return cache_.find(Normalize(key)) != cache_.end();
		}


		void LevelRegistry::Clear()
		{
			cache_.clear();
		}
	}
}
