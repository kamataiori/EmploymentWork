#include "EmitterTemplates.h"

#include <numbers>
#include <utility>

namespace jparticle::editor {

namespace {

// ----- 発生タイミングの共通値 -----
// 「すぐ1回出す」：frequency 秒後に最初の発生なので、1フレームより短い値にする
constexpr float kImmediateDelay = 0.001f;
// 「毎フレーム相当で出し続ける」間隔（60fps の1フレーム）
constexpr float kEveryFrame = 1.0f / 60.0f;
// 地面に寝かせる（X 軸で 90 度）
constexpr float kLayFlat = std::numbers::pi_v<float> * 0.5f;
// 向きをばらばらにする（Z 回転 ±πラジアン）
constexpr float kAnyAngle = std::numbers::pi_v<float>;
// 円すいの向き（基準は上 +Y）を X 軸で 90 度倒して前（+Z）へ向ける（度）
constexpr float kAimForwardTilt = 90.0f;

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

SpawnShapeFeature Shape(SpawnShape shape, float radius, float outwardSpeed)
{
	SpawnShapeFeature f;
	f.enabled = true;
	f.shape = shape;
	f.radius = radius;
	f.outwardSpeed = outwardSpeed;
	return f;
}

CurlNoiseFeature CurlNoise(float strength, float frequency)
{
	CurlNoiseFeature f;
	f.enabled = true;
	f.strength = strength;
	f.frequency = frequency;
	return f;
}

PrewarmFeature Prewarm(float time)
{
	PrewarmFeature f;
	f.enabled = true;
	f.time = time;
	return f;
}

ColorGradient Gradient(std::vector<ColorKey> keys)
{
	ColorGradient g;
	g.enabled = true;
	g.keys = std::move(keys);
	return g;
}

Vec3 Uniform(float value) { return { value, value, value }; }

} // namespace

std::vector<EmitterTemplate> MakeEmitterTemplates(const std::string& textureDirectory)
{
	const std::string circle = textureDirectory + "/circle.png";
	const std::string smoke = textureDirectory + "/smoke.png";
	const std::string glare = textureDirectory + "/Glare.png";
	const std::string fire = textureDirectory + "/fire.png";
	// 透明度つきの白い丸（circle.png は黒地なので加算専用。通常の重ね方ではこちらを使う）
	const std::string softCircle = textureDirectory + "/circle2.png";
	// 斬撃・剣の軌跡用（右端が振りの先頭・外側の縁が明るい）
	const std::string slash = textureDirectory + "/slash.png";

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

	// ----- 炎（GPU）：根元から細かい炎がたくさん立ち上り、先へ行くほど細く赤くなる -----
	{
		EmitterAsset a;
		a.emitterSettings.textureFilePath = fire;
		a.emitterSettings.blendMode = BlendMode::Add;
		a.emitterSettings.simTarget = SimTarget::GPU;
		a.emitterSpawn.count = 25; // 毎フレーム 25 個 = 毎秒 1500 個
		a.emitterSpawn.frequency = kEveryFrame;
		a.emitterSpawn.repeat = true;
		a.emitterSpawn.shape = Shape(SpawnShape::Disc, 0.3f, 0.2f);
		a.particleSpawn.initialScale = Uniform(0.3f);
		a.particleSpawn.initialScaleRandom = Range(Uniform(0.2f), Uniform(0.4f));
		a.particleSpawn.initialRotateRandom = Range({ 0.0f, 0.0f, -kAnyAngle }, { 0.0f, 0.0f, kAnyAngle });
		a.particleUpdate.lifeTime = 0.9f;
		a.particleUpdate.lifeTimeRandom = Range(0.6f, 1.2f);
		a.particleUpdate.velocityRandom = Range({ -0.2f, 1.5f, -0.2f }, { 0.2f, 3.0f, 0.2f });
		a.particleUpdate.rotationRandom = Range({ 0.0f, 0.0f, -1.5f }, { 0.0f, 0.0f, 1.5f });
		a.particleUpdate.curlNoise = CurlNoise(1.0f, 1.5f);
		a.particleUpdate.scaleCurve.enabled = true;
		a.particleUpdate.scaleCurve.keys = { { 0.0f, 1.0f }, { 1.0f, 0.2f } };
		// 黄白 → オレンジ → 暗い赤。たくさん重なるので 1 個ずつは薄くしておく
		a.render.colorGradient = Gradient({
			{ 0.0f, { 1.0f, 0.9f, 0.5f, 0.35f } },
			{ 0.4f, { 1.0f, 0.45f, 0.1f, 0.3f } },
			{ 1.0f, { 0.5f, 0.08f, 0.02f, 0.0f } },
		});
		a.render.colorCurve = FadeInOut();
		templates.push_back({ "Fire", "炎", "燃え続ける炎。GPU で大量の粒を重ねる（たき火・松明・燃える敵）", a });
	}

	// ----- 火の粉（GPU）：炎の上を揺れながら舞い上がる小さな粒 -----
	{
		EmitterAsset a;
		a.emitterSettings.textureFilePath = circle;
		a.emitterSettings.blendMode = BlendMode::Add;
		a.emitterSettings.simTarget = SimTarget::GPU;
		a.emitterSpawn.count = 3; // 毎秒 180 個
		a.emitterSpawn.frequency = kEveryFrame;
		a.emitterSpawn.repeat = true;
		a.emitterSpawn.shape = Shape(SpawnShape::Disc, 0.5f, 0.3f);
		a.particleSpawn.initialScale = Uniform(0.06f);
		a.particleSpawn.initialScaleRandom = Range(Uniform(0.04f), Uniform(0.09f));
		a.particleUpdate.lifeTime = 2.0f;
		a.particleUpdate.lifeTimeRandom = Range(1.5f, 2.5f);
		a.particleUpdate.velocityRandom = Range({ -0.3f, 1.5f, -0.3f }, { 0.3f, 3.0f, 0.3f });
		a.particleUpdate.drag = Drag(0.5f);
		a.particleUpdate.curlNoise = CurlNoise(1.5f, 0.8f);
		a.render.color = { 1.0f, 0.55f, 0.15f, 1.0f };
		a.render.colorRandom.enabled = true;
		a.render.colorRandom.otherColor = { 1.0f, 0.85f, 0.4f, 1.0f };
		a.render.colorCurve = FadeInOut();
		templates.push_back({ "Embers", "火の粉", "揺れながら舞い上がる小さな火の粒（炎と重ねる・焼け跡）", a });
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

	// ----- 回復：足元のリングが広がり、光の粒が昇っていく（リングの Emitter も一緒に並べる） -----
	{
		const Vec4 healColor{ 0.45f, 1.0f, 0.55f, 1.0f };

		// 足元のリング：0.5 秒ごとに広がって消える
		EmitterAsset ring;
		ring.emitterSettings.vertexType = MeshShape::Ring;
		ring.emitterSettings.textureFilePath = glare;
		ring.emitterSettings.blendMode = BlendMode::Add;
		ring.emitterSpawn.count = 1;
		ring.emitterSpawn.frequency = 0.5f;
		ring.emitterSpawn.repeat = true;
		ring.particleSpawn.initialScale = Uniform(0.8f);
		ring.particleSpawn.initialRotate = { kLayFlat, 0.0f, 0.0f };
		ring.particleSpawn.initialOffset = { 0.0f, 0.05f, 0.0f };
		ring.particleUpdate.lifeTime = 0.8f;
		ring.particleUpdate.scaleSpeed = Uniform(1.0f);
		ring.render.useBillboard = false;
		ring.render.color = healColor;
		ring.render.colorCurve = RampDown();

		// 本体：足元の円から昇る光の粒
		EmitterAsset a;
		a.emitterSettings.textureFilePath = circle;
		a.emitterSettings.blendMode = BlendMode::Add;
		a.emitterSpawn.count = 1;
		a.emitterSpawn.frequency = 0.025f; // 毎秒 40 個
		a.emitterSpawn.repeat = true;
		a.emitterSpawn.shape = Shape(SpawnShape::Disc, 0.6f, 0.0f);
		a.particleSpawn.initialScale = Uniform(0.15f);
		a.particleSpawn.initialScaleRandom = Range(Uniform(0.1f), Uniform(0.2f));
		a.particleUpdate.lifeTime = 1.2f;
		a.particleUpdate.lifeTimeRandom = Range(1.0f, 1.5f);
		a.particleUpdate.velocityRandom = Range({ 0.0f, 1.2f, 0.0f }, { 0.0f, 2.2f, 0.0f });
		a.render.color = healColor;
		a.render.colorRandom.enabled = true;
		a.render.colorRandom.otherColor = { 0.8f, 1.0f, 0.6f, 1.0f };
		a.render.colorCurve = FadeInOut();
		const std::string ringSuffix = "Ring";
		templates.push_back({ "Heal", "回復", "足元のリングと昇る光の粒（回復・バフ。リングの Emitter も一緒に作る）", a,
			{ { ringSuffix, ring, true } } });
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

	// ----- 砂煙：地面に沿って横へ広がり、すぐ止まってふくらみながら消える -----
	{
		EmitterAsset a;
		a.emitterSettings.textureFilePath = smoke;
		a.emitterSettings.blendMode = BlendMode::Normal;
		a.emitterSpawn.count = 24;
		a.emitterSpawn.frequency = kImmediateDelay;
		a.emitterSpawn.repeat = false;
		a.emitterSpawn.shape = Shape(SpawnShape::Circle, 0.3f, 4.0f);
		a.emitterSpawn.shape.outwardSpeedRandom = Range(3.0f, 5.0f);
		a.particleSpawn.initialScale = Uniform(0.5f);
		a.particleSpawn.initialScaleRandom = Range(Uniform(0.4f), Uniform(0.7f));
		a.particleSpawn.initialRotateRandom = Range({ 0.0f, 0.0f, -kAnyAngle }, { 0.0f, 0.0f, kAnyAngle });
		a.particleSpawn.initialOffset = { 0.0f, 0.1f, 0.0f };
		a.particleUpdate.lifeTime = 1.0f;
		a.particleUpdate.lifeTimeRandom = Range(0.8f, 1.2f);
		a.particleUpdate.velocityRandom = Range({ 0.0f, 0.2f, 0.0f }, { 0.0f, 0.6f, 0.0f });
		a.particleUpdate.rotationRandom = Range({ 0.0f, 0.0f, -1.0f }, { 0.0f, 0.0f, 1.0f });
		a.particleUpdate.scaleSpeed = Uniform(0.8f);
		a.particleUpdate.drag = Drag(4.0f);
		a.render.color = { 1.0f, 0.9f, 0.72f, 0.6f };
		a.render.colorCurve.enabled = true;
		a.render.colorCurve.keys = { { 0.0f, 0.0f }, { 0.1f, 1.0f }, { 1.0f, 0.0f } };
		templates.push_back({ "Dust", "砂煙", "地面に沿って広がってすぐ止まる土ぼこり（着地・ダッシュ・落下）", a });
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

	// ----- 雨（GPU）：上の広い円から大量に降り、地面で小さく跳ねる -----
	{
		EmitterAsset a;
		a.emitterSettings.textureFilePath = circle;
		a.emitterSettings.blendMode = BlendMode::Add;
		a.emitterSettings.simTarget = SimTarget::GPU;
		a.emitterSpawn.count = 50; // 毎秒 3000 個
		a.emitterSpawn.frequency = kEveryFrame;
		a.emitterSpawn.repeat = true;
		a.emitterSpawn.shape = Shape(SpawnShape::Disc, 2.5f, 0.0f); // 降らせる範囲（半径）
		a.emitterSpawn.prewarm = Prewarm(1.0f);                     // 最初から降っている
		a.particleSpawn.initialOffset = { 0.0f, 3.5f, 0.0f };       // 降り始める高さ
		a.particleSpawn.initialScale = { 0.015f, 0.25f, 1.0f };     // 細長い筋
		a.particleUpdate.lifeTime = 0.6f;
		a.particleUpdate.velocityRandom = Range({ -0.2f, -12.0f, -0.2f }, { 0.2f, -10.0f, 0.2f });
		a.particleUpdate.floor.enabled = true;
		a.particleUpdate.floor.relativeToEmitter = true;
		a.particleUpdate.floor.bounce = 0.15f;
		a.particleUpdate.floor.friction = 0.5f;
		a.render.color = { 0.6f, 0.75f, 1.0f, 0.5f };
		templates.push_back({ "Rain", "雨", "上の広い範囲から大量に降って地面で跳ねる（範囲は発生の形の半径）", a });
	}

	// ----- 雪・花びら（GPU）：ゆっくり回りながら揺れて落ち、地面で消える -----
	{
		EmitterAsset a;
		a.emitterSettings.textureFilePath = softCircle;
		a.emitterSettings.blendMode = BlendMode::Normal;
		a.emitterSettings.simTarget = SimTarget::GPU;
		a.emitterSpawn.count = 1;
		a.emitterSpawn.frequency = 0.005f; // 毎秒 200 個
		a.emitterSpawn.repeat = true;
		a.emitterSpawn.shape = Shape(SpawnShape::Disc, 3.0f, 0.0f);
		a.emitterSpawn.prewarm = Prewarm(6.0f);
		a.particleSpawn.initialOffset = { 0.0f, 3.5f, 0.0f };
		a.particleSpawn.initialScale = Uniform(0.07f);
		a.particleSpawn.initialScaleRandom = Range(Uniform(0.04f), Uniform(0.1f));
		a.particleSpawn.initialRotateRandom = Range({ 0.0f, 0.0f, -kAnyAngle }, { 0.0f, 0.0f, kAnyAngle });
		a.particleUpdate.lifeTime = 7.0f;
		a.particleUpdate.velocityRandom = Range({ -0.2f, -0.9f, -0.2f }, { 0.2f, -0.6f, 0.2f });
		a.particleUpdate.rotationRandom = Range({ 0.0f, 0.0f, -2.0f }, { 0.0f, 0.0f, 2.0f });
		a.particleUpdate.curlNoise = CurlNoise(0.6f, 0.4f);
		a.particleUpdate.floor.enabled = true;
		a.particleUpdate.floor.relativeToEmitter = true;
		a.particleUpdate.floor.killOnHit = true;
		a.render.color = { 1.0f, 1.0f, 1.0f, 0.9f };
		a.render.colorCurve = FadeInOut();
		templates.push_back({ "Snow", "雪・花びら", "ゆっくり揺れながら舞い落ちる（テクスチャと色を変えると花びら・葉）", a });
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

	// ----- ビーム：細い円すいから速い粒を大量に撃ち出して、1本の光線に見せる -----
	// 粒の速さをばらつかせると同じフレームに出た粒が前後に散らばり、切れ目のない線になる。
	// 速さを上限の半分〜上限にすると、長さの半分までは粒が均等に並び、その先は細くなって先がとがる。
	// 向きは「発生の形」の傾きとエミッタの回転で決まるので、ゲームでは撃つ向きに回して再生する
	{
		const auto beamShape = [](float coneAngle) {
			SpawnShapeFeature f = Shape(SpawnShape::Cone, 0.02f, 0.0f);
			f.coneAngle = coneAngle;
			f.rotate = { kAimForwardTilt, 0.0f, 0.0f };
			return f;
		};
		// 長さ = 速さの上限 × 寿命（40m/秒 × 0.15秒 = 6m）
		const float beamSpeedMin = 20.0f;
		const float beamSpeedMax = 40.0f;
		const float beamLife = 0.15f;

		// 外側のにじみ：太くて薄い青
		EmitterAsset glow;
		glow.emitterSettings.textureFilePath = circle;
		glow.emitterSettings.blendMode = BlendMode::Add;
		glow.emitterSettings.simTarget = SimTarget::GPU;
		glow.emitterSpawn.count = 20; // 毎秒 1200 個
		glow.emitterSpawn.frequency = kEveryFrame;
		glow.emitterSpawn.repeat = true;
		glow.emitterSpawn.shape = beamShape(0.0f);
		glow.emitterSpawn.shape.outwardSpeedRandom = Range(beamSpeedMin, beamSpeedMax);
		glow.particleSpawn.initialScale = Uniform(0.45f);
		glow.particleUpdate.velocity = {};
		glow.particleUpdate.lifeTime = beamLife;
		glow.render.color = { 0.2f, 0.45f, 1.0f, 0.1f };

		// まわりに散る火花
		EmitterAsset sparks;
		sparks.emitterSettings.textureFilePath = circle;
		sparks.emitterSettings.blendMode = BlendMode::Add;
		sparks.emitterSpawn.count = 4; // 毎秒 240 個
		sparks.emitterSpawn.frequency = kEveryFrame;
		sparks.emitterSpawn.repeat = true;
		sparks.emitterSpawn.shape = beamShape(4.0f);
		sparks.emitterSpawn.shape.outwardSpeedRandom = Range(3.0f, 30.0f);
		sparks.particleSpawn.initialScale = Uniform(0.05f);
		sparks.particleSpawn.initialScaleRandom = Range(Uniform(0.03f), Uniform(0.07f));
		sparks.particleUpdate.velocity = {};
		sparks.particleUpdate.lifeTime = 0.3f;
		sparks.particleUpdate.lifeTimeRandom = Range(0.2f, 0.4f);
		sparks.particleUpdate.drag = Drag(3.0f);
		sparks.particleUpdate.curlNoise = CurlNoise(2.0f, 1.5f);
		sparks.render.color = { 0.6f, 0.85f, 1.0f, 1.0f };
		sparks.render.colorCurve = RampDown();

		// 撃ち出し口の光：その場でちらつく大きな光
		EmitterAsset muzzle;
		muzzle.emitterSettings.textureFilePath = circle;
		muzzle.emitterSettings.blendMode = BlendMode::Add;
		muzzle.emitterSpawn.count = 1;
		muzzle.emitterSpawn.frequency = 0.03f;
		muzzle.emitterSpawn.repeat = true;
		muzzle.particleSpawn.initialScale = Uniform(0.7f);
		muzzle.particleSpawn.initialScaleRandom = Range(Uniform(0.55f), Uniform(0.85f));
		muzzle.particleUpdate.velocity = {};
		muzzle.particleUpdate.lifeTime = 0.06f;
		muzzle.render.color = { 0.5f, 0.75f, 1.0f, 0.5f };

		// 本体：芯の白い光線
		EmitterAsset a;
		a.emitterSettings.textureFilePath = circle;
		a.emitterSettings.blendMode = BlendMode::Add;
		a.emitterSettings.simTarget = SimTarget::GPU;
		a.emitterSpawn.count = 50; // 毎秒 3000 個
		a.emitterSpawn.frequency = kEveryFrame;
		a.emitterSpawn.repeat = true;
		a.emitterSpawn.shape = beamShape(0.0f);
		a.emitterSpawn.shape.outwardSpeedRandom = Range(beamSpeedMin, beamSpeedMax);
		a.particleSpawn.initialScale = Uniform(0.15f);
		a.particleUpdate.velocity = {};
		a.particleUpdate.lifeTime = beamLife;
		a.render.color = { 0.75f, 0.9f, 1.0f, 0.35f };
		templates.push_back({ "Beam", "ビーム", "前（+Z）へ伸びる光線と火花（向きはエミッタの回転。芯・にじみ・火花・撃ち出し口の4つ）", a,
			{ { "Glow", glow, true }, { "Sparks", sparks, true }, { "Muzzle", muzzle, true } } });
	}

	// ----- 斬撃：三日月形の板が振りの向きに回りながら一瞬で消える -----
	// 地面に寝かせた弧（キャラの前 +Z 側）を Z 回転で左から右へ振る。エミッタの向きに合わせて回すので、
	// ゲームではキャラの向き（と振りの傾き）をエミッタの回転にして再生する
	{
		const float swingLife = 0.25f;
		const float swingStart = 0.6f;                   // 振り始めの Z 回転（ラジアン、左寄り）
		const float swingRoll = 0.35f;                   // 前（+Z）を軸に傾けて斜めの斬撃にする（ラジアン）
		const float swingSpeed = -swingStart * 2.0f / swingLife; // 寿命の間に右寄りの -swingStart まで振る
		const auto arcSwing = [&](float angle, float thickness, float scale, const Vec4& color) {
			EmitterAsset e;
			e.emitterSettings.vertexType = MeshShape::Arc;
			e.emitterSettings.arc.angle = angle;
			e.emitterSettings.arc.thickness = thickness;
			e.emitterSettings.textureFilePath = slash;
			e.emitterSettings.blendMode = BlendMode::Add;
			e.emitterSpawn.count = 1;
			e.emitterSpawn.frequency = kImmediateDelay;
			e.emitterSpawn.repeat = false;
			e.particleSpawn.initialScale = Uniform(scale);
			e.particleSpawn.initialRotate = { kLayFlat, swingRoll, swingStart };
			e.particleUpdate.velocity = {};
			e.particleUpdate.rotationSpeed = { 0.0f, 0.0f, swingSpeed };
			e.particleUpdate.lifeTime = swingLife;
			e.particleUpdate.scaleCurve.enabled = true;
			e.particleUpdate.scaleCurve.keys = { { 0.0f, 0.85f }, { 1.0f, 1.1f } };
			e.render.useBillboard = false;
			e.render.alignToEmitter = true;
			e.render.color = color;
			e.render.colorCurve.enabled = true;
			e.render.colorCurve.keys = { { 0.0f, 1.0f }, { 0.5f, 1.0f }, { 1.0f, 0.0f } };
			return e;
		};

		// 芯：外側の縁に重なる細くて白い弧
		EmitterAsset core = arcSwing(150.0f, 0.12f, 1.6f, { 1.0f, 1.0f, 1.0f, 1.0f });

		// 火花：前（+Z）へ扇形に飛ぶ
		EmitterAsset sparks;
		sparks.emitterSettings.textureFilePath = circle;
		sparks.emitterSettings.blendMode = BlendMode::Add;
		sparks.emitterSpawn.count = 14;
		sparks.emitterSpawn.frequency = kImmediateDelay;
		sparks.emitterSpawn.repeat = false;
		sparks.emitterSpawn.shape = Shape(SpawnShape::Cone, 0.3f, 6.0f);
		sparks.emitterSpawn.shape.coneAngle = 60.0f;
		sparks.emitterSpawn.shape.rotate = { kAimForwardTilt, 0.0f, 0.0f };
		sparks.emitterSpawn.shape.outwardSpeedRandom = Range(4.0f, 8.0f);
		sparks.particleSpawn.initialScale = Uniform(0.06f);
		sparks.particleSpawn.initialScaleRandom = Range(Uniform(0.04f), Uniform(0.08f));
		sparks.particleUpdate.velocity = {};
		sparks.particleUpdate.lifeTime = 0.35f;
		sparks.particleUpdate.lifeTimeRandom = Range(0.25f, 0.45f);
		sparks.particleUpdate.drag = Drag(3.0f);
		sparks.render.color = { 0.7f, 0.9f, 1.0f, 1.0f };
		sparks.render.colorCurve = RampDown();

		// 本体：太くて青白い弧
		EmitterAsset a = arcSwing(160.0f, 0.5f, 1.6f, { 0.55f, 0.8f, 1.0f, 1.0f });
		templates.push_back({ "Slash", "斬撃", "三日月形の光が一瞬で振り抜ける（キャラの向きはエミッタの回転。芯と火花も一緒に作る）", a,
			{ { "Core", core, true }, { "Sparks", sparks, true } } });
	}

	// ----- 剣の軌跡：動いた跡を帯でつなぐ（剣先〜根元の幅の帯） -----
	// 帯はエミッタの X 軸の向きに広げる。ゲームでは剣の中ほどにエミッタを付け、刃の向きを X 軸に合わせる
	{
		EmitterAsset a;
		a.emitterSettings.textureFilePath = slash;
		a.emitterSettings.blendMode = BlendMode::Add;
		a.emitterSpawn.byDistance.enabled = true;
		a.emitterSpawn.byDistance.spacing = 0.04f;
		a.particleSpawn.initialScale = Uniform(1.2f); // 帯の幅（刃の長さ）
		a.particleUpdate.velocity = {};
		a.particleUpdate.lifeTime = 0.3f;
		a.particleUpdate.scaleCurve.enabled = true;
		a.particleUpdate.scaleCurve.keys = { { 0.0f, 1.0f }, { 1.0f, 0.6f } };
		a.render.color = { 0.6f, 0.85f, 1.0f, 1.0f };
		a.render.ribbon.enabled = true;
		a.render.ribbon.facing = RibbonFacing::EmitterX;
		templates.push_back({ "SwordTrail", "剣の軌跡", "動いた跡を1本の帯でつなぐ（剣・武器の軌跡。帯の幅はエミッタの X 軸の向き）", a });
	}

	// ----- 漂う光：その場にとどまり、ふわふわ動きながら明滅する（蛍・魔力の残り） -----
	{
		EmitterAsset a;
		a.emitterSettings.textureFilePath = circle;
		a.emitterSettings.blendMode = BlendMode::Add;
		a.emitterSpawn.count = 1;
		a.emitterSpawn.frequency = 0.125f; // 毎秒 8 個
		a.emitterSpawn.repeat = true;
		a.emitterSpawn.shape = Shape(SpawnShape::Sphere, 1.5f, 0.0f);
		a.emitterSpawn.prewarm = Prewarm(4.0f);
		a.particleSpawn.initialOffset = { 0.0f, 1.0f, 0.0f };
		a.particleSpawn.initialScale = Uniform(0.14f);
		a.particleSpawn.initialScaleRandom = Range(Uniform(0.1f), Uniform(0.18f));
		a.particleUpdate.lifeTime = 4.0f;
		a.particleUpdate.lifeTimeRandom = Range(3.0f, 5.0f);
		a.particleUpdate.velocity = {};
		a.particleUpdate.curlNoise = CurlNoise(0.5f, 0.8f);
		a.render.color = { 0.8f, 1.0f, 0.4f, 1.0f };
		a.render.colorRandom.enabled = true;
		a.render.colorRandom.otherColor = { 0.5f, 1.0f, 0.7f, 1.0f };
		// ふわっと点いて、一度暗くなってからまた光り、消える
		a.render.colorCurve.enabled = true;
		a.render.colorCurve.keys = { { 0.0f, 0.0f }, { 0.2f, 1.0f }, { 0.35f, 0.3f }, { 0.5f, 1.0f }, { 0.8f, 1.0f }, { 1.0f, 0.0f } };
		templates.push_back({ "Firefly", "漂う光", "その場でふわふわ漂って明滅する（蛍・魔力の名残・環境の演出）", a });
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
