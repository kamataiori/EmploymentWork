#include "CurlNoise.h"

#include <cmath>

namespace jparticle {

namespace {

// ----- 格子点ハッシュ -----
// 各軸に掛ける大きな奇数（軸ごとに違う値にして縞模様を防ぐ）
constexpr uint32_t kHashPrimeX = 0x8da6b343u;
constexpr uint32_t kHashPrimeY = 0xd8163841u;
constexpr uint32_t kHashPrimeZ = 0xcb1ab31fu;
// MurmurHash3 の最終ミックス
constexpr uint32_t kMixMul1 = 0x85ebca6bu;
constexpr uint32_t kMixMul2 = 0xc2b2ae35u;
constexpr uint32_t kMixShift1 = 16u;
constexpr uint32_t kMixShift2 = 13u;

// curl 用の3つのポテンシャルを別物にするための seed のずらし幅
constexpr uint32_t kPotentialSeedStep = 0x68e31da4u;

// curl の大きさをおおむね 1 前後にそろえる係数（実測した平均の大きさの逆数）
constexpr float kCurlNormalize = 0.6f;

// ----- Perlin の補間（5次）：6t^5 - 15t^4 + 10t^3 -----
constexpr float kFadeA = 6.0f;
constexpr float kFadeB = 15.0f;
constexpr float kFadeC = 10.0f;
// その微分：30t^4 - 60t^3 + 30t^2 = 30t^2 (t - 1)^2
constexpr float kFadeDerivative = 30.0f;

// 格子点の勾配（Perlin の 12 方向：立方体の辺の中点）
constexpr int kGradientCount = 12;
constexpr Vec3 kGradients[kGradientCount] = {
	{ 1.0f, 1.0f, 0.0f }, { -1.0f, 1.0f, 0.0f }, { 1.0f, -1.0f, 0.0f }, { -1.0f, -1.0f, 0.0f },
	{ 1.0f, 0.0f, 1.0f }, { -1.0f, 0.0f, 1.0f }, { 1.0f, 0.0f, -1.0f }, { -1.0f, 0.0f, -1.0f },
	{ 0.0f, 1.0f, 1.0f }, { 0.0f, -1.0f, 1.0f }, { 0.0f, 1.0f, -1.0f }, { 0.0f, -1.0f, -1.0f },
};

uint32_t Hash(int x, int y, int z, uint32_t seed)
{
	uint32_t h = seed;
	h ^= static_cast<uint32_t>(x) * kHashPrimeX;
	h ^= static_cast<uint32_t>(y) * kHashPrimeY;
	h ^= static_cast<uint32_t>(z) * kHashPrimeZ;
	h ^= h >> kMixShift1;
	h *= kMixMul1;
	h ^= h >> kMixShift2;
	h *= kMixMul2;
	h ^= h >> kMixShift1;
	return h;
}

const Vec3& CornerGradient(int x, int y, int z, uint32_t seed)
{
	return kGradients[Hash(x, y, z, seed) % kGradientCount];
}

float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

float Fade(float t) { return t * t * t * (t * (t * kFadeA - kFadeB) + kFadeC); }

float FadeDerivative(float t)
{
	const float s = t * (t - 1.0f);
	return kFadeDerivative * s * s;
}

} // namespace

float GradientNoise(const Vec3& p, uint32_t seed, Vec3* gradient)
{
	const float fx = std::floor(p.x);
	const float fy = std::floor(p.y);
	const float fz = std::floor(p.z);
	const int ix = static_cast<int>(fx);
	const int iy = static_cast<int>(fy);
	const int iz = static_cast<int>(fz);
	// セル内の位置（0〜1）
	const float x = p.x - fx;
	const float y = p.y - fy;
	const float z = p.z - fz;

	// 8 隅の勾配（a=000 b=100 c=010 d=001 e=110 f=101 g=011 h=111）
	const Vec3& ga = CornerGradient(ix, iy, iz, seed);
	const Vec3& gb = CornerGradient(ix + 1, iy, iz, seed);
	const Vec3& gc = CornerGradient(ix, iy + 1, iz, seed);
	const Vec3& gd = CornerGradient(ix, iy, iz + 1, seed);
	const Vec3& ge = CornerGradient(ix + 1, iy + 1, iz, seed);
	const Vec3& gf = CornerGradient(ix + 1, iy, iz + 1, seed);
	const Vec3& gg = CornerGradient(ix, iy + 1, iz + 1, seed);
	const Vec3& gh = CornerGradient(ix + 1, iy + 1, iz + 1, seed);

	// 各隅からの相対位置との内積
	const float va = Dot(ga, { x, y, z });
	const float vb = Dot(gb, { x - 1.0f, y, z });
	const float vc = Dot(gc, { x, y - 1.0f, z });
	const float vd = Dot(gd, { x, y, z - 1.0f });
	const float ve = Dot(ge, { x - 1.0f, y - 1.0f, z });
	const float vf = Dot(gf, { x - 1.0f, y, z - 1.0f });
	const float vg = Dot(gg, { x, y - 1.0f, z - 1.0f });
	const float vh = Dot(gh, { x - 1.0f, y - 1.0f, z - 1.0f });

	const float ux = Fade(x);
	const float uy = Fade(y);
	const float uz = Fade(z);

	// 3重線形補間を展開した係数
	const float k0 = va;
	const float k1 = vb - va;
	const float k2 = vc - va;
	const float k3 = vd - va;
	const float k4 = va - vb - vc + ve;
	const float k5 = va - vc - vd + vg;
	const float k6 = va - vb - vd + vf;
	const float k7 = -va + vb + vc - ve + vd - vf - vg + vh;

	const float value = k0 + k1 * ux + k2 * uy + k3 * uz + k4 * ux * uy + k5 * uy * uz + k6 * uz * ux + k7 * ux * uy * uz;

	if (gradient) {
		// 勾配 = 隅の勾配ベクトルの補間 + 補間係数の微分
		auto blend = [&](float a, float b, float c, float d, float e, float f, float g, float h) {
			return a + ux * (b - a) + uy * (c - a) + uz * (d - a) +
				ux * uy * (a - b - c + e) + uy * uz * (a - c - d + g) + uz * ux * (a - b - d + f) +
				ux * uy * uz * (-a + b + c - e + d - f - g + h);
		};
		const float dux = FadeDerivative(x);
		const float duy = FadeDerivative(y);
		const float duz = FadeDerivative(z);
		gradient->x = blend(ga.x, gb.x, gc.x, gd.x, ge.x, gf.x, gg.x, gh.x) + dux * (k1 + k4 * uy + k6 * uz + k7 * uy * uz);
		gradient->y = blend(ga.y, gb.y, gc.y, gd.y, ge.y, gf.y, gg.y, gh.y) + duy * (k2 + k4 * ux + k5 * uz + k7 * ux * uz);
		gradient->z = blend(ga.z, gb.z, gc.z, gd.z, ge.z, gf.z, gg.z, gh.z) + duz * (k3 + k5 * uy + k6 * ux + k7 * ux * uy);
	}
	return value;
}

Vec3 CurlNoise(const Vec3& p, uint32_t seed)
{
	// ポテンシャル Ψ = (n1, n2, n3) の回転：(dn3/dy - dn2/dz, dn1/dz - dn3/dx, dn2/dx - dn1/dy)
	Vec3 g1{};
	Vec3 g2{};
	Vec3 g3{};
	GradientNoise(p, seed, &g1);
	GradientNoise(p, seed + kPotentialSeedStep, &g2);
	GradientNoise(p, seed + kPotentialSeedStep * 2u, &g3);
	return Vec3{ g3.y - g2.z, g1.z - g3.x, g2.x - g1.y } * kCurlNormalize;
}

} // namespace jparticle
