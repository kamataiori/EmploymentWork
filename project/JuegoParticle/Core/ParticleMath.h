#pragma once

// ===============================================
// ParticleCore 専用の最小数学型
//
// エンジン側の Vector3 等は DirectXMath に依存しているため、
// Core はここで定義した型だけを使う。
// エンジンとの変換はホスト側（アダプタ）で行う。
// ===============================================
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

inline Vec4 operator*(const Vec4& a, float s) { return { a.x * s, a.y * s, a.z * s, a.w * s }; }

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
