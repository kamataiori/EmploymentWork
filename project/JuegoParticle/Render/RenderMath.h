#pragma once
#include "../Core/ParticleMath.h"

#include <cmath>

// ===============================================
// 描画用の最小行列演算
// 規約は JuegoEngine の MathFunctions と同じ：
//   ・行ベクトル（v * M）
//   ・ワールド行列は S * R * T の順に掛ける
//   ・回転行列の符号も MakeRotateX/Y/ZMatrix と一致させている
// ===============================================
namespace jparticle {

struct Mat4 {
	float m[4][4]{};
};

inline Mat4 MakeIdentity()
{
	Mat4 r{};
	r.m[0][0] = r.m[1][1] = r.m[2][2] = r.m[3][3] = 1.0f;
	return r;
}

inline Mat4 Multiply(const Mat4& a, const Mat4& b)
{
	Mat4 r{};
	for (int i = 0; i < 4; ++i) {
		for (int j = 0; j < 4; ++j) {
			float sum = 0.0f;
			for (int k = 0; k < 4; ++k) {
				sum += a.m[i][k] * b.m[k][j];
			}
			r.m[i][j] = sum;
		}
	}
	return r;
}

inline Mat4 MakeScale(const Vec3& s)
{
	Mat4 r = MakeIdentity();
	r.m[0][0] = s.x;
	r.m[1][1] = s.y;
	r.m[2][2] = s.z;
	return r;
}

inline Mat4 MakeTranslate(const Vec3& t)
{
	Mat4 r = MakeIdentity();
	r.m[3][0] = t.x;
	r.m[3][1] = t.y;
	r.m[3][2] = t.z;
	return r;
}

inline Mat4 MakeRotateX(float rad)
{
	Mat4 r = MakeIdentity();
	r.m[1][1] = std::cos(rad);
	r.m[1][2] = std::sin(rad);
	r.m[2][1] = -std::sin(rad);
	r.m[2][2] = std::cos(rad);
	return r;
}

inline Mat4 MakeRotateY(float rad)
{
	Mat4 r = MakeIdentity();
	r.m[0][0] = std::cos(rad);
	r.m[0][2] = -std::sin(rad);
	r.m[2][0] = std::sin(rad);
	r.m[2][2] = std::cos(rad);
	return r;
}

inline Mat4 MakeRotateZ(float rad)
{
	Mat4 r = MakeIdentity();
	r.m[0][0] = std::cos(rad);
	r.m[0][1] = std::sin(rad);
	r.m[1][0] = -std::sin(rad);
	r.m[1][1] = std::cos(rad);
	return r;
}

// エンジンの MakeAffineMatrix と同じ（R = X * Y * Z）
inline Mat4 MakeAffine(const Vec3& scale, const Vec3& rotate, const Vec3& translate)
{
	const Mat4 r = Multiply(MakeRotateX(rotate.x), Multiply(MakeRotateY(rotate.y), MakeRotateZ(rotate.z)));
	return Multiply(Multiply(MakeScale(scale), r), MakeTranslate(translate));
}

// 描画するカメラの情報（グラフィックスAPIに依存しない）
struct CameraParams {
	Mat4 viewProjection = MakeIdentity();
	// カメラのワールド行列（スケール 1）。ビルボードの向きに使う
	Mat4 cameraWorld = MakeIdentity();
};

} // namespace jparticle
