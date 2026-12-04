#include "SystemInstance.h"
#include "AssetLibrary.h"

namespace jparticle {

SystemInstance::SystemInstance(std::shared_ptr<const SystemAsset> asset, const AssetLibrary& library, uint32_t seed)
	: asset_(std::move(asset))
{
	if (!asset_) { return; }

	Random seeds(seed);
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

void SystemInstance::RewindSlots()
{
	time_ = 0.0f;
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
	return false;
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
	for (SlotState& s : slots_) {
		s.emitter->Update(dt);
	}
}

} // namespace jparticle
