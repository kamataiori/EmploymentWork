#include "EmitterInstance.h"
#include "CurlNoise.h"
#include "SimConstants.h"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace jparticle {

namespace {
constexpr float kGravity = sim::kGravity;
constexpr float kRandomPositionExtent = sim::kRandomPositionExtent;
// カールノイズの模様を時間で流す向き（軸ごとに速さを変えて、同じ模様の繰り返しに見えないようにする）
constexpr Vec3 kNoiseScrollDirection{ 1.0f, 0.7f, 1.3f };
// 移動距離ごとの発生：間隔の下限と、1フレームに出す上限（これを超えて動いたらワープとみなす）
constexpr float kMinSpawnSpacing = 0.01f;
constexpr int   kMaxDistanceSpawnPerFrame = 256;
// 基準の向き（円・円すいの「上」）
constexpr Vec3 kUp{ 0.0f, 1.0f, 0.0f };
constexpr float kTwoPi = kPi * 2.0f;
constexpr float kMaxConeAngle = sim::kMaxConeAngle;
// 渦：この距離まで近づいたら「中心に着いた」とみなす（m）
constexpr float kVortexArriveDistance = 0.05f;
// 床：跳ね返った縦の速さがこれ未満なら止める（重力で床の上を小刻みに跳ね続けないように）
constexpr float kFloorRestSpeed = 0.3f;
// 最初から満ちた状態で始める：先に進めるときの1歩（秒）と、歩数の上限（重くなりすぎないように）
constexpr float kPrewarmStep = 1.0f / 30.0f;
constexpr int   kMaxPrewarmSteps = 600;
// GPU のときは1歩ごとに描画側の計算が1回走るので、大きめの歩幅で進める
constexpr float kGpuPrewarmStep = 1.0f / 10.0f;

// インスタンスごとの一意な番号（描画側の GPU 資源と結び付ける）
std::atomic<uint64_t> gNextInstanceId{ 1 };
} // namespace

EmitterInstance::EmitterInstance(std::shared_ptr<const EmitterAsset> asset, uint32_t seed)
	: asset_(std::move(asset))
	, random_(seed)
	, noiseSeed_(random_.NextSeed())
	, instanceId_(gNextInstanceId.fetch_add(1))
	, gpuSeed_(random_.NextSeed())
{
}

bool EmitterInstance::IsGpu() const
{
	return gpuAllowed_ && asset_ && asset_->emitterSettings.simTarget == SimTarget::GPU;
}

float EmitterInstance::LongestLifetime() const
{
	const ParticleUpdateModule& u = asset_->particleUpdate;
	return u.lifeTimeRandom.useRandom ? (std::max)(u.lifeTimeRandom.minValue, u.lifeTimeRandom.maxValue) : u.lifeTime;
}

void EmitterInstance::RecordGpuSpawn(uint32_t count, const Vec3& from, const Vec3& to)
{
	if (count == 0 || !currentGpuStep_) { return; }
	currentGpuStep_->spawns.push_back({ count, from, to });
	gpuAliveUntil_ = (std::max)(gpuAliveUntil_, time_ + LongestLifetime());
}

void EmitterInstance::Play()
{
	playing_ = true;
	++ribbonStrip_; // 止めていた間の前後を帯でつながない
	emitTimer_ = 0.0f;
	playTime_ = 0.0f;
	burstsDoneUntil_ = -1.0f;
	hasLastSpawnPosition_ = false;
}

void EmitterInstance::Prewarm()
{
	if (!asset_) { return; }
	const PrewarmFeature& f = asset_->emitterSpawn.prewarm;
	if (!f.enabled || f.time <= 0.0f) { return; }
	const float step = IsGpu() ? kGpuPrewarmStep : kPrewarmStep;
	const int steps = (std::min)(static_cast<int>(std::ceil(f.time / step)), kMaxPrewarmSteps);
	for (int i = 0; i < steps; ++i) {
		Update(step);
	}
	// 先に進めた間のできごとはゲームにもサブエミッタにも渡さない
	events_.clear();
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
	gpuPendingReset_ = true;
	gpuAliveUntil_ = 0.0f;
}

