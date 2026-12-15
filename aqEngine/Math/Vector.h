/**
 * @brief ベクトル
 */
#pragma once
#include <DirectXMath.h>

namespace aq
{
	namespace math
	{
		/**
		 * 2次元ベクトル
		 */
		class Vector2
		{
		public:
			union
			{
				struct { float x, y; };
				float a[2];
			};


		public:
			/** コンストラクタ */
			Vector2() : x(0.0f), y(0.0f) {}
			Vector2(float x, float y) : x(x), y(y) {}
			Vector2(float xy) : x(xy), y(xy) {}

			/** 代入演算子 */
			Vector2& operator=(const Vector2& v)
			{
				x = v.x;
				y = v.y;
				return *this;
			}

			/** 加算 */
			Vector2 operator+(const Vector2& v) const
			{
				return Vector2(x + v.x, y + v.y);
			}
			/** 減算 */
			Vector2 operator-(const Vector2& v) const
			{
				return Vector2(x - v.x, y - v.y);
			}
			/** スカラー倍 */
			Vector2 operator*(float s) const
			{
				return Vector2(x * s, y * s);
			}
			Vector2& operator+=(const Vector2& v)
			{
				x += v.x;
				y += v.y;
				return *this;
			}
			Vector2& operator-=(const Vector2& v)
			{
				x -= v.x;
				y -= v.y;
				return *this;
			}

			/** 一致するか */
			inline bool IsEquals(const Vector2& v, const float value = FLT_EPSILON) const
			{
				if (fabs(x - v.x) >= value) return false;
				if (fabs(y - v.y) >= value) return false;
				return true;
			}
			/** 各要素の設定 */
			inline void Set(float _x, float _y)
			{
				x = _x;
				y = _y;
			}
			inline void Set(const Vector2& v)
			{
				Set(v.x, v.y);
			}
		};




		/*******************************************/


		/**
		 * 3次元ベクトル
		 */
		class Vector3
		{
		public:
			static Vector3 Zero;
			static Vector3 One;
			static Vector3 Up;

		public:
			union
			{
				DirectX::XMFLOAT3 vector;
				float a[3];
				struct { float x, y, z; };
			};


		public:
			operator DirectX::XMVECTOR() const
			{
				return DirectX::XMLoadFloat3(&vector);
			}

			/** コンストラクタ */
			Vector3() : vector(0.0f, 0.0f, 0.0f) {}
			Vector3(float x, float y, float z) : x(x), y(y), z(z) {}
			Vector3(float xyz) : x(xyz), y(xyz), z(xyz) {}

			/** 代入演算子 */
			Vector3& operator=(const Vector3& v)
			{
				vector = v.vector;
				return *this;
			}
			/** 加算 */
			Vector3 operator+(const Vector3& v) const
			{
				return Vector3(x + v.x, y + v.y, z + v.z);
			}
			/** 減算 */
			Vector3 operator-(const Vector3& v) const
			{
				return Vector3(x - v.x, y - v.y, z - v.z);
			}
			/** 乗算 */
			Vector3 operator*(const Vector3& v) const
			{
				return Vector3(x * v.x, y * v.y, z * v.z);
			}
			/** 除算 */
			Vector3 operator/(const Vector3& v) const
			{
				return Vector3(x / v.x, y / v.y, z / v.z);
			}
			/** スカラー倍 */
			Vector3 operator*(float s) const
			{
				return Vector3(x * s, y * s, z * s);
			}
			/** スカラー除算 */
			Vector3 operator/(float s) const
			{
				const float inv = 1.0f / s;
				return Vector3(x * inv, y * inv, z * inv);
			}
			/** 加算代入 */
			Vector3& operator+=(const Vector3& v)
			{
				x += v.x; y += v.y; z += v.z;
				return *this;
			}
			/** 減算代入 */
			Vector3& operator-=(const Vector3& v)
			{
				x -= v.x; y -= v.y; z -= v.z;
				return *this;
			}
			/** スカラー倍代入 */
			Vector3& operator*=(float s)
			{
				x *= s; y *= s; z *= s;
				return *this;
			}
			/** ゼロ判定 */
			inline bool IsZero() const
			{
				return x == 0.0f && y == 0.0f && z == 0.0f;
			}
			/** 一致するか */
			inline bool IsEquals(const Vector3& v, const float value = FLT_EPSILON) const
			{
				if (fabs(x - v.x) >= value) return false;
				if (fabs(y - v.y) >= value) return false;
				if (fabs(z - v.z) >= value) return false;
				return true;
			}
			/** ベクトルの各要素設定 */
			inline void Set(float x, float y, float z)
			{
				vector.x = x;
				vector.y = y;
				vector.z = z;
			}
			inline void Set(float xyz)
			{
				vector.x = xyz;
				vector.y = xyz;
				vector.z = xyz;
			}
			inline void Set(const Vector3& v)
			{
				vector = v.vector;
			}

