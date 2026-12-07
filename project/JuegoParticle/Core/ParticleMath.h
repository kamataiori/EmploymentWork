#pragma once

// ===============================================
// ParticleCore 専用の最小数学型
//
// エンジン側の Vector3 等は DirectXMath に依存しているため、
// Core はここで定義した型だけを使う。
// エンジンとの変換はホスト側（アダプタ）で行う。
// ===============================================
#include <cmath>

namespace jparticle {

struct Vec3 {
	float x = 0.0f;
	float y = 0.0f;
	float z = 0.0f;
};

struct Vec4 {
	float x = 0.0f;
	float y = 0.0f;
	float z = 0.0f;
	float w = 0.0f;
};

inline Vec3 operator+(const Vec3& a, const Vec3& b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
inline Vec3 operator-(const Vec3& a, const Vec3& b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
inline Vec3 operator*(const Vec3& a, float s) { return { a.x * s, a.y * s, a.z * s }; }
inline Vec3& operator+=(Vec3& a, const Vec3& b) { a.x += b.x; a.y += b.y; a.z += b.z; return a; }

inline float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

inline Vec3 Cross(const Vec3& a, const Vec3& b)
{
	return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}

inline float Length(const Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

// 長さ 0 のときは fallback を返す
inline Vec3 Normalize(const Vec3& v, const Vec3& fallback)
{
	const float len = Length(v);
	return len > 0.0f ? v * (1.0f / len) : fallback;
}

inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kDegToRad = kPi / 180.0f;

// オイラー角（ラジアン）で回す。エンジンの MakeAffineMatrix と同じく X → Y → Z の順に適用する
inline Vec3 RotateEuler(const Vec3& v, const Vec3& rotate)
{
	Vec3 r = v;
	if (rotate.x != 0.0f) {
		const float c = std::cos(rotate.x), s = std::sin(rotate.x);
		r = { r.x, r.y * c - r.z * s, r.y * s + r.z * c };
	}
	if (rotate.y != 0.0f) {
		const float c = std::cos(rotate.y), s = std::sin(rotate.y);
		r = { r.x * c + r.z * s, r.y, -r.x * s + r.z * c };
	}
	if (rotate.z != 0.0f) {
		const float c = std::cos(rotate.z), s = std::sin(rotate.z);
		r = { r.x * c - r.y * s, r.x * s + r.y * c, r.z };
	}
	return r;
}

// 単位ベクトル axis のまわりに angle（ラジアン）回す（ロドリゲスの回転公式）
inline Vec3 RotateAroundAxis(const Vec3& v, const Vec3& axis, float angle)
{
	const float c = std::cos(angle);
	const float s = std::sin(angle);
	return v * c + Cross(axis, v) * s + axis * (Dot(axis, v) * (1.0f - c));
}

inline Vec4 operator*(const Vec4& a, float s) { return { a.x * s, a.y * s, a.z * s, a.w * s }; }
// 成分ごとの掛け算（色の乗算）
inline Vec4 Multiply(const Vec4& a, const Vec4& b) { return { a.x * b.x, a.y * b.y, a.z * b.z, a.w * b.w }; }

inline Vec4 Lerp(const Vec4& a, const Vec4& b, float t)
{
	return {
		a.x + (b.x - a.x) * t,
		a.y + (b.y - a.y) * t,
		a.z + (b.z - a.z) * t,
		a.w + (b.w - a.w) * t,
	};
}

// 発生元などの姿勢（回転はオイラー角・ラジアン）
struct Transform {
	Vec3 scale{ 1.0f, 1.0f, 1.0f };
	Vec3 rotate{};
	Vec3 translate{};
};

} // namespace jparticle
