#pragma once
#include "EmitterAsset.h"
#include "Particle.h"
#include "Random.h"

#include <memory>
#include <vector>

namespace jparticle {

// ===============================================
// EmitterInstance
// EmitterAsset（設計図）を元に粒子を発生・更新する実行時オブジェクト。
// 描画は行わない（描画側は GetParticles() を読むだけ）。
//
// アセットは shared_ptr で共有参照する。エディタでアセットを書き換えると
// 再生中のインスタンスにも即座に反映される。
// ===============================================
class EmitterInstance {
public:
	EmitterInstance(std::shared_ptr<const EmitterAsset> asset, uint32_t seed);

	// ----- 姿勢 -----
	void SetTransform(const Transform& transform) { transform_ = transform; }
	const Transform& GetTransform() const { return transform_; }

	// ----- 再生制御 -----
	void Play();  // 発生を開始（タイマーをリセット）
	void Stop();  // 発生を停止（既存の粒子は寿命まで動く）
	void Reset(); // 全粒子を消してタイマーをリセット
	bool IsPlaying() const { return playing_; }

	// 発生中、または生きている粒子が残っているか
	bool IsAlive() const { return playing_ || !particles_.empty(); }

	// 描画するか（シミュレーションは続ける）。エディタの表示切り替え・ソロ表示用
	void SetVisible(bool visible) { visible_ = visible; }
	bool IsVisible() const { return visible_; }

	// ----- 毎フレーム -----
	void Update(float dt);

	// count 個を即座に発生させる
	void SpawnBurst();

	// ----- 参照 -----
	const EmitterAsset* GetAsset() const { return asset_.get(); }
	const std::vector<Particle>& GetParticles() const { return particles_; }

	// アセットを差し替える（エディタでのリロード用）
	void SetAsset(std::shared_ptr<const EmitterAsset> asset) { asset_ = std::move(asset); }

private:
	void UpdateSpawn(float dt);
	void SpawnAlongPath();
	void UpdateParticles(float dt);
	// worldOrigin: 発生させるワールド座標（ふつうはエミッタの位置）
	Particle MakeParticle(const Vec3& worldOrigin);
	// 発生の形から、中心からのずれと外向きの向き（エミッタの回転込み）を決める
	void SampleShape(const SpawnShapeFeature& shape, Vec3& offset, Vec3& direction);

	std::shared_ptr<const EmitterAsset> asset_;
	Transform transform_{};
	std::vector<Particle> particles_;
	Random random_;
	uint32_t noiseSeed_ = 0; // カールノイズの模様（インスタンスごとに変える）

	float emitTimer_ = 0.0f;
	float time_ = 0.0f;      // 生成からの経過時間（ノイズの模様を流すのに使う）

	// 移動距離ごとの発生
	Vec3  lastSpawnPosition_{};
	bool  hasLastSpawnPosition_ = false;
	float distanceSinceSpawn_ = 0.0f;
	bool  playing_ = true;
	bool  visible_ = true;
};

} // namespace jparticle
