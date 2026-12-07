#include "EmitterFeatures.h"

#include <algorithm>
#include <array>
#include <string>

namespace jparticle::editor {

namespace {

// 色ランダムを付けた直後のもう一方の色：今の色をこの割合まで暗くする
constexpr float kColorRandomDarken = 0.5f;
// 決まった時刻に出す：付けた直後の時刻（3回に分けて出す）
constexpr float kDefaultBurstTimes[] = { 0.0f, 0.3f, 0.6f };
// エミッタ名の前に付く文字（「ゲームに知らせる」の既定タグから外す）
constexpr const char* kEmitterNamePrefix = "NE_";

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
	{ ModuleSection::Motion, "vortex", "渦・引き寄せ",
		"エミッタのまわりを回る / 中心へ吸い込む（竜巻・チャージ・オーラ）" },
	{ ModuleSection::Motion, "floor", "地面で跳ねる",
		"床より下に行かず、当たると跳ね返る（火花・破片・水しぶき）" },
	{ ModuleSection::Lifetime, "subemitters", "サブエミッタ",
		"粒が消えたとき・床に当たったときや、粒についていく形で別の Emitter を出す（花火・着弾後の煙）" },
	{ ModuleSection::Spawn, "bursts", "決まった時刻に出す",
		"0秒・0.3秒・0.6秒のように、指定した時刻に一度に出す（連続爆発・3段階の衝撃）" },
	{ ModuleSection::Spawn, "ratecurve", "時間で発生量を変える",
		"再生してからの時間で出す量を増減する（だんだん激しくなるチャージ・消えていく煙）" },
	{ ModuleSection::Spawn, "prewarm", "最初から満ちた状態",
		"再生した瞬間から、しばらく出し続けた後の状態で始める（その場にある煙・オーラ・焚き火）" },
	{ ModuleSection::Lifetime, "notify", "ゲームに知らせる",
		"粒が生まれた / 消えた / 床に当たったことをゲームに伝える（着地音・効果音・振動）" },
	{ ModuleSection::Look, "ribbon", "帯でつなぐ（トレイル）",
		"粒を生まれた順につないで1本の帯にする（剣の軌跡・弾の尾。「移動距離ごとに発生」と合わせる）" },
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

bool IsFeatureCpuOnly(Feature feature)
{
	return feature == Feature::SubEmitters || feature == Feature::Notify || feature == Feature::Ribbon;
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
	case Feature::Vortex: return u.vortex.enabled;
	case Feature::FloorCollision: return u.floor.enabled;
	case Feature::SubEmitters: return emitter.subEmitters.enabled;
	case Feature::TimedBursts: return emitter.emitterSpawn.bursts.enabled;
	case Feature::SpawnRateCurve: return emitter.emitterSpawn.rateCurve.enabled;
	case Feature::Prewarm: return emitter.emitterSpawn.prewarm.enabled;
	case Feature::Notify: return emitter.notify.enabled;
	case Feature::Ribbon: return emitter.render.ribbon.enabled;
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
	case Feature::Vortex:
		u.vortex = {};
		u.vortex.enabled = true;
		break;
	case Feature::FloorCollision:
		u.floor = {};
		u.floor.enabled = true;
		break;
	case Feature::SubEmitters:
		// 1行だけ用意しておく（出す Emitter は選んでもらう）
		emitter.subEmitters = {};
		emitter.subEmitters.enabled = true;
		emitter.subEmitters.entries.push_back({});
		break;
	case Feature::TimedBursts: {
		// 今の「数」で3回に分けて出す
		TimedBurstsFeature& f = emitter.emitterSpawn.bursts;
		f = {};
		f.enabled = true;
		for (const float time : kDefaultBurstTimes) {
			TimedBurst b;
			b.time = time;
			b.count = emitter.emitterSpawn.count > 0 ? emitter.emitterSpawn.count : TimedBurst::kDefaultCount;
			f.bursts.push_back(b);
		}
		break;
	}
	case Feature::SpawnRateCurve: {
		// 0 からだんだん増える
		SpawnRateCurveFeature& f = emitter.emitterSpawn.rateCurve;
		f = {};
		f.enabled = true;
		f.curve.enabled = true;
		f.curve.keys = { { 0.0f, 0.0f }, { 1.0f, 1.0f } };
		break;
	}
	case Feature::Prewarm: {
		// 一番長生きの粒が一巡するぶん進めると「満ちた状態」になる
		const RandomRange1& life = u.lifeTimeRandom;
		PrewarmFeature& f = emitter.emitterSpawn.prewarm;
		f = {};
		f.enabled = true;
		const float longest = life.useRandom ? (std::max)(life.minValue, life.maxValue) : u.lifeTime;
		if (longest > 0.0f) { f.time = longest; }
		break;
	}
	case Feature::Notify: {
		NotifyFeature& f = emitter.notify;
		f = {};
		f.enabled = true;
		f.tag = emitter.name.rfind(kEmitterNamePrefix, 0) == 0 ? emitter.name.substr(std::string(kEmitterNamePrefix).size()) : emitter.name;
		// 床で跳ねるなら「床に当たったとき」、それ以外は「消えたとき」から
		f.onFloorHit = u.floor.enabled;
		f.onDeath = !u.floor.enabled;
		break;
	}
	case Feature::Ribbon:
		emitter.render.ribbon = {};
		emitter.render.ribbon.enabled = true;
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
	case Feature::SpawnShape: emitter.emitterSpawn.shape = {}; break;
	case Feature::SpawnByDistance: emitter.emitterSpawn.byDistance = {}; break;
	case Feature::ColorRandom: emitter.render.colorRandom = {}; break;
	case Feature::Vortex: u.vortex = {}; break;
	case Feature::FloorCollision: u.floor = {}; break;
	case Feature::SubEmitters: emitter.subEmitters = {}; break;
	case Feature::TimedBursts: emitter.emitterSpawn.bursts = {}; break;
	case Feature::SpawnRateCurve: emitter.emitterSpawn.rateCurve = {}; break;
	case Feature::Prewarm: emitter.emitterSpawn.prewarm = {}; break;
	case Feature::Notify: emitter.notify = {}; break;
	case Feature::Ribbon: emitter.render.ribbon = {}; break;
	case Feature::Count:     break;
	}
}

} // namespace jparticle::editor
