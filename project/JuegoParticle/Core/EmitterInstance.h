#pragma once
#include "EffectParams.h"
#include "EmitterAsset.h"
#include "Particle.h"
#include "Random.h"

#include <memory>
#include <vector>

namespace jparticle {

// 粒のできごと（サブエミッタ用）。位置はワールド座標
enum class ParticleEventType {
	Spawned,  // 生まれた
	Died,     // 消えた（寿命・中心到着・床で消える）
	HitFloor, // 床に当たった
};

struct ParticleEvent {
	ParticleEventType type = ParticleEventType::Died;
	uint32_t particleId = 0;
	Vec3 position{};
	Vec3 velocity{};
};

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

	// count 個を即座に発生させる（再生ごとの数の倍率・発生量カーブも掛かる）
	void SpawnBurst();

	// 「最初から満ちた状態で始める」が付いていれば、その秒数ぶん先に進めておく（再生開始直後に呼ぶ）
	void Prewarm();

	// 再生ごとの上書き値
	void SetParams(const EffectParams& params) { params_ = params; }
	const EffectParams& GetParams() const { return params_; }

	// ----- 参照 -----
	const EmitterAsset* GetAsset() const { return asset_.get(); }
	const std::vector<Particle>& GetParticles() const { return particles_; }

	// 直前の Update で起きた粒のできごと（アセットがサブエミッタか「ゲームに知らせる」を使うときだけ記録する）
	const std::vector<ParticleEvent>& GetEvents() const { return events_; }

	// 粒子座標（ローカル空間ならエミッタ基準）→ ワールド座標
	Vec3 ToWorld(const Vec3& position) const;

	// 新しく出す粒に足す速度（サブエミッタが親の粒の速度を引き継ぐとき用）
	void SetInheritedVelocity(const Vec3& velocity) { inheritedVelocity_ = velocity; }

	// アセットを差し替える（エディタでのリロード用）
	void SetAsset(std::shared_ptr<const EmitterAsset> asset) { asset_ = std::move(asset); }

private:
	void UpdateSpawn(float dt);
	void UpdateTimedBursts();
	void SpawnAlongPath();
	void SpawnCount(uint32_t count);
	// 数の倍率を掛けて、端数は確率で丸める（0.3 個 → 30% で 1 個）
	uint32_t ScaleCount(float count);
	void UpdateParticles(float dt);
	// 渦・引き寄せ / 床。粒が消えるべきなら false
	bool ApplyVortex(Particle& p, float dt, const Vec3& center, const Vec3& axis) const;
	// hit: 床に当たった（静止中の小さな接触は含まない）
	bool ApplyFloor(Particle& p, float floorY, bool& hit) const;
	// 粒を加える（ID を振り、必要なら「生まれた」を記録する）
	void AddParticle(Particle p);
	void RecordEvent(ParticleEventType type, const Particle& p);
	// このフレームに記録するできごとの種類（アセットのサブエミッタ設定から決める）
	void UpdateEventFlags();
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
	float playTime_ = 0.0f;  // Play からの経過時間（決まった時刻の発生・発生量カーブ用）
	float burstsDoneUntil_ = -1.0f; // 決まった時刻の発生：この時刻までは出し終えた
	EffectParams params_;

	// 移動距離ごとの発生
	Vec3  lastSpawnPosition_{};
	bool  hasLastSpawnPosition_ = false;
	float distanceSinceSpawn_ = 0.0f;

	// サブエミッタ用
	std::vector<ParticleEvent> events_;
	uint32_t nextParticleId_ = 1;
	Vec3 inheritedVelocity_{};
	bool recordSpawn_ = false;
	bool recordDeath_ = false;
	bool recordFloorHit_ = false;
	bool  playing_ = true;
	bool  visible_ = true;
};

} // namespace jparticle