			/** ベクトル加算 */
			inline void Add(const Vector3& v)
			{
				DirectX::XMVECTOR xv0 = DirectX::XMLoadFloat3(&vector);
				DirectX::XMVECTOR xv1 = DirectX::XMLoadFloat3(&v.vector);
				DirectX::XMVECTOR xvr = DirectX::XMVectorAdd(xv0, xv1);
				DirectX::XMStoreFloat3(&vector, xvr);
			}
			inline void Add(const Vector3& v0, const Vector3& v1)
			{
				DirectX::XMVECTOR xv0 = DirectX::XMLoadFloat3(&v0.vector);
				DirectX::XMVECTOR xv1 = DirectX::XMLoadFloat3(&v1.vector);
				DirectX::XMVECTOR xvr = DirectX::XMVectorAdd(xv0, xv1);
				DirectX::XMStoreFloat3(&vector, xvr);
			}
			/** ベクトル減算 */
			inline void Substract(const Vector3& v)
			{
				DirectX::XMVECTOR xv0 = DirectX::XMLoadFloat3(&vector);
				DirectX::XMVECTOR xv1 = DirectX::XMLoadFloat3(&v.vector);
				DirectX::XMVECTOR xvr = DirectX::XMVectorSubtract(xv0, xv1);
				DirectX::XMStoreFloat3(&vector, xvr);
			}
			inline void Substract(const Vector3& v0, const Vector3& v1)
			{
				DirectX::XMVECTOR xv0 = DirectX::XMLoadFloat3(&v0.vector);
				DirectX::XMVECTOR xv1 = DirectX::XMLoadFloat3(&v1.vector);
				DirectX::XMVECTOR xvr = DirectX::XMVectorSubtract(xv0, xv1);
				DirectX::XMStoreFloat3(&vector, xvr);
			}
			/** 内積 */
			inline float Dot(const Vector3& v) const
			{
				DirectX::XMVECTOR xv0 = DirectX::XMLoadFloat3(&vector);
				DirectX::XMVECTOR xv1 = DirectX::XMLoadFloat3(&v.vector);
				return DirectX::XMVectorGetX(DirectX::XMVector3Dot(xv0, xv1));
			}
			/** 外積 */
			inline void Cross(const Vector3& v)
			{
				DirectX::XMVECTOR xv0 = DirectX::XMLoadFloat3(&vector);
				DirectX::XMVECTOR xv1 = DirectX::XMLoadFloat3(&v.vector);
				DirectX::XMVECTOR xvr = DirectX::XMVector3Cross(xv0, xv1);
				DirectX::XMStoreFloat3(&vector, xvr);
			}
			inline void Cross(const Vector3& v0, const Vector3& v1)
			{
				DirectX::XMVECTOR xv0 = DirectX::XMLoadFloat3(&v0.vector);
				DirectX::XMVECTOR xv1 = DirectX::XMLoadFloat3(&v1.vector);
				DirectX::XMVECTOR xvr = DirectX::XMVector3Cross(xv0, xv1);
				DirectX::XMStoreFloat3(&vector, xvr);
			}
			/** 長さを取得 */
			inline float Length() const
			{
				DirectX::XMVECTOR xv = DirectX::XMLoadFloat3(&vector);
				return DirectX::XMVectorGetX(DirectX::XMVector3Length(xv));
			}
			/** 長さの2乗を取得 */
			inline float LengthSq() const
			{
				DirectX::XMVECTOR xv = DirectX::XMLoadFloat3(&vector);
				return DirectX::XMVectorGetX(DirectX::XMVector3LengthSq(xv));
			}
			/** 拡大縮小 */
			inline void Scale(float s)
			{
				DirectX::XMVECTOR xv = DirectX::XMLoadFloat3(&vector);
				xv = DirectX::XMVectorScale(xv, s);
				DirectX::XMStoreFloat3(&vector, xv);
			}
			/** 正規化 */
			inline void Normalize()
			{
				DirectX::XMVECTOR xv = DirectX::XMLoadFloat3(&vector);
				xv = DirectX::XMVector3Normalize(xv);
				DirectX::XMStoreFloat3(&vector, xv);
			}
			/** 正規化(ゼロベクトルの場合はfalseを返す) */
			inline bool TryNormalize()
			{
				if (LengthSq() <= 0.000001f) {
					return false;
				}
				Normalize();
				return true;
			}
			/** 除算 */
			inline void Div(float d)
			{
				float scale = 1.0f / d;
				Scale(d);
			}
		};