void EmitterInstance::Update(float dt)
{
	events_.clear();
	if (!asset_) { return; }

	// CPU ⇔ GPU が切り替わったら（エディタで変えたときなど）、それまでの粒は消す
	const bool gpu = IsGpu();
	if (gpu != gpuActive_) {
		particles_.clear();
		gpuPendingReset_ = true;
		gpuAliveUntil_ = 0.0f;
		gpuActive_ = gpu;
	}

	UpdateEventFlags();
	time_ += dt;
	if (!gpu) {
		UpdateSpawn(dt);
		UpdateParticles(dt);
		return;
	}

	// GPU：発生の要求だけ記録し、粒の計算は描画側に任せる
	GpuStep step;
	step.serial = ++gpuSerial_;
	step.dt = dt;
	step.time = time_;
	step.reset = gpuPendingReset_;
	step.params = params_;
	step.inheritedVelocity = inheritedVelocity_;
	gpuPendingReset_ = false;
	gpuSteps_.push_back(std::move(step));
	currentGpuStep_ = &gpuSteps_.back();
	UpdateSpawn(dt);
	currentGpuStep_->transform = transform_;
	currentGpuStep_ = nullptr;
	while (gpuSteps_.size() > kMaxGpuSteps) {
		// 捨てる更新に「消す」が入っていたら、次へ持ち越す
		const bool reset = gpuSteps_.front().reset;
		gpuSteps_.pop_front();
		if (reset) { gpuSteps_.front().reset = true; }
	}
}

void EmitterInstance::SpawnBurst()
{
	if (!asset_) { return; }
	SpawnCount(ScaleCount(static_cast<float>(asset_->emitterSpawn.count)));
}

void EmitterInstance::SpawnCount(uint32_t count)
{
	if (currentGpuStep_) {
		RecordGpuSpawn(count, transform_.translate, transform_.translate);
		return;
	}
	particles_.reserve(particles_.size() + count);
	for (uint32_t i = 0; i < count; ++i) {
		AddParticle(MakeParticle(transform_.translate));
	}
}

uint32_t EmitterInstance::ScaleCount(float count)
{
	float scaled = count * (std::max)(params_.count, 0.0f);
	const SpawnRateCurveFeature& rate = asset_->emitterSpawn.rateCurve;
	if (rate.enabled && rate.duration > 0.0f) {
		float t = playTime_ / rate.duration;
		t = rate.loop ? t - std::floor(t) : (std::min)(t, 1.0f);
		scaled *= (std::max)(rate.curve.Evaluate(t), 0.0f);
	}
	const float whole = std::floor(scaled);
	const bool extra = random_.Range(0.0f, 1.0f) < scaled - whole;
	return static_cast<uint32_t>(whole) + (extra ? 1u : 0u);
}

void EmitterInstance::UpdateTimedBursts()
{
	// 前のフレームから今までの間にある時刻の分を出す（同じ時刻は1回だけ）
	float last = 0.0f;
	for (const TimedBurst& b : asset_->emitterSpawn.bursts.bursts) {
		if (b.time > burstsDoneUntil_ && b.time <= playTime_) {
			SpawnCount(ScaleCount(static_cast<float>(b.count)));
		}
		last = (std::max)(last, b.time);
	}
	burstsDoneUntil_ = playTime_;
	if (playTime_ >= last) {
		playing_ = false;
	}
}

