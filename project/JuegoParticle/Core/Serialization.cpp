#include "Serialization.h"

// 一般的な配置（<include dir>/nlohmann/json.hpp）を前提にする
#include <nlohmann/json.hpp>

#include <algorithm>
#include <exception>

namespace jparticle {

using json = nlohmann::json;

namespace {

// JSON のインデント幅
constexpr int kJsonIndent = 4;

// 配列要素数
constexpr size_t kVec3Size = 3;
constexpr size_t kVec4Size = 4;
constexpr size_t kCurveKeySize = 2;    // [t, v]
constexpr size_t kColorKeySize = 5;    // [t, r, g, b, a]

// ===============================================
// 書き出しヘルパー
// ===============================================
json ToJson(const Vec3& v) { return json::array({ v.x, v.y, v.z }); }
json ToJson(const Vec4& v) { return json::array({ v.x, v.y, v.z, v.w }); }

json ToJson(const RandomRange3& r)
{
	return {
		{ "useRandom", r.useRandom },
		{ "min", ToJson(r.minValue) },
		{ "max", ToJson(r.maxValue) },
	};
}

json ToJson(const RandomRange1& r)
{
	return { { "useRandom", r.useRandom }, { "min", r.minValue }, { "max", r.maxValue } };
}

json ToJson(const Curve1D& c)
{
	json keys = json::array();
	for (const CurveKey& k : c.keys) {
		keys.push_back({ k.t, k.v });
	}
	return { { "enabled", c.enabled }, { "keys", keys } };
}

json ToJson(const ColorGradient& g)
{
	json keys = json::array();
	for (const ColorKey& k : g.keys) {
		keys.push_back({ k.t, k.color.x, k.color.y, k.color.z, k.color.w });
	}
	return { { "enabled", g.enabled }, { "keys", keys } };
}

// ===============================================
// 読み込みヘルパー（キーが無い/型が違うときは既定値のまま）
// ===============================================
const json* FindObject(const json& j, const char* key)
{
	auto it = j.find(key);
	return (it != j.end() && it->is_object()) ? &*it : nullptr;
}

Vec3 ReadVec3(const json& j, const char* key, const Vec3& def)
{
	auto it = j.find(key);
	if (it == j.end() || !it->is_array() || it->size() != kVec3Size) { return def; }
	return { (*it)[0].get<float>(), (*it)[1].get<float>(), (*it)[2].get<float>() };
}

Vec4 ReadVec4(const json& j, const char* key, const Vec4& def)
{
	auto it = j.find(key);
	if (it == j.end() || !it->is_array() || it->size() != kVec4Size) { return def; }
	return { (*it)[0].get<float>(), (*it)[1].get<float>(), (*it)[2].get<float>(), (*it)[3].get<float>() };
}

RandomRange3 ReadRandom(const json& j, const char* key)
{
	RandomRange3 r{};
	const json* obj = FindObject(j, key);
	if (!obj) { return r; }
	r.useRandom = obj->value("useRandom", false);
	r.minValue = ReadVec3(*obj, "min", r.minValue);
	r.maxValue = ReadVec3(*obj, "max", r.maxValue);
	return r;
}

RandomRange1 ReadRandom1(const json& j, const char* key)
{
	RandomRange1 r{};
	const json* obj = FindObject(j, key);
	if (!obj) { return r; }
	r.useRandom = obj->value("useRandom", false);
	r.minValue = obj->value("min", r.minValue);
	r.maxValue = obj->value("max", r.maxValue);
	return r;
}

Curve1D ReadCurve(const json& j, const char* key)
{
	Curve1D c{};
	const json* obj = FindObject(j, key);
	if (!obj) { return c; }
	c.enabled = obj->value("enabled", false);
	auto keys = obj->find("keys");
	if (keys == obj->end() || !keys->is_array()) { return c; }
	for (const json& e : *keys) {
		if (e.is_array() && e.size() == kCurveKeySize) {
			c.keys.push_back({ e[0].get<float>(), e[1].get<float>() });
		}
	}
	return c;
}

ColorGradient ReadGradient(const json& j, const char* key)
{
	ColorGradient g{};
	const json* obj = FindObject(j, key);
	if (!obj) { return g; }
	g.enabled = obj->value("enabled", false);
	auto keys = obj->find("keys");
	if (keys == obj->end() || !keys->is_array()) { return g; }
	for (const json& e : *keys) {
		if (e.is_array() && e.size() == kColorKeySize) {
			ColorKey k;
			k.t = e[0].get<float>();
			k.color = { e[1].get<float>(), e[2].get<float>(), e[3].get<float>(), e[4].get<float>() };
			g.keys.push_back(k);
		}
	}
	return g;
}

// ----- 追加機能（付けているときだけ書き出す。無ければ既定値＝外した状態） -----
void WriteFeatures(json& pu, const ParticleUpdateModule& u)
{
	if (u.drag.enabled) {
		pu["drag"] = { { "strength", u.drag.strength } };
	}
	if (u.curlNoise.enabled) {
		const CurlNoiseFeature& c = u.curlNoise;
		pu["curlNoise"] = {
			{ "strength", c.strength },
			{ "frequency", c.frequency },
			{ "scrollSpeed", c.scrollSpeed },
			{ "asForce", c.asForce },
			{ "strengthCurve", ToJson(c.strengthCurve) },
		};
	}
	if (u.vortex.enabled) {
		const VortexFeature& v = u.vortex;
		pu["vortex"] = {
			{ "centerOffset", ToJson(v.centerOffset) },
			{ "axisTilt", ToJson(v.axisTilt) },
			{ "orbitSpeed", v.orbitSpeed },
			{ "pullSpeed", v.pullSpeed },
			{ "killAtCenter", v.killAtCenter },
		};
	}
	if (u.floor.enabled) {
		const FloorCollisionFeature& f = u.floor;
		pu["floor"] = {
			{ "height", f.height },
			{ "relativeToEmitter", f.relativeToEmitter },
			{ "bounce", f.bounce },
			{ "friction", f.friction },
			{ "killOnHit", f.killOnHit },
		};
	}
}

void ReadFeatures(const json& pu, ParticleUpdateModule& u)
{
	if (const json* d = FindObject(pu, "drag")) {
		u.drag.enabled = true;
		u.drag.strength = d->value("strength", DragFeature::kDefaultStrength);
	}
	if (const json* c = FindObject(pu, "curlNoise")) {
		u.curlNoise.enabled = true;
		u.curlNoise.strength = c->value("strength", CurlNoiseFeature::kDefaultStrength);
		u.curlNoise.frequency = c->value("frequency", CurlNoiseFeature::kDefaultFrequency);
		u.curlNoise.scrollSpeed = c->value("scrollSpeed", CurlNoiseFeature::kDefaultScrollSpeed);
		u.curlNoise.asForce = c->value("asForce", false);
		u.curlNoise.strengthCurve = ReadCurve(*c, "strengthCurve");
	}
	if (const json* v = FindObject(pu, "vortex")) {
		u.vortex.enabled = true;
		u.vortex.centerOffset = ReadVec3(*v, "centerOffset", Vec3{});
		u.vortex.axisTilt = ReadVec3(*v, "axisTilt", Vec3{});
		u.vortex.orbitSpeed = v->value("orbitSpeed", VortexFeature::kDefaultOrbitSpeed);
		u.vortex.pullSpeed = v->value("pullSpeed", 0.0f);
		u.vortex.killAtCenter = v->value("killAtCenter", false);
	}
	if (const json* f = FindObject(pu, "floor")) {
		u.floor.enabled = true;
		u.floor.height = f->value("height", 0.0f);
		u.floor.relativeToEmitter = f->value("relativeToEmitter", false);
		u.floor.bounce = f->value("bounce", FloorCollisionFeature::kDefaultBounce);
		u.floor.friction = f->value("friction", FloorCollisionFeature::kDefaultFriction);
		u.floor.killOnHit = f->value("killOnHit", false);
	}
}

SpawnShape ToSpawnShape(int value)
{
	if (value < 0 || value >= static_cast<int>(SpawnShape::Count)) {
		return SpawnShape::SphereSurface;
	}
	return static_cast<SpawnShape>(value);
}

void WriteSpawnFeatures(json& sp, const EmitterSpawnModule& s)
{
	if (s.shape.enabled) {
		const SpawnShapeFeature& f = s.shape;
		sp["shape"] = {
			{ "shape", static_cast<int>(f.shape) },
			{ "radius", f.radius },
			{ "coneAngle", f.coneAngle },
			{ "rotate", ToJson(f.rotate) },
			{ "outwardSpeed", f.outwardSpeed },
			{ "outwardSpeedRandom", ToJson(f.outwardSpeedRandom) },
		};
	}
	if (s.byDistance.enabled) {
		sp["byDistance"] = { { "spacing", s.byDistance.spacing }, { "distanceOnly", s.byDistance.distanceOnly } };
	}
	if (s.bursts.enabled) {
		json list = json::array();
		for (const TimedBurst& b : s.bursts.bursts) {
			list.push_back({ { "time", b.time }, { "count", b.count } });
		}
		sp["bursts"] = list;
	}
	if (s.rateCurve.enabled) {
		sp["rateCurve"] = {
			{ "duration", s.rateCurve.duration },
			{ "loop", s.rateCurve.loop },
			{ "curve", ToJson(s.rateCurve.curve) },
		};
	}
	if (s.prewarm.enabled) {
		sp["prewarm"] = { { "time", s.prewarm.time } };
	}
}

void ReadSpawnFeatures(const json& sp, EmitterSpawnModule& s)
{
	if (const json* f = FindObject(sp, "shape")) {
		s.shape.enabled = true;
		s.shape.shape = ToSpawnShape(f->value("shape", static_cast<int>(SpawnShape::SphereSurface)));
		s.shape.radius = f->value("radius", SpawnShapeFeature::kDefaultRadius);
		s.shape.coneAngle = f->value("coneAngle", SpawnShapeFeature::kDefaultConeAngle);
		s.shape.rotate = ReadVec3(*f, "rotate", Vec3{});
		s.shape.outwardSpeed = f->value("outwardSpeed", SpawnShapeFeature::kDefaultOutwardSpeed);
		s.shape.outwardSpeedRandom = ReadRandom1(*f, "outwardSpeedRandom");
	}
	if (const json* d = FindObject(sp, "byDistance")) {
		s.byDistance.enabled = true;
		s.byDistance.spacing = d->value("spacing", SpawnByDistanceFeature::kDefaultSpacing);
		s.byDistance.distanceOnly = d->value("distanceOnly", true);
	}
	if (auto it = sp.find("bursts"); it != sp.end() && it->is_array()) {
		s.bursts.enabled = true;
		for (const json& b : *it) {
			if (!b.is_object()) { continue; }
			TimedBurst burst;
			burst.time = b.value("time", 0.0f);
			burst.count = b.value("count", TimedBurst::kDefaultCount);
			s.bursts.bursts.push_back(burst);
		}
	}
	if (const json* r = FindObject(sp, "rateCurve")) {
		s.rateCurve.enabled = true;
		s.rateCurve.duration = r->value("duration", SpawnRateCurveFeature::kDefaultDuration);
		s.rateCurve.loop = r->value("loop", false);
		s.rateCurve.curve = ReadCurve(*r, "curve");
	}
	if (const json* w = FindObject(sp, "prewarm")) {
		s.prewarm.enabled = true;
		s.prewarm.time = w->value("time", PrewarmFeature::kDefaultTime);
	}
}

void WriteRenderFeatures(json& r, const RenderModule& m)
{
	if (m.colorRandom.enabled) {
		r["colorRandom"] = { { "otherColor", ToJson(m.colorRandom.otherColor) } };
	}
	if (m.ribbon.enabled) {
		r["ribbon"] = { { "facing", static_cast<int>(m.ribbon.facing) } };
	}
}

void ReadRenderFeatures(const json& r, RenderModule& m)
{
	if (const json* c = FindObject(r, "colorRandom")) {
		m.colorRandom.enabled = true;
		m.colorRandom.otherColor = ReadVec4(*c, "otherColor", m.colorRandom.otherColor);
	}
	if (const json* rb = FindObject(r, "ribbon")) {
		m.ribbon.enabled = true;
		const int facing = rb->value("facing", static_cast<int>(RibbonFacing::Camera));
		m.ribbon.facing = (facing >= 0 && facing < static_cast<int>(RibbonFacing::Count))
			? static_cast<RibbonFacing>(facing) : RibbonFacing::Camera;
	}
}

SubEmitterTrigger ToSubEmitterTrigger(int value)
{
	if (value < 0 || value >= static_cast<int>(SubEmitterTrigger::Count)) {
		return SubEmitterTrigger::OnDeath;
	}
	return static_cast<SubEmitterTrigger>(value);
}

void WriteSubEmitters(json& j, const SubEmitterFeature& f)
{
	if (!f.enabled) { return; }
	json entries = json::array();
	for (const SubEmitterEntry& e : f.entries) {
		entries.push_back({
			{ "emitter", e.emitterName },
			{ "trigger", static_cast<int>(e.trigger) },
			{ "chance", e.chance },
			{ "inheritVelocity", e.inheritVelocity },
			{ "emitDuration", e.emitDuration },
		});
	}
	j["subEmitters"] = entries;
}

void ReadSubEmitters(const json& j, SubEmitterFeature& f)
{
	auto it = j.find("subEmitters");
	if (it == j.end() || !it->is_array()) { return; }
	f.enabled = true;
	for (const json& e : *it) {
		if (!e.is_object()) { continue; }
		SubEmitterEntry entry;
		entry.emitterName = e.value("emitter", std::string());
		entry.trigger = ToSubEmitterTrigger(e.value("trigger", static_cast<int>(SubEmitterTrigger::OnDeath)));
		entry.chance = e.value("chance", 1.0f);
		entry.inheritVelocity = e.value("inheritVelocity", 0.0f);
		entry.emitDuration = e.value("emitDuration", SubEmitterEntry::kDefaultEmitDuration);
		f.entries.push_back(entry);
	}
}

MeshShape ToMeshShape(int value)
{
	switch (static_cast<MeshShape>(value)) {
	case MeshShape::Plane:
	case MeshShape::Ring:
	case MeshShape::Cylinder:
	case MeshShape::Arc:
		return static_cast<MeshShape>(value);
	}
	return MeshShape::Plane;
}

BlendMode ToBlendMode(int value)
{
	if (value < static_cast<int>(BlendMode::None) || value >= static_cast<int>(BlendMode::Count)) {
		return BlendMode::Normal;
	}
	return static_cast<BlendMode>(value);
}

void SetError(std::string* error, const std::string& message)
{
	if (error) { *error = message; }
}

} // namespace

// ===============================================
// Emitter
// ===============================================
std::string SerializeEmitter(const EmitterAsset& a)
{
	json j;
	j["version"] = kAssetFormatVersion;
	j["name"] = a.name;

	j["emitterSettings"] = {
		{ "vertexType", static_cast<int>(a.emitterSettings.vertexType) },
		{ "textureFilePath", a.emitterSettings.textureFilePath },
		{ "blendMode", static_cast<int>(a.emitterSettings.blendMode) },
	};
	// GPU のときだけ書く（CPU のファイルの中身は変えない）
	if (a.emitterSettings.simTarget == SimTarget::GPU) {
		j["emitterSettings"]["simTarget"] = "GPU";
		j["emitterSettings"]["gpuMaxParticles"] = a.emitterSettings.gpuMaxParticles;
	}
	// 弧の形は弧のときだけ書く
	if (a.emitterSettings.vertexType == MeshShape::Arc) {
		j["emitterSettings"]["arc"] = {
			{ "angle", a.emitterSettings.arc.angle },
			{ "thickness", a.emitterSettings.arc.thickness },
		};
	}

	j["emitterSpawn"] = {
		{ "count", a.emitterSpawn.count },
		{ "frequency", a.emitterSpawn.frequency },
		{ "repeat", a.emitterSpawn.repeat },
		{ "useRandomPosition", a.emitterSpawn.useRandomPosition },
		{ "useLocalSpace", a.emitterSpawn.useLocalSpace },
	};
	if (a.emitterSpawn.followEmitterRotation) {
		j["emitterSpawn"]["followEmitterRotation"] = true;
	}
	WriteSpawnFeatures(j["emitterSpawn"], a.emitterSpawn);

	const ParticleSpawnModule& ps = a.particleSpawn;
	j["particleSpawn"] = {
		{ "initialScale", ToJson(ps.initialScale) },
		{ "initialRotate", ToJson(ps.initialRotate) },
		{ "initialOffset", ToJson(ps.initialOffset) },
		{ "initialScaleRandom", ToJson(ps.initialScaleRandom) },
		{ "initialRotateRandom", ToJson(ps.initialRotateRandom) },
		{ "initialOffsetRandom", ToJson(ps.initialOffsetRandom) },
	};

	const ParticleUpdateModule& pu = a.particleUpdate;
	j["particleUpdate"] = {
		{ "lifeTime", pu.lifeTime },
		{ "velocity", ToJson(pu.velocity) },
		{ "rotationSpeed", ToJson(pu.rotationSpeed) },
		{ "scaleSpeed", ToJson(pu.scaleSpeed) },
		{ "velocityRandom", ToJson(pu.velocityRandom) },
		{ "rotationRandom", ToJson(pu.rotationRandom) },
		{ "scaleRandom", ToJson(pu.scaleRandom) },
		{ "useGravity", pu.useGravity },
		{ "scaleCurve", ToJson(pu.scaleCurve) },
	};
	if (pu.lifeTimeRandom.useRandom) {
		j["particleUpdate"]["lifeTimeRandom"] = ToJson(pu.lifeTimeRandom);
	}
	// 新しく増えたカーブは使ったときだけ書く（使っていないファイルの中身を変えない）
	if (pu.speedCurve.enabled || !pu.speedCurve.keys.empty()) {
		j["particleUpdate"]["speedCurve"] = ToJson(pu.speedCurve);
	}
	WriteFeatures(j["particleUpdate"], pu);

	const RenderModule& r = a.render;
	j["render"] = {
		{ "color", ToJson(r.color) },
		{ "useBillboard", r.useBillboard },
		{ "flipY", r.flipY },
		{ "colorCurve", ToJson(r.colorCurve) },
		{ "colorGradient", ToJson(r.colorGradient) },
		{ "gradientTimeCurve", ToJson(r.gradientTimeCurve) },
	};
	if (r.alignToEmitter) {
		j["render"]["alignToEmitter"] = true;
	}
	WriteRenderFeatures(j["render"], r);
	WriteSubEmitters(j, a.subEmitters);
	if (a.notify.enabled) {
		const NotifyFeature& n = a.notify;
		j["notify"] = {
			{ "tag", n.tag },
			{ "onSpawn", n.onSpawn },
			{ "onDeath", n.onDeath },
			{ "onFloorHit", n.onFloorHit },
			{ "minInterval", n.minInterval },
		};
	}

	return j.dump(kJsonIndent);
}

bool DeserializeEmitter(const std::string& text, EmitterAsset& out, std::string* error)
{
	try {
		const json j = json::parse(text);
		if (!j.is_object()) {
			SetError(error, "root is not an object");
			return false;
		}

		EmitterAsset a{};
		a.name = j.value("name", std::string());

		// 旧形式（モジュール分けされていない平坦な JSON）にも対応するため、
		// モジュールのオブジェクトが無ければルートから読む
		const json* es = FindObject(j, "emitterSettings");
		const json& esSrc = es ? *es : j;
		a.emitterSettings.vertexType = ToMeshShape(esSrc.value("vertexType", static_cast<int>(MeshShape::Plane)));
		a.emitterSettings.textureFilePath = esSrc.value("textureFilePath", std::string());
		a.emitterSettings.blendMode = ToBlendMode(esSrc.value("blendMode", static_cast<int>(BlendMode::Normal)));
		a.emitterSettings.simTarget = esSrc.value("simTarget", std::string()) == "GPU" ? SimTarget::GPU : SimTarget::CPU;
		a.emitterSettings.gpuMaxParticles = std::clamp(
			esSrc.value("gpuMaxParticles", EmitterSettingsModule::kDefaultGpuMaxParticles),
			EmitterSettingsModule::kMinGpuMaxParticles, EmitterSettingsModule::kMaxGpuMaxParticles);
		if (const json* arc = FindObject(esSrc, "arc")) {
			a.emitterSettings.arc.angle = std::clamp(arc->value("angle", ArcShapeSettings::kDefaultAngle),
				ArcShapeSettings::kMinAngle, ArcShapeSettings::kMaxAngle);
			a.emitterSettings.arc.thickness = std::clamp(arc->value("thickness", ArcShapeSettings::kDefaultThickness),
				ArcShapeSettings::kMinThickness, ArcShapeSettings::kMaxThickness);
		}

		const EmitterSpawnModule spawnDefault{};
		const json* sp = FindObject(j, "emitterSpawn");
		const json& spSrc = sp ? *sp : j;
		a.emitterSpawn.count = spSrc.value("count", spawnDefault.count);
		a.emitterSpawn.frequency = spSrc.value("frequency", spawnDefault.frequency);
		a.emitterSpawn.repeat = spSrc.value("repeat", spawnDefault.repeat);
		a.emitterSpawn.useRandomPosition = spSrc.value("useRandomPosition", spawnDefault.useRandomPosition);
		a.emitterSpawn.useLocalSpace = spSrc.value("useLocalSpace", spawnDefault.useLocalSpace);
		a.emitterSpawn.followEmitterRotation = spSrc.value("followEmitterRotation", spawnDefault.followEmitterRotation);
		ReadSpawnFeatures(spSrc, a.emitterSpawn);

		const ParticleSpawnModule psDefault{};
		const json* ps = FindObject(j, "particleSpawn");
		const json& psSrc = ps ? *ps : j;
		a.particleSpawn.initialScale = ReadVec3(psSrc, "initialScale", psDefault.initialScale);
		a.particleSpawn.initialRotate = ReadVec3(psSrc, "initialRotate", psDefault.initialRotate);
		a.particleSpawn.initialOffset = ReadVec3(psSrc, "initialOffset", psDefault.initialOffset);
		a.particleSpawn.initialScaleRandom = ReadRandom(psSrc, "initialScaleRandom");
		a.particleSpawn.initialRotateRandom = ReadRandom(psSrc, "initialRotateRandom");
		a.particleSpawn.initialOffsetRandom = ReadRandom(psSrc, "initialOffsetRandom");

		const ParticleUpdateModule puDefault{};
		const json* pu = FindObject(j, "particleUpdate");
		const json& puSrc = pu ? *pu : j;
		a.particleUpdate.lifeTime = puSrc.value("lifeTime", puDefault.lifeTime);
		a.particleUpdate.velocity = ReadVec3(puSrc, "velocity", puDefault.velocity);
		a.particleUpdate.rotationSpeed = ReadVec3(puSrc, "rotationSpeed", puDefault.rotationSpeed);
		a.particleUpdate.scaleSpeed = ReadVec3(puSrc, "scaleSpeed", puDefault.scaleSpeed);
		a.particleUpdate.velocityRandom = ReadRandom(puSrc, "velocityRandom");
		a.particleUpdate.rotationRandom = ReadRandom(puSrc, "rotationRandom");
		a.particleUpdate.scaleRandom = ReadRandom(puSrc, "scaleRandom");
		a.particleUpdate.useGravity = puSrc.value("useGravity", puDefault.useGravity);
		a.particleUpdate.scaleCurve = ReadCurve(puSrc, "scaleCurve");
		a.particleUpdate.speedCurve = ReadCurve(puSrc, "speedCurve");
		a.particleUpdate.lifeTimeRandom = ReadRandom1(puSrc, "lifeTimeRandom");
		ReadFeatures(puSrc, a.particleUpdate);

		const RenderModule rDefault{};
		const json* r = FindObject(j, "render");
		const json& rSrc = r ? *r : j;
		a.render.color = ReadVec4(rSrc, "color", rDefault.color);
		a.render.useBillboard = rSrc.value("useBillboard", rDefault.useBillboard);
		a.render.flipY = rSrc.value("flipY", rDefault.flipY);
		a.render.alignToEmitter = rSrc.value("alignToEmitter", rDefault.alignToEmitter);
		a.render.colorCurve = ReadCurve(rSrc, "colorCurve");
		a.render.colorGradient = ReadGradient(rSrc, "colorGradient");
		a.render.gradientTimeCurve = ReadCurve(rSrc, "gradientTimeCurve");
		ReadRenderFeatures(rSrc, a.render);
		ReadSubEmitters(j, a.subEmitters);
		if (const json* n = FindObject(j, "notify")) {
			a.notify.enabled = true;
			a.notify.tag = n->value("tag", std::string());
			a.notify.onSpawn = n->value("onSpawn", false);
			a.notify.onDeath = n->value("onDeath", true);
			a.notify.onFloorHit = n->value("onFloorHit", false);
			a.notify.minInterval = n->value("minInterval", NotifyFeature::kDefaultMinInterval);
		}

		out = std::move(a);
		return true;
	}
	catch (const std::exception& e) {
		SetError(error, e.what());
		return false;
	}
}

// ===============================================
// System
// ===============================================
std::string SerializeSystem(const SystemAsset& a)
{
	json j;
	j["version"] = kAssetFormatVersion;
	j["name"] = a.name;
	j["loop"] = a.loop;
	j["duration"] = a.duration;

	json emitters = json::array();
	json presetNames = json::array();
	for (const EmitterSlot& slot : a.emitters) {
		emitters.push_back({
			{ "preset", slot.emitterName },
			{ "startTime", slot.startTime },
			{ "duration", slot.duration },
			{ "autoPlay", slot.autoPlay },
		});
		presetNames.push_back(slot.emitterName);
	}
	j["emitters"] = emitters;
	// 旧形式互換（"emitters" を知らない読み手用）
	j["presets"] = presetNames;

	return j.dump(kJsonIndent);
}

bool DeserializeSystem(const std::string& text, SystemAsset& out, std::string* error)
{
	try {
		const json j = json::parse(text);
		if (!j.is_object()) {
			SetError(error, "root is not an object");
			return false;
		}

		SystemAsset a{};
		a.name = j.value("name", std::string());
		a.loop = j.value("loop", false);
		a.duration = j.value("duration", 0.0f);

		auto emitters = j.find("emitters");
		if (emitters != j.end() && emitters->is_array()) {
			for (const json& e : *emitters) {
				if (!e.is_object()) { continue; }
				EmitterSlot slot;
				slot.emitterName = e.value("preset", std::string());
				if (slot.emitterName.empty()) { continue; }
				slot.startTime = e.value("startTime", 0.0f);
				slot.duration = e.value("duration", EmitterSlot::kNoDuration);
				slot.autoPlay = e.value("autoPlay", true);
				a.emitters.push_back(slot);
			}
		}
		else {
			// 最古の形式：プリセット名の配列のみ
			auto presets = j.find("presets");
			if (presets != j.end() && presets->is_array()) {
				for (const json& e : *presets) {
					if (!e.is_string()) { continue; }
					EmitterSlot slot;
					slot.emitterName = e.get<std::string>();
					if (!slot.emitterName.empty()) {
						a.emitters.push_back(slot);
					}
				}
			}
		}

		out = std::move(a);
		return true;
	}
	catch (const std::exception& e) {
		SetError(error, e.what());
		return false;
	}
}

} // namespace jparticle