		/*******************************************/


		/**
		 * 4要素のベクトル
		 */
		class Vector4
		{
		public:
			union
			{
				DirectX::XMFLOAT4 vector;
				struct { float x,y,z,w; };
				float a[4];
			};


		public:
			operator DirectX::XMVECTOR() const
			{
				return DirectX::XMLoadFloat4(&vector);
			}
			Vector4& operator=(const Vector4& v)
			{
				vector = v.vector;
				return *this;
			}
			/**	コンストラクタ */
			Vector4() : vector(0.0f, 0.0f, 0.0f, 0.0f) {}
			Vector4(float x, float y, float z, float w) : x(x), y(y), z(z), w(w) {}
			Vector4(float xyzw) : x(xyzw), y(xyzw), z(xyzw), w(xyzw) {}
			Vector4(const Vector4& v) : x(v.x), y(v.y), z(v.z), w(v.w) {}
			/** 加算 */
			Vector4 operator+(const Vector4& v) const
			{
				return Vector4(x + v.x, y + v.y, z + v.z, w + v.w);
			}
			/** 成分ごとの乗算 */
			Vector4 operator*(const Vector4& v) const
			{
				return Vector4(x * v.x, y * v.y, z * v.z, w * v.w);
			}
			/** スカラー倍 */
			Vector4 operator*(float s) const
			{
				return Vector4(x * s, y * s, z * s, w * s);
			}
			/** 設定 */
			void Set(float x, float y, float z, float w)
			{
				this->x = x;
				this->y = y;
				this->z = z;
				this->w = w;
			}
			void Set(float xyzw)
			{
				this->x = xyzw;
				this->y = xyzw;
				this->z = xyzw;
				this->w = xyzw;
			}
			void Set(const Vector4& v)
			{
				*this = v;
			}
			/** 正規化 */
			void Normalize()
			{
				DirectX::XMVECTOR xv = DirectX::XMLoadFloat4(&vector);
				xv = DirectX::XMVector4Normalize(xv);
				DirectX::XMStoreFloat4(&vector, xv);
			}
			/** ベクトル加算 */
			inline void Add(const Vector4& v)
			{
				DirectX::XMVECTOR xv0 = DirectX::XMLoadFloat4(&vector);
				DirectX::XMVECTOR xv1 = DirectX::XMLoadFloat4(&v.vector);
				DirectX::XMVECTOR xvr = DirectX::XMVectorAdd(xv0, xv1);
				DirectX::XMStoreFloat4(&vector, xvr);
			}
			inline void Add(const Vector4& v0, const Vector4& v1)
			{
				DirectX::XMVECTOR xv0 = DirectX::XMLoadFloat4(&v0.vector);
				DirectX::XMVECTOR xv1 = DirectX::XMLoadFloat4(&v1.vector);
				DirectX::XMVECTOR xvr = DirectX::XMVectorAdd(xv0, xv1);
				DirectX::XMStoreFloat4(&vector, xvr);
			}
			/** ベクトル減算 */
			inline void Substract(const Vector4& v)
			{
				DirectX::XMVECTOR xv0 = DirectX::XMLoadFloat4(&vector);
				DirectX::XMVECTOR xv1 = DirectX::XMLoadFloat4(&v.vector);
				DirectX::XMVECTOR xvr = DirectX::XMVectorSubtract(xv0, xv1);
				DirectX::XMStoreFloat4(&vector, xvr);
			}
			inline void Substract(const Vector4& v0, const Vector4& v1)
			{
				DirectX::XMVECTOR xv0 = DirectX::XMLoadFloat4(&v0.vector);
				DirectX::XMVECTOR xv1 = DirectX::XMLoadFloat4(&v1.vector);
				DirectX::XMVECTOR xvr = DirectX::XMVectorSubtract(xv0, xv1);
				DirectX::XMStoreFloat4(&vector, xvr);
			}
			/** 内積 */
			inline float Dot(const Vector4& v) const
			{
				DirectX::XMVECTOR xv0 = DirectX::XMLoadFloat4(&vector);
				DirectX::XMVECTOR xv1 = DirectX::XMLoadFloat4(&v.vector);
				return DirectX::XMVectorGetX(DirectX::XMVector4Dot(xv0, xv1));
			}
			/** 長さを取得 */
			inline float Length()
			{
				DirectX::XMVECTOR xv = DirectX::XMLoadFloat4(&vector);
				return DirectX::XMVectorGetX(DirectX::XMVector4Length(xv));
			}
			/** 長さの2乗を取得 */
			inline float LengthSq()
			{
				DirectX::XMVECTOR xv = DirectX::XMLoadFloat4(&vector);
				return DirectX::XMVectorGetX(DirectX::XMVector4LengthSq(xv));
			}
			/** 拡大縮小 */
			inline void Scale(float scale)
			{
				DirectX::XMVECTOR xv = DirectX::XMLoadFloat4(&vector);
				xv = DirectX::XMVectorScale(xv, scale);
				DirectX::XMStoreFloat4(&vector, xv);
			}
		};