void EmitterInstance::UpdateSpawn(float dt)
{
	if (!playing_) {
		hasLastSpawnPosition_ = false;
		return;
	}

	const EmitterSpawnModule& spawn = asset_->emitterSpawn;
	playTime_ += dt;
	if (spawn.byDistance.enabled) {
		SpawnAlongPath();
		if (spawn.byDistance.distanceOnly) { return; }
	}
	if (spawn.bursts.enabled) {
		UpdateTimedBursts();
		return;
	}
	emitTimer_ += dt;

	// frequency 0 以下 → 毎フレーム発生（時間が進まないフレーム＝ヒットストップ・一時停止では同じ所に重ねて出さない）
	if (spawn.frequency <= 0.0f) {
		if (dt <= 0.0f) { return; }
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

	// 数の倍率が大きいほど間隔を詰める
	const float countScale = (std::max)(params_.count, 0.0f);
	if (countScale <= 0.0f) {
		lastSpawnPosition_ = current;
		return;
	}
	const float spacing = (std::max)(asset_->emitterSpawn.byDistance.spacing / countScale, kMinSpawnSpacing);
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
	const float firstAlong = along;
	while (along <= distance && spawned < kMaxDistanceSpawnPerFrame) {
		if (!currentGpuStep_) {
			AddParticle(MakeParticle(lastSpawnPosition_ + delta * (along / distance)));
		}
		along += spacing;
		++spawned;
	}
	if (currentGpuStep_ && spawned > 0) {
		// 等間隔なので、最初と最後の点だけ渡せば GPU 側で並べられる
		const float lastAlong = firstAlong + spacing * static_cast<float>(spawned - 1);
		RecordGpuSpawn(static_cast<uint32_t>(spawned),
			lastSpawnPosition_ + delta * (firstAlong / distance), lastSpawnPosition_ + delta * (lastAlong / distance));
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
	const Vec3 rotate = SimulationRotation(asset_->emitterSpawn, transform_.rotate);
	offset = RotateEuler(RotateEuler(offset, tilt), rotate);
	direction = RotateEuler(RotateEuler(direction, tilt), rotate);
}

bool EmitterInstance::ApplyVortex(Particle& p, float dt, const Vec3& center, const Vec3& axis) const
{
	const VortexFeature& v = asset_->particleUpdate.vortex;

	// 回す：中心を通る軸のまわりに位置を回し、速度の向きも一緒に回す（ずれが溜まらない）
	if (v.orbitSpeed != 0.0f) {
		const float angle = v.orbitSpeed * kTwoPi * dt;
		p.position = center + RotateAroundAxis(p.position - center, axis, angle);
		p.velocity = RotateAroundAxis(p.velocity, axis, angle);
	}

	// 引き寄せる：中心へ向かって pullSpeed で近づける（行き過ぎない）
	const Vec3 toCenter = center - p.position;
	const float distance = Length(toCenter);
	if (v.pullSpeed != 0.0f && distance > 0.0f) {
		const float step = v.pullSpeed * dt;
		if (step >= distance) {
			p.position = center;
		}
		else {
			p.position += toCenter * (step / distance);
		}
	}

	if (v.killAtCenter && Length(center - p.position) <= kVortexArriveDistance) {
		return false;
	}
	return true;
}

void EmitterInstance::UpdateEventFlags()
{
	recordSpawn_ = recordDeath_ = recordFloorHit_ = false;
	const NotifyFeature& notify = asset_->notify;
	if (notify.enabled) {
		recordSpawn_ = notify.onSpawn;
		recordDeath_ = notify.onDeath;
		recordFloorHit_ = notify.onFloorHit;
	}
	const SubEmitterFeature& sub = asset_->subEmitters;
	if (!sub.enabled) { return; }
	for (const SubEmitterEntry& e : sub.entries) {
		switch (e.trigger) {
		case SubEmitterTrigger::OnDeath:    recordDeath_ = true; break;
		case SubEmitterTrigger::WhileAlive: recordSpawn_ = true; break;
		case SubEmitterTrigger::OnFloorHit: recordFloorHit_ = true; break;
		case SubEmitterTrigger::Count:      break;
		}
	}
}

void EmitterInstance::AddParticle(Particle p)
{
	p.id = nextParticleId_++;
	if (nextParticleId_ == 0) { nextParticleId_ = 1; } // 0 は「なし」に使う
	if (recordSpawn_) { RecordEvent(ParticleEventType::Spawned, p); }
	particles_.push_back(p);
}

void EmitterInstance::RecordEvent(ParticleEventType type, const Particle& p)
{
	ParticleEvent e;
	e.type = type;
	e.particleId = p.id;
	e.position = ToWorld(p.position);
	e.velocity = RotatesInLocalSpace(asset_->emitterSpawn) ? RotateEuler(p.velocity, transform_.rotate) : p.velocity;
	events_.push_back(e);
}

Vec3 EmitterInstance::ToWorld(const Vec3& position) const
{
	if (!asset_ || !asset_->emitterSpawn.useLocalSpace) { return position; }
	const Vec3 rotated = RotatesInLocalSpace(asset_->emitterSpawn) ? RotateEuler(position, transform_.rotate) : position;
	return rotated + transform_.translate;
}

bool EmitterInstance::ApplyFloor(Particle& p, float floorY, bool& hit) const
{
	hit = false;
	if (p.position.y >= floorY) { return true; }

	const FloorCollisionFeature& f = asset_->particleUpdate.floor;
	// 静止中（重力で毎フレーム少しだけめり込む）の接触はできごとに数えない
	hit = f.killOnHit || -p.velocity.y >= kFloorRestSpeed;
	if (f.killOnHit) {
		p.position.y = floorY;
		return false;
	}

	p.position.y = floorY;
	if (p.velocity.y < 0.0f) {
		const float bounced = -p.velocity.y * std::clamp(f.bounce, 0.0f, 1.0f);
		p.velocity.y = bounced < kFloorRestSpeed ? 0.0f : bounced;
		const float keep = 1.0f - std::clamp(f.friction, 0.0f, 1.0f);
		p.velocity.x *= keep;
		p.velocity.z *= keep;
	}
	return true;
}

Particle EmitterInstance::MakeParticle(const Vec3& worldOrigin)
{
	const EmitterSpawnModule& spawn = asset_->emitterSpawn;
	const ParticleSpawnModule& pSpawn = asset_->particleSpawn;
	const ParticleUpdateModule& update = asset_->particleUpdate;

	Particle p{};

	// ローカル空間ならエミッタ基準の相対座標、ワールド空間ならそのまま
	Vec3 pos = spawn.useLocalSpace ? worldOrigin - transform_.translate : worldOrigin;
	// 回転にもついていくローカル空間は、エミッタの回転を含まない座標（移動距離ごとに出した点を戻す）
	if (RotatesInLocalSpace(spawn)) { pos = InverseRotateEuler(pos, transform_.rotate); }
	if (spawn.useRandomPosition) {
		pos.x += random_.Range(-kRandomPositionExtent, kRandomPositionExtent);
		pos.y += random_.Range(-kRandomPositionExtent, kRandomPositionExtent);
		pos.z += random_.Range(-kRandomPositionExtent, kRandomPositionExtent);
	}
	// エミッタの向きに合わせるときは、ずれ・速度をエミッタの回転で回す（ローカル空間で回転についていくときは描くときに回す）
	const bool follow = spawn.followEmitterRotation;
	const Vec3 rotate = SimulationRotation(spawn, transform_.rotate);
	const Vec3 spawnOffset = random_.Pick(pSpawn.initialOffsetRandom, pSpawn.initialOffset);
	pos += follow ? RotateEuler(spawnOffset, rotate) : spawnOffset;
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

	p.scale = random_.Pick(pSpawn.initialScaleRandom, pSpawn.initialScale) * params_.size;
	p.rotation = random_.Pick(pSpawn.initialRotateRandom, pSpawn.initialRotate);
	p.color = asset_->render.color;
	if (asset_->render.colorRandom.enabled) {
		p.color = Lerp(asset_->render.color, asset_->render.colorRandom.otherColor, random_.Range(0.0f, 1.0f));
	}
	p.initialScale = p.scale;
	p.initialColor = p.color;
	p.ribbonStrip = ribbonStrip_;
	const RibbonFeature& ribbon = asset_->render.ribbon;
	if (ribbon.enabled && ribbon.facing != RibbonFacing::Camera) {
		const Vec3 localAxis = ribbon.facing == RibbonFacing::EmitterX ? Vec3{ 1.0f, 0.0f, 0.0f }
			: ribbon.facing == RibbonFacing::EmitterY ? Vec3{ 0.0f, 1.0f, 0.0f }
			: Vec3{ 0.0f, 0.0f, 1.0f };
		p.ribbonAxis = RotateEuler(localAxis, rotate);
	}
	p.color = Multiply(p.color, params_.color);

	const Vec3 velocity = random_.Pick(update.velocityRandom, update.velocity);
	p.velocity = ((follow ? RotateEuler(velocity, rotate) : velocity) + outward) * params_.speed + inheritedVelocity_;
	p.rotationSpeed = random_.Pick(update.rotationRandom, update.rotationSpeed);
	p.scaleSpeed = random_.Pick(update.scaleRandom, update.scaleSpeed) * params_.size;

	p.life = 0.0f;
	p.maxLife = random_.Pick(update.lifeTimeRandom, update.lifeTime);
	p.active = true;
	return p;
}

void EmitterInstance::UpdateParticles(float dt)
{
	const ParticleUpdateModule& update = asset_->particleUpdate;
	const RenderModule& render = asset_->render;
	const bool localSpace = asset_->emitterSpawn.useLocalSpace;

	// 渦の中心と軸（粒子と同じ座標系で。ローカル空間ならエミッタ基準）
	Vec3 vortexCenter{};
	Vec3 vortexAxis = kUp;
	if (update.vortex.enabled) {
		const Vec3 rotate = SimulationRotation(asset_->emitterSpawn, transform_.rotate);
		vortexCenter = RotateEuler(update.vortex.centerOffset, rotate);
		if (!localSpace) { vortexCenter += transform_.translate; }
		vortexAxis = RotateEuler(RotateEuler(kUp, update.vortex.axisTilt * kDegToRad), rotate);
	}
	// 床の高さ（粒子と同じ座標系で）
	float floorY = 0.0f;
	if (update.floor.enabled) {
		const float worldFloor = update.floor.height + (update.floor.relativeToEmitter ? transform_.translate.y : 0.0f);
		floorY = localSpace ? worldFloor - transform_.translate.y : worldFloor;
	}

	for (Particle& p : particles_) {
		if (!p.active) { continue; }

		p.life += dt;
		if (p.life >= p.maxLife) {
			p.active = false;
			if (recordDeath_) { RecordEvent(ParticleEventType::Died, p); }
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
		p.position += (p.velocity * update.speedCurve.Evaluate(age) + flow) * dt;
		if (update.vortex.enabled && !ApplyVortex(p, dt, vortexCenter, vortexAxis)) {
			p.active = false;
			if (recordDeath_) { RecordEvent(ParticleEventType::Died, p); }
			continue;
		}
		// 床は「動いた直後・今回の重力を足す前」に判定する。
		// 重力の後だと、床で止まっている粒も毎フレーム少しだけ落ちる速さを持つため「当たった」と数えてしまう
		if (update.floor.enabled) {
			bool hit = false;
			const bool alive = ApplyFloor(p, floorY, hit);
			if (hit && recordFloorHit_) { RecordEvent(ParticleEventType::HitFloor, p); }
			if (!alive) {
				p.active = false;
				if (recordDeath_) { RecordEvent(ParticleEventType::Died, p); }
				continue;
			}
		}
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
		p.color = Multiply(color, params_.color);
	}

	// 死んだ粒子をまとめて削除
	particles_.erase(
		std::remove_if(particles_.begin(), particles_.end(),
			[](const Particle& p) { return !p.active; }),
		particles_.end());
}

} // namespace jparticle
