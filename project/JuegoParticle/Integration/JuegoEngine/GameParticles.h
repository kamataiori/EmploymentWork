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
//
// 向きの渡し方（エディタでは +Z を正面、+Y を上として作る）：
//   t.rotate.y = std::atan2(dir.x, dir.z);                           // rotate をそのまま渡す（今までどおり）
//   particles_->PlaySystem("NS_Beam", MakeEffectTransform(muzzle, aimDir));   // 位置＋正面の向き
//   particles_->SetTransform(trail_, swordWorldMatrix);                         // ワールド行列（剣の骨など）
//   ※向きが効くのは「発生の形」と、Emitter の「エミッタの向きに合わせる」をオンにした設定
//   particles_->Release(aura_);                                      // 手放す（デストラクタ等で）
//
// 再生ごとの上書き（色・大きさ・速さ・数の倍率）：
//   EffectParams params; params.color = { 1, 0.3f, 0.3f, 1 }; params.size = 2.0f;
//   particles_->PlaySystem("NS_Hit", transform, Lifetime::AutoRelease, params);
//   particles_->SetParams(aura_, params);                            // 再生中に変える
//
// できごとを受け取る（エディタで「ゲームに知らせる」を付けた Emitter と、エフェクトの終了）：
//   listener_ = particles_->AddEventListener([this](const EffectEvent& e) {
//       if (e.tag == "Landing") { /* 着地音 */ }
//   });
//   particles_->RemoveEventListener(listener_);                     // 使い終わったら（デストラクタ等で）
// ===============================================
#include "../../Core/EffectHandle.h"
#include "../../Core/ParticleWorld.h"

#include "Transform.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

struct Matrix4x4;

class Camera;
class DirectXCommon;
class SrvManager;
class TextureManager;

namespace jparticle::dx12 {
class ParticleRendererDX12;
}

namespace jparticle::juego {

class JuegoEngineParticleGfx;

// ----- 再生位置・向きを作る -----
// 位置と正面の向きから Transform を作る（エミッタの +Z が forward を、+Y がなるべく up を向く）。
// 敵の向き・弾の進む向き・狙う先への向きなどをそのまま渡せる。forward が 0 なら回さない
::Transform MakeEffectTransform(const Vector3& position, const Vector3& forward, const Vector3& up = { 0.0f, 1.0f, 0.0f });
// ワールド行列（行ベクトル、平行移動は 4 行目：エンジンの MakeAffineMatrix と同じ形）から Transform を作る。
// 骨の行列（skeletonSpaceMatrix * ワールド行列）を渡せば剣に付けられる。拡大縮小は向きから取り除く
::Transform MakeEffectTransform(const Matrix4x4& world);

class GameParticles {
public:
	GameParticles(DirectXCommon& dxCommon, SrvManager& srvManager, TextureManager& textureManager,
		const AssetPaths& paths = {});
	~GameParticles();

	GameParticles(const GameParticles&) = delete;
	GameParticles& operator=(const GameParticles&) = delete;

	// ----- 再生 -----
	EffectHandle PlayEmitter(const std::string& name, const ::Transform& transform,
		Lifetime lifetime = Lifetime::AutoRelease, const EffectParams& params = {});
	EffectHandle PlaySystem(const std::string& name, const ::Transform& transform,
		Lifetime lifetime = Lifetime::AutoRelease, const EffectParams& params = {});

	// handle が再生中なら位置だけ更新し、終わっていれば新しく再生して handle に入れる。
	// 旧 ParticleManager::EmitSystemByName と同じ「再生中は重ねて出さない」挙動
	void PlaySystemIfIdle(EffectHandle& handle, const std::string& name, const ::Transform& transform);

	// ----- 操作（無効なハンドルは何もしない） -----
	void SetTransform(EffectHandle handle, const ::Transform& transform);
	// 位置＋正面の向きで追従させる（MakeEffectTransform と同じ）
	void SetTransform(EffectHandle handle, const Vector3& position, const Vector3& forward,
		const Vector3& up = { 0.0f, 1.0f, 0.0f });
	// ワールド行列で追従させる（剣の骨など。MakeEffectTransform と同じ）
	void SetTransform(EffectHandle handle, const Matrix4x4& world);
	void SetEmitting(EffectHandle handle, bool emitting);
	// 再生ごとの上書き値を変える（サブエミッタにも伝わる）
	void SetParams(EffectHandle handle, const EffectParams& params);
	bool IsAlive(EffectHandle handle) const;
	// 発生を止め、残った粒子が消えたら自動で片付ける
	void Release(EffectHandle handle);
	// 即座に消す
	void Destroy(EffectHandle handle);

	// ----- できごと -----
	// Update の最後に、そのフレームのできごとを登録順に渡す。
	// 受け取り中に Add / Remove してもよい（Add したものは次のフレームから届く）
	using EventListener = std::function<void(const EffectEvent&)>;
	using ListenerId = uint32_t;
	ListenerId AddEventListener(EventListener listener);
	void RemoveEventListener(ListenerId id);
	// 直前の Update のできごと（リスナーを使わずに読む場合）
	const std::vector<EffectEvent>& GetEvents() const { return world_.GetEvents(); }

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
	void DispatchEvents();

	struct Listener {
		ListenerId id = 0;
		EventListener fn; // 外されたら空にして、次の配信の前に詰める
	};
	std::vector<Listener> listeners_;
	ListenerId nextListenerId_ = 1;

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