		/*******************************************/


		class Quaternion : public Vector4
		{
		public:
			static Quaternion Identity;


		public:
			Quaternion() {}
			Quaternion(float x, float y, float z, float w) : Vector4(x, y, z, w) {}

			/** 任意軸の回転クォータニオンを作成(axis は正規化済みであること) */
			void SetRotation(const Vector3& axis, float angle)
			{
				float s;
				float halfAngle = angle * 0.5f;
				s = sinf(halfAngle);
				w = cosf(halfAngle);
				x = axis.x * s;
				y = axis.y * s;
				z = axis.z * s;
			}

			void SetEuler(const aq::math::Vector3& rot);

			/** 入力を正規化して最短方向で球面補間し、正規化した回転を返す(t はクランプしない。入力は非ゼロの有限値) */
			static Quaternion Slerp(const Quaternion& from, const Quaternion& to, const float t);

			// world = local * parent の規約に合わせた合成。
			// 正規化済みクォータニオン同士を合成して返す。
			Quaternion operator*(const Quaternion& parent) const
			{
				Quaternion result;
				DirectX::XMStoreFloat4(
					&result.vector,
					DirectX::XMQuaternionNormalize(
						DirectX::XMQuaternionMultiply(
							DirectX::XMLoadFloat4(&vector),
							DirectX::XMLoadFloat4(&parent.vector))));
				return result;
			}
		};




		/*******************************************/


		namespace internal
		{
			template <typename T>
			class Vector2Template
			{
			public:
				union
				{
					struct { T x, y; };
					T a[2];
				};


			public:
				/** コンストラクタ */
				Vector2Template() : x(static_cast<T>(0)), y(static_cast<T>(0)) {}
				Vector2Template(T x, T y) : x(x), y(y) {}
				Vector2Template(T xy) : x(xy), y(xy) {}

				/** 各要素の設定 */
				inline void Set(T _x, T _y)
				{
					x = _x;
					y = _y;
				}
			};
		}




		/*******************************************/

		using Vector2Int32 = internal::Vector2Template<int32_t>;
	}
}
