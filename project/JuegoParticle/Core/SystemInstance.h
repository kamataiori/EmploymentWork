#pragma once
#include "EmitterInstance.h"
#include "SystemAsset.h"

#include <memory>
#include <vector>

namespace jparticle {

class AssetLibrary;

// ===============================================
// SystemInstance
// SystemAsset（設計図）を1回再生するための実行時オブジェクト。
// 自分の EmitterInstance を所有し、時間制御とシミュレーションの両方を行う。
//
// 旧 ParticleSystem との違い：
//  ・同じ System を同時に何個でも再生できる（旧実装は名前ごとに1つだけだった）
//  ・Emitter の所有権を自分で持つ（旧実装は ParticleManager が持っていた）
// ===============================================
class SystemInstance {
public:
	// 生成時に asset の各スロットから EmitterInstance を作る。
	// 見つからないエミッタ名のスロットはログを出してスキップする。
	SystemInstance(std::shared_ptr<const SystemAsset> asset, const AssetLibrary& library, uint32_t seed);

	// ----- 姿勢（全エミッタに伝える） -----
	void SetTransform(const Transform& transform);
	const Transform& GetTransform() const { return transform_; }

	// ----- 再生制御 -----
	void Play();  // 時間を 0 に戻して再生開始
	void Stop();  // 時間を止め、全エミッタの発生を止める（既存粒子は残る）
	void Reset(); // 時間を 0 に戻し、全粒子を消して停止
	bool IsPlaying() const { return playing_; }

	// タイムライン（開始時刻・自動停止）を使わず、全エミッタの発生を直接 ON/OFF する。
	// オーラのように「状態に応じて出したり止めたりする持続エフェクト」用。
	// 既存の粒子は消さない。一度呼ぶと、以後スロットの開始時刻による自動 Play は行わない。
	void SetEmitting(bool emitting);

	// まだ何かが起きうるか（終了時刻待ち / 未発火スロット / 発生中・粒子残り）
	// false になったインスタンスは ParticleWorld が自動解放できる
	bool IsAlive() const;

	// ----- 毎フレーム -----
	void Update(float dt);

	// ----- 参照 -----
	const SystemAsset* GetAsset() const { return asset_.get(); }
	float GetTime() const { return time_; }

	// 描画側が全エミッタを走査するためのアクセサ
	size_t GetEmitterCount() const { return slots_.size(); }
	const EmitterInstance& GetEmitter(size_t index) const { return *slots_[index].emitter; }
	EmitterInstance& GetEmitter(size_t index) { return *slots_[index].emitter; }

private:
	struct SlotState {
		EmitterSlot setting;                      // 生成時点のスロット設定のコピー
		std::unique_ptr<EmitterInstance> emitter;
		bool played = false;
		bool stopped = false;
	};

	void RewindSlots();

	std::shared_ptr<const SystemAsset> asset_;
	std::vector<SlotState> slots_;
	Transform transform_{};
	float time_ = 0.0f;
	bool  playing_ = false;
};

} // namespace jparticle
