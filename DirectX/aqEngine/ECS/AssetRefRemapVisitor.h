#pragma once
#include "Math/Vector.h"
#include "FieldAttr.h"
#include <functional>
#include <string>


namespace aq
{
	namespace ecs
	{
		/**
		 * アセットの参照の書き換え関数
		 *
		 * value(パスか GUID の参照)をその場で書き換え、書き換えたら true を返す。
		 * kind はフィールドの属性のアセットの種類(None で呼ばれることは無い)。
		 */
		using AssetRefRemapFn = std::function<bool(std::string& value, AssetKind kind)>;




		/**
		 * アセットの参照を書き換える Visitor(設計書/エディタ/E13_アセットGUID.md 4. の移行)
		 *
		 * コンポーネントの Reflect<V> を回し、FieldPath かつ attr.asset != None のフィールドだけを
		 * remap に渡す。ほかのフィールド(Field / ReadOnly / asset が None の FieldPath)には触れない。
		 * FieldPath の戻り値は「書き換えた」で、JsonReadVisitor と同じく呼び出し側の副作用
		 * (Decal の SetTexturePath など。写しを経由する値はこれが無いと戻らない)を起こす。
		 */
		struct AssetRefRemapVisitor
		{
			/** 書き換え関数(空なら何もしない) */
			const AssetRefRemapFn& remap;
			/** どれか 1 つでも書き換えたら true */
			bool                   changed = false;


		public:
			explicit AssetRefRemapVisitor(const AssetRefRemapFn& fn)
				: remap(fn)
			{
			}


		public:
			void Field(const char*, float&, const char* = nullptr, const FieldAttr& = {})                {}
			void Field(const char*, int&, const char* = nullptr, const FieldAttr& = {})                  {}
			void Field(const char*, bool&, const char* = nullptr, const FieldAttr& = {})                 {}
			void Field(const char*, aq::math::Vector3&, const char* = nullptr, const FieldAttr& = {})    {}
			void Field(const char*, aq::math::Quaternion&, const char* = nullptr, const FieldAttr& = {}) {}
			/** パス以外の文字列は書き換えない */
			void Field(const char*, std::string&, const char* = nullptr, const FieldAttr& = {})          {}

			/** アセットのパスのフィールドだけを書き換える。書き換えたら true */
			bool FieldPath(const char*, std::string& path, const char* = nullptr, const FieldAttr& attr = {})
			{
				if (attr.asset == AssetKind::None || !remap) return false;
				if (!remap(path, attr.asset)) return false;
				changed = true;
				return true;
			}

			void ReadOnly(const char*, const aq::math::Vector3&)    {}
			void ReadOnly(const char*, const aq::math::Quaternion&) {}
			void ReadOnly(const char*, const char*)                 {}
			void ReadOnly(const char*, int)                         {}
		};
	}
}
