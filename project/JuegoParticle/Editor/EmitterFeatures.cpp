#include "EmitterFeatures.h"

#include <array>

namespace jparticle::editor {

namespace {

// 色ランダムを付けた直後のもう一方の色：今の色をこの割合まで暗くする
constexpr float kColorRandomDarken = 0.5f;

constexpr size_t kFeatureCount = static_cast<size_t>(Feature::Count);

// Feature の並びと同じ順
const std::array<FeatureInfo, kFeatureCount> kFeatureTable = { {
	{ ModuleSection::Motion, "drag", "空気抵抗",
		"速く飛び出して、だんだん遅くなる（爆発・火花・煙の広がり）" },
	{ ModuleSection::Motion, "curl", "カールノイズ",
		"渦を巻きながら流れる（煙・魔法・火の粉・ホタル）" },
	{ ModuleSection::Spawn, "shape", "発生の形",
		"球・円・円すいの形から出して、外向きに飛ばす（爆発・衝撃波の粒・噴射）" },
	{ ModuleSection::Spawn, "distance", "移動距離ごとに発生",
		"エミッタが動いた距離に合わせて出す。速く動いても途切れない（弾・剣の軌跡）" },
	{ ModuleSection::Look, "colorrandom", "色ランダム",
		"粒ごとに2色の間でランダムな色にする（火の粉の色むら・花びら）" },
} };

size_t Index(Feature feature) { return static_cast<size_t>(feature); }

} // namespace

const FeatureInfo& GetFeatureInfo(Feature feature)
{
	return kFeatureTable[Index(feature)];
}

std::vector<Feature> FeaturesIn(ModuleSection section)
{
	std::vector<Feature> result;
	for (size_t i = 0; i < kFeatureCount; ++i) {
		if (kFeatureTable[i].section == section) {
			result.push_back(static_cast<Feature>(i));
		}
	}
	return result;
}

bool IsFeatureEnabled(const EmitterAsset& emitter, Feature feature)
{
	const ParticleUpdateModule& u = emitter.particleUpdate;
	switch (feature) {
	case Feature::Drag:      return u.drag.enabled;
	case Feature::CurlNoise: return u.curlNoise.enabled;
	case Feature::SpawnShape: return emitter.emitterSpawn.shape.enabled;
	case Feature::SpawnByDistance: return emitter.emitterSpawn.byDistance.enabled;
	case Feature::ColorRandom: return emitter.render.colorRandom.enabled;
	case Feature::Count:     break;
	}
	return false;
}

void AddFeature(EmitterAsset& emitter, Feature feature)
{
	ParticleUpdateModule& u = emitter.particleUpdate;
	switch (feature) {
	case Feature::Drag:
		u.drag = {};
		u.drag.enabled = true;
		break;
	case Feature::CurlNoise:
		u.curlNoise = {};
		u.curlNoise.enabled = true;
		break;
	case Feature::SpawnShape:
		emitter.emitterSpawn.shape = {};
		emitter.emitterSpawn.shape.enabled = true;
		break;
	case Feature::SpawnByDistance:
		emitter.emitterSpawn.byDistance = {};
		emitter.emitterSpawn.byDistance.enabled = true;
		break;
	case Feature::ColorRandom: {
		const Vec4& c = emitter.render.color;
		emitter.render.colorRandom.enabled = true;
		emitter.render.colorRandom.otherColor = { c.x * kColorRandomDarken, c.y * kColorRandomDarken, c.z * kColorRandomDarken, c.w };
		break;
	}
	case Feature::Count:
		break;
	}
}

void RemoveFeature(EmitterAsset& emitter, Feature feature)
{
	ParticleUpdateModule& u = emitter.particleUpdate;
	switch (feature) {
	case Feature::Drag:      u.drag = {}; break;
	case Feature::CurlNoise: u.curlNoise = {}; break;
	case Feature::SpawnShape: emitter.emitterSpawn.shape = {}; break;
	case Feature::SpawnByDistance: emitter.emitterSpawn.byDistance = {}; break;
	case Feature::ColorRandom: emitter.render.colorRandom = {}; break;
	case Feature::Count:     break;
	}
}

} // namespace jparticle::editor
