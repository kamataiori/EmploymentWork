#include "EmitterTemplates.h"

#include <numbers>

namespace jparticle::editor {

namespace {

// ----- 発生タイミングの共通値 -----
// 「すぐ1回出す」：frequency 秒後に最初の発生なので、1フレームより短い値にする
constexpr float kImmediateDelay = 0.001f;
// 「毎フレーム相当で出し続ける」間隔（60fps の1フレーム）
constexpr float kEveryFrame = 1.0f / 60.0f;
// 地面に寝かせる（X 軸で 90 度）
constexpr float kLayFlat = std::numbers::pi_v<float> * 0.5f;

RandomRange3 Range(const Vec3& minValue, const Vec3& maxValue)
{
	RandomRange3 r;
	r.useRandom = true;
	r.minValue = minValue;
	r.maxValue = maxValue;
	return r;
}

RandomRange1 Range(float minValue, float maxValue)
{
	RandomRange1 r;
	r.useRandom = true;
	r.minValue = minValue;
	r.maxValue = maxValue;
	return r;
}

DragFeature Drag(float strength)
{
	DragFeature d;
	d.enabled = true;
	d.strength = strength;
	return d;
}

Curve1D RampDown()
{
	// 出た瞬間が最大で、消えるときに 0（だんだん薄く / 小さく）
	Curve1D c;
	c.enabled = true;
	c.keys = { { 0.0f, 1.0f }, { 1.0f, 0.0f } };
	return c;
}

SubEmitterEntry SubEmitter(const std::string& helperSuffix, SubEmitterTrigger trigger)
{
	SubEmitterEntry e;
	e.emitterName = helperSuffix;
	e.trigger = trigger;
	return e;
}

Curve1D FadeInOut()
{
	// 出だしでふわっと現れて、最後に消える
	Curve1D c;
	c.enabled = true;
	c.keys = { { 0.0f, 0.0f }, { 0.15f, 1.0f }, { 0.7f, 1.0f }, { 1.0f, 0.0f } };
	return c;
}

} // namespace

std::vector<EmitterTemplate> MakeEmitterTemplates(const std::string& textureDirectory)
{
	const std::string circle = textureDirectory + "/circle.png";
	const std::string smoke = textureDirectory + "/smoke.png";
	const std::string glare = textureDirectory + "/Glare.png";

	std::vector<EmitterTemplate> templates;

	// ----- 火花：一瞬で四方に飛び散り、重力で落ちる -----
	{
		EmitterAsset a;
		a.emitterSettings.textureFilePath = circle;
		a.emitterSettings.blendMode = BlendMode::Add;
		a.emitterSpawn.count = 40;
		a.emitterSpawn.frequency = kImmediateDelay;
		a.emitterSpawn.repeat = false;
		a.particleSpawn.initialScale = { 0.15f, 0.15f, 0.15f };
		a.particleSpawn.initialScaleRandom = Range({ 0.08f, 0.08f, 0.08f }, { 0.22f, 0.22f, 0.22f });
		a.particleUpdate.lifeTime = 0.6f;
		a.particleUpdate.lifeTimeRandom = Range(0.4f, 0.8f);
		a.particleUpdate.velocityRandom = Range({ -9.0f, -1.0f, -9.0f }, { 9.0f, 11.0f, 9.0f });
		a.particleUpdate.useGravity = true;
		a.particleUpdate.drag = Drag(2.5f);
		a.render.color = { 1.0f, 0.75f, 0.35f, 1.0f };
		templates.push_back({ "Sparks", "火花", "一瞬で四方に飛び散って落ちる（被弾・爆発）", a });
	}

	// ----- 爆発：大きな光がその場でふくらんで消える -----
	{
		EmitterAsset a;
		a.emitterSettings.textureFilePath = circle;
		a.emitterSettings.blendMode = BlendMode::Add;
		a.emitterSpawn.count = 12;
		a.emitterSpawn.frequency = kImmediateDelay;
		a.emitterSpawn.repeat = false;
		a.particleSpawn.initialScale = { 1.0f, 1.0f, 1.0f };
		a.particleSpawn.initialOffsetRandom = Range({ -0.6f, -0.6f, -0.6f }, { 0.6f, 0.6f, 0.6f });
		a.particleUpdate.lifeTime = 0.5f;
		a.particleUpdate.lifeTimeRandom = Range(0.4f, 0.6f);
		a.particleUpdate.scaleSpeed = { 4.0f, 4.0f, 4.0f };
		a.particleUpdate.velocityRandom = Range({ -4.0f, -1.5f, -4.0f }, { 4.0f, 5.0f, 4.0f });
		a.particleUpdate.drag = Drag(4.0f);
		a.render.color = { 1.0f, 0.55f, 0.2f, 1.0f };
		templates.push_back({ "Explosion", "爆発", "その場でふくらむ光の塊（撃破・着弾）", a });
	}

	// ----- 煙：ゆっくり立ち上って広がる -----
	{
		EmitterAsset a;
		a.emitterSettings.textureFilePath = smoke;
		a.emitterSettings.blendMode = BlendMode::Normal;
		a.emitterSpawn.count = 1;
		a.emitterSpawn.frequency = 0.08f;
		a.emitterSpawn.repeat = true;
		a.particleSpawn.initialScale = { 1.0f, 1.0f, 1.0f };
		a.particleSpawn.initialScaleRandom = Range({ 0.8f, 0.8f, 0.8f }, { 1.4f, 1.4f, 1.4f });
		a.particleSpawn.initialRotateRandom = Range({ 0.0f, 0.0f, -3.0f }, { 0.0f, 0.0f, 3.0f });
		a.particleUpdate.lifeTime = 2.5f;
		a.particleUpdate.lifeTimeRandom = Range(2.0f, 3.0f);
		a.particleUpdate.velocityRandom = Range({ -0.2f, 0.8f, -0.2f }, { 0.2f, 1.4f, 0.2f });
		a.particleUpdate.curlNoise.enabled = true;
		a.particleUpdate.curlNoise.strength = 0.8f;
		a.particleUpdate.curlNoise.frequency = 0.5f;
		a.particleUpdate.rotationSpeed = { 0.0f, 0.0f, 0.4f };
		a.particleUpdate.scaleSpeed = { 0.6f, 0.6f, 0.6f };
		a.render.color = { 0.85f, 0.85f, 0.9f, 0.6f };
		a.render.colorCurve = FadeInOut();
		templates.push_back({ "Smoke", "煙", "渦を巻きながら立ち上って広がる（出し続ける）", a });
	}

	// ----- オーラ：足元から湧き上がり続ける光 -----
	{
		EmitterAsset a;
		a.emitterSettings.textureFilePath = circle;
		a.emitterSettings.blendMode = BlendMode::Add;
		a.emitterSpawn.count = 1;
		a.emitterSpawn.frequency = kEveryFrame;
		a.emitterSpawn.repeat = true;
		a.particleSpawn.initialScale = { 0.35f, 0.35f, 0.35f };
		a.particleSpawn.initialOffsetRandom = Range({ -0.5f, 0.0f, -0.5f }, { 0.5f, 0.2f, 0.5f });
		a.particleUpdate.lifeTime = 0.9f;
		a.particleUpdate.velocityRandom = Range({ -0.1f, 1.5f, -0.1f }, { 0.1f, 2.5f, 0.1f });
		a.render.color = { 0.4f, 0.75f, 1.0f, 1.0f };
		a.render.colorCurve = FadeInOut();
		templates.push_back({ "Aura", "オーラ", "足元から湧き上がり続ける光（状態表現）", a });
	}

	// ----- 衝撃波：地面に沿って広がるリング -----
	{
		EmitterAsset a;
		a.emitterSettings.vertexType = MeshShape::Ring;
		a.emitterSettings.textureFilePath = glare;
		a.emitterSettings.blendMode = BlendMode::Add;
		a.emitterSpawn.count = 1;
		a.emitterSpawn.frequency = kImmediateDelay;
		a.emitterSpawn.repeat = false;
		a.particleSpawn.initialScale = { 0.5f, 0.5f, 0.5f };
		a.particleSpawn.initialRotate = { kLayFlat, 0.0f, 0.0f };
		a.particleSpawn.initialOffset = { 0.0f, 0.1f, 0.0f };
		a.particleUpdate.lifeTime = 0.5f;
		a.particleUpdate.scaleSpeed = { 10.0f, 10.0f, 10.0f };
		a.render.useBillboard = false;
		a.render.color = { 0.8f, 0.9f, 1.0f, 1.0f };
		templates.push_back({ "Shockwave", "衝撃波", "地面に沿って広がるリング（着地・薙ぎ払い）", a });
	}

	// ----- 噴き上げ：上に噴き出して重力で落ちる -----
	{
		EmitterAsset a;
		a.emitterSettings.textureFilePath = circle;
		a.emitterSettings.blendMode = BlendMode::Add;
		a.emitterSpawn.count = 2;
		a.emitterSpawn.frequency = 0.03f;
		a.emitterSpawn.repeat = true;
		a.particleSpawn.initialScale = { 0.2f, 0.2f, 0.2f };
		a.particleUpdate.lifeTime = 1.4f;
		a.particleUpdate.velocityRandom = Range({ -1.5f, 6.0f, -1.5f }, { 1.5f, 9.0f, 1.5f });
		a.particleUpdate.useGravity = true;
		a.render.color = { 0.5f, 0.8f, 1.0f, 1.0f };
		templates.push_back({ "Fountain", "噴き上げ", "上に噴き出して落ちる（噴水・地面から湧く）", a });
	}

	// ----- 軌跡：動くものの後ろに残る光の帯 -----
	{
		EmitterAsset a;
		a.emitterSettings.textureFilePath = circle;
		a.emitterSettings.blendMode = BlendMode::Add;
		a.emitterSpawn.byDistance.enabled = true;
		a.emitterSpawn.byDistance.spacing = 0.08f;
		a.particleSpawn.initialScale = { 0.3f, 0.3f, 0.3f };
		a.particleUpdate.lifeTime = 0.5f;
		a.particleUpdate.velocity = {};
		a.particleUpdate.scaleCurve = RampDown();
		a.render.color = { 0.5f, 0.85f, 1.0f, 1.0f };
		a.render.colorCurve = RampDown();
		templates.push_back({ "Trail", "軌跡", "動いた跡に残る光（剣の軌跡・弾の尾。エミッタを動かすと出る）", a });
	}

	// ----- 花火：打ち上がって、消えたところで弾ける -----
	{
		// 尾：打ち上がる玉についていき、通った跡に残る
		EmitterAsset tail;
		tail.emitterSettings.textureFilePath = circle;
		tail.emitterSettings.blendMode = BlendMode::Add;
		tail.emitterSpawn.byDistance.enabled = true;
		tail.emitterSpawn.byDistance.spacing = 0.12f;
		tail.particleSpawn.initialScale = { 0.12f, 0.12f, 0.12f };
		tail.particleUpdate.lifeTime = 0.4f;
		tail.particleUpdate.velocity = {};
		tail.particleUpdate.scaleCurve = RampDown();
		tail.render.color = { 1.0f, 0.8f, 0.45f, 1.0f };
		tail.render.colorCurve = RampDown();

		// 開く花：球の表面から外へ一斉に広がり、ゆっくり落ちる
		EmitterAsset burst;
		burst.emitterSettings.textureFilePath = circle;
		burst.emitterSettings.blendMode = BlendMode::Add;
		burst.emitterSpawn.count = 60;
		burst.emitterSpawn.frequency = kImmediateDelay;
		burst.emitterSpawn.repeat = false;
		burst.emitterSpawn.shape.enabled = true;
		burst.emitterSpawn.shape.shape = SpawnShape::SphereSurface;
		burst.emitterSpawn.shape.radius = 0.1f;
		burst.emitterSpawn.shape.outwardSpeed = 3.5f;
		burst.emitterSpawn.shape.outwardSpeedRandom = Range(3.0f, 4.0f);
		burst.particleSpawn.initialScale = { 0.18f, 0.18f, 0.18f };
		burst.particleUpdate.velocity = {};
		burst.particleUpdate.lifeTime = 1.3f;
		burst.particleUpdate.lifeTimeRandom = Range(1.0f, 1.6f);
		burst.particleUpdate.useGravity = true;
		burst.particleUpdate.drag = Drag(2.0f);
		burst.render.color = { 1.0f, 0.45f, 0.7f, 1.0f };
		burst.render.colorRandom.enabled = true;
		burst.render.colorRandom.otherColor = { 0.45f, 0.7f, 1.0f, 1.0f };
		burst.render.colorCurve = RampDown();

		// 玉：ときどき打ち上がる
		const std::string tailSuffix = "Tail";
		const std::string burstSuffix = "Burst";
		EmitterAsset a;
		a.emitterSettings.textureFilePath = circle;
		a.emitterSettings.blendMode = BlendMode::Add;
		a.emitterSpawn.count = 1;
		a.emitterSpawn.frequency = 1.0f;
		a.emitterSpawn.repeat = true;
		a.particleSpawn.initialScale = { 0.25f, 0.25f, 0.25f };
		a.particleUpdate.velocity = {};
		// 約 2m の高さで弾ける（プレビューの初期カメラに収まる。速さ 6.5m/秒 で 0.6 秒）
		a.particleUpdate.velocityRandom = Range({ -0.6f, 6.0f, -0.6f }, { 0.6f, 7.0f, 0.6f });
		a.particleUpdate.useGravity = true;
		a.particleUpdate.lifeTime = 0.6f;
		a.render.color = { 1.0f, 0.85f, 0.6f, 1.0f };
		a.subEmitters.enabled = true;
		a.subEmitters.entries = {
			SubEmitter(tailSuffix, SubEmitterTrigger::WhileAlive),
			SubEmitter(burstSuffix, SubEmitterTrigger::OnDeath),
		};
		templates.push_back({ "Firework", "花火", "打ち上がって弾ける（尾と火花の Emitter も一緒に作る）", a,
			{ { tailSuffix, tail }, { burstSuffix, burst } } });
	}

	// ----- チャージ：まわりから光が渦を巻いて中心へ集まる -----
	{
		EmitterAsset a;
		a.emitterSettings.textureFilePath = circle;
		a.emitterSettings.blendMode = BlendMode::Add;
		a.emitterSpawn.count = 2;
		a.emitterSpawn.frequency = 0.03f;
		a.emitterSpawn.repeat = true;
		a.emitterSpawn.shape.enabled = true;
		a.emitterSpawn.shape.shape = SpawnShape::SphereSurface;
		a.emitterSpawn.shape.radius = 2.0f;
		a.emitterSpawn.shape.outwardSpeed = 0.0f;
		a.particleSpawn.initialScale = { 0.15f, 0.15f, 0.15f };
		a.particleUpdate.velocity = {};
		a.particleUpdate.lifeTime = 1.5f;
		a.particleUpdate.vortex.enabled = true;
		a.particleUpdate.vortex.orbitSpeed = 0.4f;
		a.particleUpdate.vortex.pullSpeed = 2.5f;
		a.particleUpdate.vortex.killAtCenter = true;
		// 溜めるほど激しくなる（2秒かけて出す量を 0.3 倍 → 1.5 倍に）
		a.emitterSpawn.rateCurve.enabled = true;
		a.emitterSpawn.rateCurve.duration = 2.0f;
		a.emitterSpawn.rateCurve.curve.enabled = true;
		a.emitterSpawn.rateCurve.curve.keys = { { 0.0f, 0.3f }, { 1.0f, 1.5f } };
		a.render.color = { 0.55f, 0.8f, 1.0f, 1.0f };
		a.render.colorCurve = FadeInOut();
		templates.push_back({ "Charge", "チャージ", "まわりから渦を巻いて中心へ集まり、だんだん激しくなる（溜め・必殺技の前）", a });
	}

	// ----- 空：最小限（ゆっくり上る光の粒）から自分で作る -----
	{
		EmitterAsset a;
		a.emitterSettings.textureFilePath = circle;
		a.emitterSettings.blendMode = BlendMode::Add;
		a.emitterSpawn.count = 1;
		a.emitterSpawn.frequency = 0.1f;
		a.emitterSpawn.repeat = true;
		a.particleSpawn.initialScale = { 0.3f, 0.3f, 0.3f };
		a.particleUpdate.lifeTime = 1.0f;
		a.particleUpdate.velocity = { 0.0f, 1.0f, 0.0f };
		templates.push_back({ "Basic", "シンプル", "ゆっくり上る光の粒。ここから自由に作る", a });
	}

	return templates;
}

} // namespace jparticle::editor
