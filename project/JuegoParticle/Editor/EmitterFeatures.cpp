#include "EmitterFeatures.h"

#include <array>

namespace jparticle::editor {

namespace {

constexpr size_t kFeatureCount = static_cast<size_t>(Feature::Count);

// Feature の並びと同じ順
const std::array<FeatureInfo, kFeatureCount> kFeatureTable = { {
	{ ModuleSection::Motion, "drag", "空気抵抗",
		"速く飛び出して、だんだん遅くなる（爆発・火花・煙の広がり）" },
	{ ModuleSection::Motion, "curl", "カールノイズ",
		"渦を巻きながら流れる（煙・魔法・火の粉・ホタル）" },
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
	case Feature::Count:     break;
	}
}

} // namespace jparticle::editor
