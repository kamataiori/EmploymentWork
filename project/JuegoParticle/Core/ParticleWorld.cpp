#include "ParticleWorld.h"

#include <algorithm>
#include <random>

namespace jparticle {

ParticleWorld::ParticleWorld(const AssetLibrary& library)
	: library_(library)
	, random_(std::random_device{}())
{
}

EffectHandle ParticleWorld::PlaySystem(const std::string& systemName, const Transform& transform, Lifetime lifetime)
{
	std::shared_ptr<const SystemAsset> asset = library_.FindSystem(systemName);
	if (!asset) {
		library_.Log("[jparticle] PlaySystem : system not found : " + systemName);
		return {};
	}
	return Spawn(std::move(asset), transform, lifetime);
}

EffectHandle ParticleWorld::PlayEmitter(const std::string& emitterName, const Transform& transform, Lifetime lifetime)
{
	if (!library_.FindEmitter(emitterName)) {
		library_.Log("[jparticle] PlayEmitter : emitter not found : " + emitterName);
		return {};
	}
	// エミッタ1個・即時再生・長さ無制限の System として包む
	auto asset = std::make_shared<SystemAsset>();
	asset->name = emitterName;
	EmitterSlot slot;
	slot.emitterName = emitterName;
	asset->emitters.push_back(slot);
	return Spawn(std::move(asset), transform, lifetime);
}

EffectHandle ParticleWorld::Spawn(std::shared_ptr<const SystemAsset> asset, const Transform& transform, Lifetime lifetime)
{
	Entry entry;
	entry.id = nextId_++;
	if (nextId_ == 0) { nextId_ = 1; } // 0 は無効値なので飛ばす
	entry.lifetime = lifetime;
	entry.instance = std::make_unique<SystemInstance>(std::move(asset), library_, random_.NextSeed());
	entry.instance->SetTransform(transform);
	entry.instance->Play();

	const EffectHandle handle{ entry.id };
	entries_.push_back(std::move(entry));
	return handle;
}

SystemInstance* ParticleWorld::Find(EffectHandle handle)
{
	for (Entry& e : entries_) {
		if (e.id == handle.id) { return e.instance.get(); }
	}
	return nullptr;
}

const SystemInstance* ParticleWorld::Find(EffectHandle handle) const
{
	for (const Entry& e : entries_) {
		if (e.id == handle.id) { return e.instance.get(); }
	}
	return nullptr;
}

void ParticleWorld::Destroy(EffectHandle handle)
{
	entries_.erase(
		std::remove_if(entries_.begin(), entries_.end(),
			[handle](const Entry& e) { return e.id == handle.id; }),
		entries_.end());
}

void ParticleWorld::Clear()
{
	entries_.clear();
}

void ParticleWorld::Release(EffectHandle handle)
{
	for (Entry& e : entries_) {
		if (e.id == handle.id) {
			e.instance->Stop();
			e.lifetime = Lifetime::AutoRelease;
			return;
		}
	}
}

void ParticleWorld::Update(float dt)
{
	for (Entry& e : entries_) {
		e.instance->Update(dt);
	}

	// 終わった AutoRelease インスタンスを片付ける
	entries_.erase(
		std::remove_if(entries_.begin(), entries_.end(),
			[](const Entry& e) {
				return e.lifetime == Lifetime::AutoRelease && !e.instance->IsAlive();
			}),
		entries_.end());
}

} // namespace jparticle
