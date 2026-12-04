#pragma once
#include "EmitterAsset.h"

#include <cstdint>
#include <random>
#include <utility>

namespace jparticle {

// ===============================================
// インスタンスごとに持つ乱数源
// （旧実装は static な乱数エンジンを全エミッタで共有していた）
// ===============================================
class Random {
public:
	explicit Random(uint32_t seed) : engine_(seed) {}

	// [minValue, maxValue] の一様乱数。min/max が逆でも動く
	float Range(float minValue, float maxValue)
	{
		if (maxValue < minValue) { std::swap(minValue, maxValue); }
		if (minValue == maxValue) { return minValue; }
		std::uniform_real_distribution<float> dist(minValue, maxValue);
		return dist(engine_);
	}

	// range.useRandom なら範囲内の乱数、そうでなければ fixedValue を返す
	Vec3 Pick(const RandomRange3& range, const Vec3& fixedValue)
	{
		if (!range.useRandom) { return fixedValue; }
		return {
			Range(range.minValue.x, range.maxValue.x),
			Range(range.minValue.y, range.maxValue.y),
			Range(range.minValue.z, range.maxValue.z),
		};
	}

	float Pick(const RandomRange1& range, float fixedValue)
	{
		return range.useRandom ? Range(range.minValue, range.maxValue) : fixedValue;
	}

	// 子インスタンス用のシードを払い出す
	uint32_t NextSeed() { return static_cast<uint32_t>(engine_()); }

private:
	std::mt19937 engine_;
};

} // namespace jparticle
