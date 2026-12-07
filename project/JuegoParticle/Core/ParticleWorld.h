#pragma once
#include "AssetLibrary.h"
#include "EffectHandle.h"
#include "SystemInstance.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace jparticle {

// インスタンスの寿命の扱い
enum class Lifetime {
	AutoRelease, // 再生が終わり粒子が無くなったら自動で消える（単発エフェクト向け）
	Manual,      // Destroy するまで残る（Play/Stop を繰り返す持続エフェクト向け）
};

// ===============================================
// ParticleWorld
// 再生中のエフェクト（SystemInstance）を所有して毎フレーム更新する。
// 描画は行わない。描画側は ForEachEmitter で粒子を読む。
//
// 単体エミッタの再生も、エミッタ1個だけの System として扱う。
// ===============================================
class ParticleWorld {
public:
	explicit ParticleWorld(const AssetLibrary& library);

	// ----- 再生 -----
	// System アセットを再生する。見つからなければ無効ハンドル
	// params: 再生ごとの上書き値（色・大きさ・速さ・数の倍率）
	EffectHandle PlaySystem(const std::string& systemName, const Transform& transform,
		Lifetime lifetime = Lifetime::AutoRelease, const EffectParams& params = {});
	// Emitter アセットを単体で再生する。見つからなければ無効ハンドル
	EffectHandle PlayEmitter(const std::string& emitterName, const Transform& transform,
		Lifetime lifetime = Lifetime::AutoRelease, const EffectParams& params = {});

	// ----- 操作 -----
	SystemInstance* Find(EffectHandle handle);
	const SystemInstance* Find(EffectHandle handle) const;
	void Destroy(EffectHandle handle); // 即座に消す
	void Clear();                      // 全部消す

	// 発生を止め、残った粒子が消えたら自動で片付ける（Manual のエフェクトを手放すとき用）
	void Release(EffectHandle handle);

	// ----- 毎フレーム -----
	void Update(float dt);

	// 直前の Update で起きたできごと（エフェクトの終了・「ゲームに知らせる」を付けた Emitter の粒）。
	// 次の Update まで有効
	const std::vector<EffectEvent>& GetEvents() const { return events_; }

	// ----- 描画側向け -----
	// fn(const EmitterInstance&, const SystemInstance&) を全エミッタについて呼ぶ
	template <class Fn>
	void ForEachEmitter(Fn&& fn) const
	{
		for (const Entry& e : entries_) {
			for (size_t i = 0; i < e.instance->GetEmitterCount(); ++i) {
				fn(e.instance->GetEmitter(i), *e.instance);
			}
			for (size_t i = 0; i < e.instance->GetSubEmitterCount(); ++i) {
				fn(e.instance->GetSubEmitter(i), *e.instance);
			}
		}
	}

	size_t GetInstanceCount() const { return entries_.size(); }

	// 乱数シードを固定する（再現性が必要なとき）
	void SetSeed(uint32_t seed) { random_ = Random(seed); }

private:
	struct Entry {
		uint32_t id = 0;
		Lifetime lifetime = Lifetime::AutoRelease;
		std::unique_ptr<SystemInstance> instance;
	};

	EffectHandle Spawn(std::shared_ptr<const SystemAsset> asset, const Transform& transform, Lifetime lifetime,
		const EffectParams& params);

	const AssetLibrary& library_;
	std::vector<Entry> entries_;
	std::vector<EffectEvent> events_;
	Random random_;
	uint32_t nextId_ = 1;
};

} // namespace jparticle
