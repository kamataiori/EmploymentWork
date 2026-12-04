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
		particles_.push_back(MakeParticle());
	}
}

void EmitterInstance::UpdateSpawn(float dt)
{
	if (!playing_) { return; }

	const EmitterSpawnModule& spawn = asset_->emitterSpawn;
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

Particle EmitterInstance::MakeParticle()
{
	const EmitterSpawnModule& spawn = asset_->emitterSpawn;
	const ParticleSpawnModule& pSpawn = asset_->particleSpawn;
	const ParticleUpdateModule& update = asset_->particleUpdate;

	Particle p{};

	// ローカル空間なら原点基準、ワールド空間ならエミッタ位置基準
	Vec3 pos = spawn.useLocalSpace ? Vec3{} : transform_.translate;
	if (spawn.useRandomPosition) {
		pos.x += random_.Range(-kRandomPositionExtent, kRandomPositionExtent);
		pos.y += random_.Range(-kRandomPositionExtent, kRandomPositionExtent);
		pos.z += random_.Range(-kRandomPositionExtent, kRandomPositionExtent);
	}
	pos += random_.Pick(pSpawn.initialOffsetRandom, pSpawn.initialOffset);
	p.position = pos;

	p.scale = random_.Pick(pSpawn.initialScaleRandom, pSpawn.initialScale);
	p.rotation = random_.Pick(pSpawn.initialRotateRandom, pSpawn.initialRotate);
	p.color = asset_->render.color;
	p.initialScale = p.scale;
	p.initialColor = p.color;

	p.velocity = random_.Pick(update.velocityRandom, update.velocity);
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
