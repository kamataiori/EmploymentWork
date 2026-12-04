#include "EmitterInstance.h"
#include "CurlNoise.h"

#include <algorithm>
#include <cmath>

namespace jparticle {

namespace {
// 重力加速度 (m/s^2)
constexpr float kGravity = -9.81f;
// useRandomPosition 時の各軸のばらつき幅（±）
constexpr float kRandomPositionExtent = 1.0f;
// カールノイズの模様を時間で流す向き（軸ごとに速さを変えて、同じ模様の繰り返しに見えないようにする）
constexpr Vec3 kNoiseScrollDirection{ 1.0f, 0.7f, 1.3f };
// 移動距離ごとの発生：間隔の下限と、1フレームに出す上限（これを超えて動いたらワープとみなす）
constexpr float kMinSpawnSpacing = 0.01f;
constexpr int   kMaxDistanceSpawnPerFrame = 256;
// 基準の向き（円・円すいの「上」）
constexpr Vec3 kUp{ 0.0f, 1.0f, 0.0f };
constexpr float kTwoPi = kPi * 2.0f;
// 円すいの広がりの上限（度）。180 で全方向
constexpr float kMaxConeAngle = 180.0f;
} // namespace

EmitterInstance::EmitterInstance(std::shared_ptr<const EmitterAsset> asset, uint32_t seed)
	: asset_(std::move(asset))
	, random_(seed)
	, noiseSeed_(random_.NextSeed())
{
}

void EmitterInstance::Play()
{
	playing_ = true;
	emitTimer_ = 0.0f;
	hasLastSpawnPosition_ = false;
}

void EmitterInstance::Stop()
{
	playing_ = false;
}

void EmitterInstance::Reset()
{
	particles_.clear();
	emitTimer_ = 0.0f;
	time_ = 0.0f;
	hasLastSpawnPosition_ = false;
}

void EmitterInstance::Update(float dt)
{
	if (!asset_) { return; }
	time_ += dt;
	UpdateSpawn(dt);
	UpdateParticles(dt);
}

void EmitterInstance::SpawnBurst()
{
	if (!asset_) { return; }
	const uint32_t count = asset_->emitterSpawn.count;
	particles_.reserve(particles_.size() + count);
	for (uint32_t i = 0; i < count; ++i) {
		particles_.push_back(MakeParticle(transform_.translate));
	}
}

void EmitterInstance::UpdateSpawn(float dt)
{
	if (!playing_) {
		hasLastSpawnPosition_ = false;
		return;
	}

	const EmitterSpawnModule& spawn = asset_->emitterSpawn;
	if (spawn.byDistance.enabled) {
		SpawnAlongPath();
		if (spawn.byDistance.distanceOnly) { return; }
	}
	emitTimer_ += dt;

	// frequency 0 以下 → 毎フレーム発生
	if (spawn.frequency <= 0.0f) {
		SpawnBurst();
		return;
	}

	// ※旧実装と同じく、最初の発生は frequency 秒経過後
	while (emitTimer_ >= spawn.frequency) {
		SpawnBurst();
		emitTimer_ -= spawn.frequency;

		if (!spawn.repeat) {
			playing_ = false;
			break;
		}
	}
}

void EmitterInstance::SpawnAlongPath()
{
	const Vec3 current = transform_.translate;
	if (!hasLastSpawnPosition_) {
		lastSpawnPosition_ = current;
		hasLastSpawnPosition_ = true;
		distanceSinceSpawn_ = 0.0f;
		return;
	}

	const float spacing = (std::max)(asset_->emitterSpawn.byDistance.spacing, kMinSpawnSpacing);
	const Vec3 delta = current - lastSpawnPosition_;
	const float distance = Length(delta);
	if (distance <= 0.0f) { return; }
	// 1フレームで出しきれないほど離れた＝ワープ（出現位置への移動など）。通り道には出さない
	if (distance > spacing * static_cast<float>(kMaxDistanceSpawnPerFrame)) {
		lastSpawnPosition_ = current;
		distanceSinceSpawn_ = 0.0f;
		return;
	}

	// 前回出した点から spacing 進むごとに、通り道の上に1個ずつ出す
	float along = spacing - distanceSinceSpawn_;
	int spawned = 0;
	while (along <= distance && spawned < kMaxDistanceSpawnPerFrame) {
		particles_.push_back(MakeParticle(lastSpawnPosition_ + delta * (along / distance)));
		along += spacing;
		++spawned;
	}
	distanceSinceSpawn_ = std::clamp(distance - (along - spacing), 0.0f, spacing);
	lastSpawnPosition_ = current;
}

void EmitterInstance::SampleShape(const SpawnShapeFeature& shape, Vec3& offset, Vec3& direction)
{
	const float angle = random_.Range(0.0f, kTwoPi);
	switch (shape.shape) {
	case SpawnShape::Sphere:
	case SpawnShape::SphereSurface: {
		// 球面上の一様な向き
		const float y = random_.Range(-1.0f, 1.0f);
		const float r = std::sqrt((std::max)(0.0f, 1.0f - y * y));
		direction = { r * std::cos(angle), y, r * std::sin(angle) };
		// 球の中：体積で一様になるよう半径は立方根
		const float radius = shape.shape == SpawnShape::Sphere ? shape.radius * std::cbrt(random_.Range(0.0f, 1.0f)) : shape.radius;
		offset = direction * radius;
		break;
	}
	case SpawnShape::Disc:
	case SpawnShape::Circle: {
		// XZ 平面の円（上が +Y）
		direction = { std::cos(angle), 0.0f, std::sin(angle) };
		// 円の面：面積で一様になるよう半径は平方根
		const float radius = shape.shape == SpawnShape::Disc ? shape.radius * std::sqrt(random_.Range(0.0f, 1.0f)) : shape.radius;
		offset = direction * radius;
		break;
	}
	case SpawnShape::Cone:
	default: {
		// 底面（半径 radius の円）から、+Y を中心に coneAngle 以内の向きへ
		const float baseAngle = random_.Range(0.0f, kTwoPi);
		const float baseRadius = shape.radius * std::sqrt(random_.Range(0.0f, 1.0f));
		offset = { baseRadius * std::cos(baseAngle), 0.0f, baseRadius * std::sin(baseAngle) };
		const float cosLimit = std::cos(std::clamp(shape.coneAngle, 0.0f, kMaxConeAngle) * kDegToRad);
		const float cosTheta = random_.Range(cosLimit, 1.0f);
		const float sinTheta = std::sqrt((std::max)(0.0f, 1.0f - cosTheta * cosTheta));
		direction = { sinTheta * std::cos(angle), cosTheta, sinTheta * std::sin(angle) };
		break;
	}
	}

	// 形の傾き → エミッタの回転
	const Vec3 tilt = shape.rotate * kDegToRad;
	offset = RotateEuler(RotateEuler(offset, tilt), transform_.rotate);
	direction = RotateEuler(RotateEuler(direction, tilt), transform_.rotate);
}

Particle EmitterInstance::MakeParticle(const Vec3& worldOrigin)
{
	const EmitterSpawnModule& spawn = asset_->emitterSpawn;
	const ParticleSpawnModule& pSpawn = asset_->particleSpawn;
	const ParticleUpdateModule& update = asset_->particleUpdate;

	Particle p{};

	// ローカル空間ならエミッタ基準の相対座標、ワールド空間ならそのまま
	Vec3 pos = spawn.useLocalSpace ? worldOrigin - transform_.translate : worldOrigin;
	if (spawn.useRandomPosition) {
		pos.x += random_.Range(-kRandomPositionExtent, kRandomPositionExtent);
		pos.y += random_.Range(-kRandomPositionExtent, kRandomPositionExtent);
		pos.z += random_.Range(-kRandomPositionExtent, kRandomPositionExtent);
	}
	pos += random_.Pick(pSpawn.initialOffsetRandom, pSpawn.initialOffset);
	// 発生の形（外向きの速さは下で速度に足す）
	Vec3 outward{};
	if (spawn.shape.enabled) {
		Vec3 offset{};
		Vec3 direction = kUp;
		SampleShape(spawn.shape, offset, direction);
		pos += offset;
		outward = direction * random_.Pick(spawn.shape.outwardSpeedRandom, spawn.shape.outwardSpeed);
	}
	p.position = pos;

	p.scale = random_.Pick(pSpawn.initialScaleRandom, pSpawn.initialScale);
	p.rotation = random_.Pick(pSpawn.initialRotateRandom, pSpawn.initialRotate);
	p.color = asset_->render.color;
	if (asset_->render.colorRandom.enabled) {
		p.color = Lerp(asset_->render.color, asset_->render.colorRandom.otherColor, random_.Range(0.0f, 1.0f));
	}
	p.initialScale = p.scale;
	p.initialColor = p.color;

	p.velocity = random_.Pick(update.velocityRandom, update.velocity) + outward;
	p.rotationSpeed = random_.Pick(update.rotationRandom, update.rotationSpeed);
	p.scaleSpeed = random_.Pick(update.scaleRandom, update.scaleSpeed);

	p.life = 0.0f;
	p.maxLife = random_.Pick(update.lifeTimeRandom, update.lifeTime);
	p.active = true;
	return p;
}

void EmitterInstance::UpdateParticles(float dt)
{
	const ParticleUpdateModule& update = asset_->particleUpdate;
	const RenderModule& render = asset_->render;

	for (Particle& p : particles_) {
		if (!p.active) { continue; }

		p.life += dt;
		if (p.life >= p.maxLife) {
			p.active = false;
			continue;
		}
		const float age = p.NormalizedAge();

		// 移動（位置は今の速度で進め、その後で速度に力を加える：旧実装と同じ順）
		Vec3 flow{};
		const CurlNoiseFeature& curl = update.curlNoise;
		if (curl.enabled) {
			const Vec3 samplePos = p.position * curl.frequency + kNoiseScrollDirection * (time_ * curl.scrollSpeed);
			const Vec3 c = CurlNoise(samplePos, noiseSeed_) * (curl.strength * curl.strengthCurve.Evaluate(age));
			if (curl.asForce) {
				p.velocity += c * dt;
			}
			else {
				flow = c;
			}
		}
		p.position += (p.velocity + flow) * dt;
		if (update.useGravity) {
			p.velocity.y += kGravity * dt;
		}
		if (update.drag.enabled) {
			p.velocity = p.velocity * std::exp(-update.drag.strength * dt);
		}

		// 回転・スケール
		p.rotation += p.rotationSpeed * dt;
		p.scale += p.scaleSpeed * dt;
		if (update.scaleCurve.IsActive()) {
			p.scale = p.initialScale * update.scaleCurve.Evaluate(age);
		}

		// 色：時間カーブでグラデーション位置を決め → グラデーション → 強さカーブ
		float gradientT = age;
		if (render.gradientTimeCurve.IsActive()) {
			gradientT = render.gradientTimeCurve.Evaluate(age);
		}
		gradientT = std::clamp(gradientT, 0.0f, 1.0f);

		Vec4 color = p.initialColor;
		if (render.colorGradient.IsActive()) {
			color = render.colorGradient.Evaluate(gradientT);
		}
		if (render.colorCurve.IsActive()) {
			color = color * render.colorCurve.Evaluate(age);
		}
		p.color = color;
	}

	// 死んだ粒子をまとめて削除
	particles_.erase(
		std::remove_if(particles_.begin(), particles_.end(),
			[](const Particle& p) { return !p.active; }),
		particles_.end());
}

} // namespace jparticle
