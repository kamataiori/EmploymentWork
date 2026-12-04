#pragma once
// ===============================================
// GameParticles
// ゲーム（JuegoEngine のシーン）でパーティクルを使うための窓口。シーンごとに1つ持つ。
//
// 旧 ParticleManager との違い：
//  ・オブジェクトごとに ParticleManager（PSO×6）を作らない。シーンに1つだけ
//  ・更新はシーンが1回、描画もシーンが1回まとめて行う（オブジェクトは再生を頼むだけ）
//  ・持続エフェクトはポインタではなくハンドルで持つ（消えても安全）
//
// 使い方（オブジェクト側）：
//   particles_->PlayEmitter("HitSpark", transform);                 // 単発
//   aura_ = particles_->PlayEmitter("SwordAura", t, Lifetime::Manual); // 持続
//   particles_->SetEmitting(aura_, true / false);                    // 出す / 止める
//   particles_->SetTransform(aura_, t);                              // 追従
//   particles_->Release(aura_);                                      // 手放す（デストラクタ等で）
// ===============================================
#include "../../Core/EffectHandle.h"
#include "../../Core/ParticleWorld.h"

#include "Transform.h"

#include <chrono>
#include <memory>
#include <string>

class Camera;
class DirectXCommon;
class SrvManager;
class TextureManager;

namespace jparticle::dx12 {
class ParticleRendererDX12;
}

namespace jparticle::juego {

class JuegoEngineParticleGfx;

class GameParticles {
public:
	GameParticles(DirectXCommon& dxCommon, SrvManager& srvManager, TextureManager& textureManager,
		const AssetPaths& paths = {});
	~GameParticles();

	GameParticles(const GameParticles&) = delete;
	GameParticles& operator=(const GameParticles&) = delete;

	// ----- 再生 -----
	EffectHandle PlayEmitter(const std::string& name, const ::Transform& transform,
		Lifetime lifetime = Lifetime::AutoRelease);
	EffectHandle PlaySystem(const std::string& name, const ::Transform& transform,
		Lifetime lifetime = Lifetime::AutoRelease);

	// handle が再生中なら位置だけ更新し、終わっていれば新しく再生して handle に入れる。
	// 旧 ParticleManager::EmitSystemByName と同じ「再生中は重ねて出さない」挙動
	void PlaySystemIfIdle(EffectHandle& handle, const std::string& name, const ::Transform& transform);

	// ----- 操作（無効なハンドルは何もしない） -----
	void SetTransform(EffectHandle handle, const ::Transform& transform);
	void SetEmitting(EffectHandle handle, bool emitting);
	bool IsAlive(EffectHandle handle) const;
	// 発生を止め、残った粒子が消えたら自動で片付ける
	void Release(EffectHandle handle);
	// 即座に消す
	void Destroy(EffectHandle handle);

	// ----- ホットリロード -----
	// 有効なら Update の中で一定間隔（実時間）ごとに JSON の更新を確認し、変わったものを読み直す。
	// エディタで保存すると、再生中のエフェクトにもそのまま反映される。既定は Debug ビルドでのみ有効
	void SetHotReloadEnabled(bool enabled) { hotReloadEnabled_ = enabled; }
	bool IsHotReloadEnabled() const { return hotReloadEnabled_; }

	// ----- シーンから毎フレーム -----
	// dt はゲーム時間（TimeManager::GetDeltaTime。ヒットストップ・スローが効く）
	void Update(float dt);
	// 描画コマンドを積む（カメラは描画時点の最終状態を使う）
	void Draw(const Camera& camera);

	AssetLibrary& GetLibrary() { return library_; }
	ParticleWorld& GetWorld() { return world_; }

private:
	void PollHotReload();

	AssetLibrary library_;
	ParticleWorld world_;
	std::unique_ptr<JuegoEngineParticleGfx> gfx_;
	std::unique_ptr<dx12::ParticleRendererDX12> renderer_;

#ifdef _DEBUG
	bool hotReloadEnabled_ = true;
#else
	bool hotReloadEnabled_ = false;
#endif
	// 確認間隔は実時間で測る（ヒットストップ・スローでゲーム時間が遅くなっても間隔は変わらない）
	std::chrono::steady_clock::time_point lastHotReloadCheck_ = std::chrono::steady_clock::now();
};

} // namespace jparticle::juego
