#pragma once

// ===============================================
// ParticleCore 専用の最小数学型
//
// エンジン側の Vector3 等は DirectXMath に依存しているため、
// Core はここで定義した型だけを使う。
// エンジンとの変換はホスト側（アダプタ）で行う。
// ===============================================
#include <algorithm>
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

// RotateEuler の逆回転（Z → Y → X の順に逆向きへ回す）
inline Vec3 InverseRotateEuler(const Vec3& v, const Vec3& rotate)
{
	return RotateEuler(RotateEuler(RotateEuler(v, { 0.0f, 0.0f, -rotate.z }), { 0.0f, -rotate.y, 0.0f }), { -rotate.x, 0.0f, 0.0f });
}

// ----- 向きから回転角を求める（ゲームから「正面の向き」や行列で渡すため） -----
// cos(Y 回転) がこれより小さいと真上・真下向き（X と Z の回転が区別できない）とみなす
inline constexpr float kEulerGimbalEpsilon = 1.0e-4f;
// 正面と上が平行とみなす外積の長さ
inline constexpr float kParallelEpsilon = 1.0e-5f;

// 回転後の X・Y・Z 軸（正規直交）から、RotateEuler の角度（X → Y → Z の順、ラジアン）を求める。
// 行ベクトルの回転行列では axisX / axisY / axisZ がそれぞれ 0 / 1 / 2 行目にあたる
inline Vec3 EulerFromAxes(const Vec3& axisX, const Vec3& axisY, const Vec3& axisZ)
{
	const float sinY = (std::min)((std::max)(-axisX.z, -1.0f), 1.0f);
	const float y = std::asin(sinY);
	if (std::cos(y) > kEulerGimbalEpsilon) {
		return { std::atan2(axisY.z, axisZ.z), y, std::atan2(axisX.y, axisX.x) };
	}
	// 真上・真下向き：Z の回転を 0 として X の回転にまとめる
	return { std::atan2(axisY.x * sinY, axisY.y), y, 0.0f };
}

// エミッタの正面（+Z）を forward に、上（+Y）をなるべく up に向ける回転角を求める
inline Vec3 EulerFromForward(const Vec3& forward, const Vec3& up = { 0.0f, 1.0f, 0.0f })
{
	const Vec3 f = Normalize(forward, { 0.0f, 0.0f, 1.0f });
	Vec3 right = Cross(up, f);
	if (Length(right) < kParallelEpsilon) {
		// 正面が上と平行（真上・真下を向く）：上の代わりに、X だけ回したときの上を使う
		right = Cross({ 0.0f, 0.0f, f.y > 0.0f ? -1.0f : 1.0f }, f);
	}
	right = Normalize(right, { 1.0f, 0.0f, 0.0f });
	return EulerFromAxes(right, Cross(f, right), f);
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
