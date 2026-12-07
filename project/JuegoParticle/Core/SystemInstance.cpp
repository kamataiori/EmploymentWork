#include "SystemInstance.h"
#include "AssetLibrary.h"

#include <algorithm>
#include <unordered_map>

namespace jparticle {

SystemInstance::SystemInstance(std::shared_ptr<const SystemAsset> asset, const AssetLibrary& library, uint32_t seed)
	: asset_(std::move(asset))
	, library_(&library)
	, random_(seed)
{
	if (!asset_) { return; }

	Random& seeds = random_;
	slots_.reserve(asset_->emitters.size());
	for (const EmitterSlot& slot : asset_->emitters) {
		std::shared_ptr<const EmitterAsset> emitterAsset = library.FindEmitter(slot.emitterName);
		if (!emitterAsset) {
			library.Log("[jparticle] system '" + asset_->name + "' : emitter not found : " + slot.emitterName);
			continue;
		}
		SlotState state;
		state.setting = slot;
		state.emitter = std::make_unique<EmitterInstance>(std::move(emitterAsset), seeds.NextSeed());
		// startTime に達するまでは止めておく
		state.emitter->Stop();
		slots_.push_back(std::move(state));
	}
}

void SystemInstance::SetTransform(const Transform& transform)
{
	transform_ = transform;
	for (SlotState& s : slots_) {
		s.emitter->SetTransform(transform);
	}
}

void SystemInstance::SetParams(const EffectParams& params)
{
	params_ = params;
	for (SlotState& s : slots_) { s.emitter->SetParams(params); }
	for (SubState& s : subs_) { s.emitter->SetParams(params); }
}

void SystemInstance::CollectNotifications(const EmitterInstance& emitter, float& cooldown, float dt)
{
	cooldown -= dt;
	const EmitterAsset* asset = emitter.GetAsset();
	if (!asset || !asset->notify.enabled) { return; }
	const NotifyFeature& f = asset->notify;
	for (const ParticleEvent& event : emitter.GetEvents()) {
		if (cooldown > 0.0f) { return; }
		EffectEvent out;
		switch (event.type) {
		case ParticleEventType::Spawned:
			if (!f.onSpawn) { continue; }
			out.type = EffectEventType::ParticleSpawned;
			break;
		case ParticleEventType::Died:
			if (!f.onDeath) { continue; }
			out.type = EffectEventType::ParticleDied;
			break;
		case ParticleEventType::HitFloor:
			if (!f.onFloorHit) { continue; }
			out.type = EffectEventType::ParticleHitFloor;
			break;
		}
		out.effectName = asset_ ? asset_->name : std::string();
		out.tag = f.tag;
		out.position = event.position;
		out.velocity = event.velocity;
		notifications_.push_back(std::move(out));
		cooldown = f.minInterval;
	}
}

void SystemInstance::RewindSlots()
{
	time_ = 0.0f;
	subs_.clear();
	for (SlotState& s : slots_) {
		s.played = false;
		s.stopped = false;
		s.emitter->Reset();
		s.emitter->Stop();
	}
}

void SystemInstance::Play()
{
	RewindSlots();
	playing_ = true;
}

void SystemInstance::Stop()
{
	playing_ = false;
	for (SlotState& s : slots_) {
		s.emitter->Stop();
	}
}

void SystemInstance::Reset()
{
	RewindSlots();
	playing_ = false;
}

void SystemInstance::SetEmitting(bool emitting)
{
	for (SlotState& s : slots_) {
		// 開始・自動停止のタイムライン判定を済んだ扱いにして、以後は手動制御に任せる
		s.played = true;
		s.stopped = true;
		if (emitting) {
			// Play は発生タイマーを戻すので、止まっているときだけ呼ぶ
			if (!s.emitter->IsPlaying()) { s.emitter->Play(); }
		}
		else {
			s.emitter->Stop();
		}
	}
}

bool SystemInstance::IsAlive() const
{
	// 長さ付きで再生中なら、終了（またはループ）時刻まで生きている
	if (playing_ && asset_ && asset_->HasDuration()) { return true; }

	for (const SlotState& s : slots_) {
		// まだ startTime に達していないスロットがある
		if (playing_ && !s.played) { return true; }
		// 発生中 or 粒子が残っている
		if (s.emitter->IsAlive()) { return true; }
	}
	return !subs_.empty();
}

void SystemInstance::Update(float dt)
{
	if (playing_) {
		time_ += dt;

		for (SlotState& s : slots_) {
			const EmitterSlot& setting = s.setting;

			// startTime に達したら Play
			if (!s.played && time_ >= setting.startTime) {
				if (setting.autoPlay) {
					s.emitter->Reset();
					s.emitter->Play();
					s.emitter->Prewarm();
				}
				s.played = true;
			}

			// startTime + duration で自動停止
			if (s.played && !s.stopped && setting.HasDuration()
				&& time_ >= setting.startTime + setting.duration) {
				s.emitter->Stop();
				s.stopped = true;
			}
		}

		// System 全体の長さに達したらループ or 終了
		if (asset_ && asset_->HasDuration() && time_ >= asset_->duration) {
			if (asset_->loop) {
				Play();
			}
			else {
				// 旧実装は System だけ止めて Emitter は鳴り続けていた。
				// 自動解放できるよう、Emitter の発生も止める（既存粒子は寿命まで残る）
				Stop();
			}
		}
	}

	// シミュレーションは停止中も回す（残った粒子を寿命まで動かす）
	notifications_.clear();
	for (SlotState& s : slots_) {
		s.emitter->Update(dt);
		CollectNotifications(*s.emitter, s.notifyCooldown, dt);
	}

	UpdateSubEmitters(dt);
}

void SystemInstance::UpdateSubEmitters(float dt)
{
	// ----- 既にあるサブエミッタ：ついていく・時間で止める・動かす -----
	// ついていく相手の粒を ID で引けるようにする（相手ごとに1回だけ作る）
	std::unordered_map<const EmitterInstance*, std::unordered_map<uint32_t, Vec3>> particlePositions;
	for (SubState& s : subs_) {
		if (s.parent) {
			auto it = particlePositions.find(s.parent);
			if (it == particlePositions.end()) {
				auto& positions = particlePositions[s.parent];
				for (const Particle& p : s.parent->GetParticles()) {
					positions[p.id] = s.parent->ToWorld(p.position);
				}
				it = particlePositions.find(s.parent);
			}
			const auto found = it->second.find(s.parentParticleId);
			if (found != it->second.end()) {
				Transform t = s.emitter->GetTransform();
				t.translate = found->second;
				s.emitter->SetTransform(t);
			}
			else {
				// 粒が消えた：発生を止め、残った粒が消えるのを待つ
				s.emitter->Stop();
				s.parent = nullptr;
			}
		}
		if (s.stopTimer >= 0.0f) {
			s.stopTimer -= dt;
			if (s.stopTimer < 0.0f) { s.emitter->Stop(); }
		}
		s.emitter->SetVisible(s.root->IsVisible());
		s.emitter->Update(dt);
		CollectNotifications(*s.emitter, s.notifyCooldown, dt);
	}

	// ----- 今回のできごとから新しいサブエミッタを作る -----
	std::vector<SubState> pending;
	for (SlotState& s : slots_) {
		SpawnSubEmitters(*s.emitter, s.emitter.get(), 1, pending);
	}
	for (const SubState& s : subs_) {
		SpawnSubEmitters(*s.emitter, s.root, s.depth + 1, pending);
	}

	// ----- 終わったものを片付ける -----
	const auto finished = [](const SubState& s) { return !s.parent && !s.emitter->IsAlive(); };
	for (const SubState& s : subs_) {
		if (!finished(s)) { continue; }
		// 片付けるものについていっているサブエミッタは、相手を失う
		for (SubState& other : subs_) {
			if (other.parent == s.emitter.get()) {
				other.parent = nullptr;
				other.emitter->Stop();
			}
		}
		for (SubState& other : pending) {
			if (other.parent == s.emitter.get()) {
				other.parent = nullptr;
				other.emitter->Stop();
			}
		}
	}
	subs_.erase(std::remove_if(subs_.begin(), subs_.end(), finished), subs_.end());

	for (SubState& s : pending) {
		if (subs_.size() >= kMaxSubEmitters) { break; }
		subs_.push_back(std::move(s));
	}
}

void SystemInstance::SpawnSubEmitters(const EmitterInstance& source, const EmitterInstance* root, int depth, std::vector<SubState>& pending)
{
	const EmitterAsset* asset = source.GetAsset();
	if (!asset || !asset->subEmitters.enabled || source.GetEvents().empty()) { return; }
	if (depth > kMaxSubEmitterDepth || !library_) { return; }

	for (const ParticleEvent& event : source.GetEvents()) {
		for (const SubEmitterEntry& entry : asset->subEmitters.entries) {
			const bool matches =
				(entry.trigger == SubEmitterTrigger::OnDeath && event.type == ParticleEventType::Died) ||
				(entry.trigger == SubEmitterTrigger::WhileAlive && event.type == ParticleEventType::Spawned) ||
				(entry.trigger == SubEmitterTrigger::OnFloorHit && event.type == ParticleEventType::HitFloor);
			if (!matches) { continue; }
			if (subs_.size() + pending.size() >= kMaxSubEmitters) { return; }
			if (entry.chance < 1.0f && random_.Range(0.0f, 1.0f) >= entry.chance) { continue; }

			std::shared_ptr<const EmitterAsset> subAsset = library_->FindEmitter(entry.emitterName);
			if (!subAsset) { continue; }
			const bool repeats = subAsset->emitterSpawn.repeat || subAsset->emitterSpawn.byDistance.enabled;

			SubState state;
			state.emitter = std::make_unique<EmitterInstance>(std::move(subAsset), random_.NextSeed());
			Transform t = transform_;
			t.translate = event.position;
			state.emitter->SetTransform(t);
			state.emitter->SetInheritedVelocity(event.velocity * entry.inheritVelocity);
			state.emitter->SetParams(params_);
			// サブエミッタは数が多く短命なので、GPU 指定でも CPU で動かす
			state.emitter->SetGpuAllowed(false);
			state.emitter->SetVisible(root->IsVisible());
			state.emitter->Play();
			state.root = root;
			state.depth = depth;
			if (entry.trigger == SubEmitterTrigger::WhileAlive) {
				state.parent = &source;
				state.parentParticleId = event.particleId;
			}
			else if (repeats) {
				state.stopTimer = entry.emitDuration;
			}
			pending.push_back(std::move(state));
		}
	}
}

} // namespace jparticle
