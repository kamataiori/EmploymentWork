#pragma once
#include "ParticleMath.h"

#include <vector>

namespace jparticle {

// ===============================================
// 1次元カーブ（NormalizedAge 0〜1 → 倍率）
// ===============================================
struct CurveKey {
	float t = 0.0f; // 0.0〜1.0
	float v = 1.0f; // 値（倍率など）
};

struct Curve1D {
	// 無効時・キー無し時に返す値
	static constexpr float kDefaultValue = 1.0f;

	bool enabled = false;
	std::vector<CurveKey> keys;

	bool IsActive() const { return enabled && !keys.empty(); }

	// キーは t 昇順で並んでいる前提の折れ線補間
	float Evaluate(float t) const
	{
		if (!IsActive()) { return kDefaultValue; }
		if (t <= keys.front().t) { return keys.front().v; }
		if (t >= keys.back().t) { return keys.back().v; }

		for (size_t i = 0; i + 1 < keys.size(); ++i) {
			const CurveKey& k0 = keys[i];
			const CurveKey& k1 = keys[i + 1];
			if (t >= k0.t && t <= k1.t && k1.t > k0.t) {
				const float u = (t - k0.t) / (k1.t - k0.t);
				return k0.v + (k1.v - k0.v) * u;
			}
		}
		return kDefaultValue;
	}
};

// ===============================================
// 色グラデーション（t 0〜1 → RGBA）
// ===============================================
struct ColorKey {
	float t = 0.0f;
	Vec4  color{ 1.0f, 1.0f, 1.0f, 1.0f };
};

struct ColorGradient {
	bool enabled = false;
	std::vector<ColorKey> keys;

	bool IsActive() const { return enabled && !keys.empty(); }

	// 無効時は白を返す。キーは t 昇順で並んでいる前提
	Vec4 Evaluate(float t) const
	{
		const Vec4 kWhite{ 1.0f, 1.0f, 1.0f, 1.0f };
		if (!IsActive()) { return kWhite; }
		if (t <= keys.front().t) { return keys.front().color; }
		if (t >= keys.back().t) { return keys.back().color; }

		for (size_t i = 0; i + 1 < keys.size(); ++i) {
			const ColorKey& k0 = keys[i];
			const ColorKey& k1 = keys[i + 1];
			if (t >= k0.t && t <= k1.t && k1.t > k0.t) {
				const float u = (t - k0.t) / (k1.t - k0.t);
				return Lerp(k0.color, k1.color, u);
			}
		}
		return keys.back().color;
	}
};

} // namespace jparticle
