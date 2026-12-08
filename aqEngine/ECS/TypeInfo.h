#pragma once
#include "GroupMask.h"
#include <concepts>
#include <type_traits>
#include <utility>
#include <string_view>


#define TYPE_INFO(T)									\
public:													\
	static constexpr std::string_view GetTypeName()		\
	{													\
		return #T;										\
	}													\
	static constexpr size_t GetTypeHash()				\
	{													\
		auto offsetBasis = 14695981039346656037ULL;		\
		constexpr auto prime = 1099511628211ULL;		\
		for (auto idx : #T)								\
		{												\
			offsetBasis ^= static_cast<size_t>(idx);	\
			offsetBasis *= prime;						\
		}												\
		return offsetBasis;								\
	}													\


namespace aq
{
	namespace ecs
	{

		namespace type
		{
			/**
			 * 指定した型がType情報を持っているか
			 */
			template<typename T>
			struct TypeHash
			{
			private:
				template<typename U>
				static auto Test(int) -> decltype(U::GetTypeHash(), std::true_type());
				template <typename U>
				static auto Test(...) -> decltype(std::false_type());


			public:
				using Type = decltype(Test<T>(0));
			};


			template<typename T>
			constexpr bool GetTypeName = TypeHash<T>::Type::value;
		}


		/**
		 * Type情報
		 */
		class TypeInfo
		{
		public:
			using DestructorFn = void(*)(void*);
			using MoveFn = void(*)(void* dst, void* src);
			using ConstructFn = void(*)(void*);

		private:
			size_t typeHash_;
			size_t size_;
			size_t align_;
			DestructorFn destructor_;
			MoveFn mover_;
			ConstructFn constructor_;
			GroupMask groupBits_ = 0;       // このコンポーネントを走査する System にだけ効くビット
			GroupMask entityGroupBits_ = 0; // このコンポーネントを持つエンティティに自動で付くビット


		private:
			constexpr explicit TypeInfo(const size_t typeHash, const size_t size, const size_t align, DestructorFn destructor, MoveFn mover, ConstructFn constructor,
				const GroupMask groupBits = 0, const GroupMask entityGroupBits = 0)
				: typeHash_(typeHash), size_(size), align_(align), destructor_(destructor), mover_(mover), constructor_(constructor)
				, groupBits_(groupBits), entityGroupBits_(entityGroupBits) {}


		public:
			constexpr TypeInfo() : typeHash_(-1), size_(0), align_(1), destructor_(nullptr), mover_(nullptr), constructor_(nullptr)
			{
			}

			constexpr bool operator==(const TypeInfo& other) const
			{
				return typeHash_ == other.typeHash_;
			}

			constexpr bool operator!=(const TypeInfo& other) const
			{
				return !(*this == other);
			}

			[[nodiscard]] constexpr size_t GetHash() const
			{ 
				return typeHash_;
			}

			[[nodiscard]] constexpr size_t GetSize() const
			{
				return size_;
			}

			[[nodiscard]] constexpr DestructorFn GetDestructor() const
			{
				return destructor_;
			}

			[[nodiscard]] constexpr MoveFn GetMover() const
			{
				return mover_;
			}

			[[nodiscard]] constexpr ConstructFn GetConstructor() const
			{
				return constructor_;
			}

			// 実行時 Archetype 構築経路で生メモリにコンポーネントを placement-new する。
			// ConstructFn は全型で設定されるため、trivial 型でもゼロ初期化されオブジェクト寿命が確定する。
			void Construct(void* p) const
			{
				if (constructor_) constructor_(p);
			}

			/** このコンポーネントを走査する System にだけ効くグループビット(宣言が無ければ 0) */
			[[nodiscard]] constexpr GroupMask GetGroupBits() const
			{
				return groupBits_;
			}

			/** このコンポーネントを持つエンティティに自動で付くグループビット(宣言が無ければ 0) */
			[[nodiscard]] constexpr GroupMask GetEntityGroupBits() const
			{
				return entityGroupBits_;
			}

			[[nodiscard]] constexpr size_t GetAlign() const
			{
				return align_;
			}

			template <class T, typename = std::enable_if_t<type::GetTypeName<T>>>
			static constexpr TypeInfo Create()
			{
				// Chunk の拡張・swap-and-pop は MoveImpl(= T の move コンストラクタ)で要素を移す。
				// move できない型(ユーザー宣言のデストラクタ等で暗黙の move が消えた型。
				// `~T() = default;` もユーザー宣言なので同じ)はコピーコンストラクタへ黙って切り替わり、
				// vector などを深いコピーして数十 ms 止まる。
				// AQ_ECS_STRICT_COMPONENT_MOVE を定義すると、そのような型をビルドで列挙できる。
				// 既定では無効(Transform 系の数学型など、無害な型も引っかかるため。
				// 設計書/アロケーター改良設計.md §0.8)。
#if defined(AQ_ECS_STRICT_COMPONENT_MOVE)
				static_assert(std::is_nothrow_move_constructible_v<T>,
					"コンポーネントが noexcept に move できない。ユーザー宣言のデストラクタを消すか、"
					"move コンストラクタ/代入を noexcept = default で明示すること");
#endif
				return TypeInfo(
					T::GetTypeHash(),
					sizeof(T),
					alignof(T),
					std::is_trivially_destructible_v<T> ? nullptr : &DestroyImpl<T>,
					std::is_trivially_copyable_v<T>     ? nullptr : &MoveImpl<T>,
					&ConstructImpl<T>,  // 構築は常に必須（Chunk は生メモリ、trivial 型も構築して未初期化を防ぐ）
					DeclaredGroupBits<T>(),
					DeclaredEntityGroupBits<T>()
				);
			}

			static constexpr TypeInfo Create(const size_t hash, size_t size)
			{
				return TypeInfo(hash, size, 1, nullptr, nullptr, nullptr);
			}

		private:
			/** コンポーネントの static constexpr GroupBits 宣言(無ければ 0) */
			template <typename T>
			static constexpr GroupMask DeclaredGroupBits()
			{
				if constexpr (requires { { T::GroupBits } -> std::convertible_to<GroupMask>; }) return T::GroupBits;
				else return 0;
			}

			/** コンポーネントの static constexpr EntityGroupBits 宣言(無ければ 0) */
			template <typename T>
			static constexpr GroupMask DeclaredEntityGroupBits()
			{
				if constexpr (requires { { T::EntityGroupBits } -> std::convertible_to<GroupMask>; }) return T::EntityGroupBits;
				else return 0;
			}

			template <typename T>
			static void DestroyImpl(void* p) { static_cast<T*>(p)->~T(); }

			// 既定構築の placement-new（実行時 TypeInfo から構築するため）
			template <typename T>
			static void ConstructImpl(void* p) { new(p) T(); }

			// 非 trivially-copyable な型の move-construct（src は moved-from 状態になる）
			template <typename T>
			static void MoveImpl(void* dst, void* src)
			{
				new(dst) T(std::move(*reinterpret_cast<T*>(src)));
			}
		};
	}
}
