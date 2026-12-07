#pragma once
#include "ObjectBase.h"
#include "Collider.h"
#include "MultiCollider.h"
#include "PlayerAnimation.h"
#include "PlayerAnimKey.h"
#include "PlayerIWeapon.h"
#include <PlayerWeapon.h>
#include "PlayerMover.h"
#include "Sword.h"
#include "Camera/CameraEffectController.h"

class IEnemyTargetProvider;
class IPlayerInput;
class IAimInput;

class Player : public ObjectBase
{
public:

	/// <summary>
	/// コンストラクタ
	/// </summary>
	/// <param name="baseScene_"></param>
	Player(BaseScene* baseScene_) : ObjectBase(baseScene_) {}

	// 前方宣言した型を unique_ptr で持つため、デストラクタは cpp 側で定義する
	~Player() override;

	/// <summary>
	/// 初期化処理
	/// </summary>
	void Initialize() override;

	/// <summary>
	/// 更新処理
	/// </summary>
	void Update() override;
	void UpdateVisual();

	/// <summary>
	/// 背景スプライト処理
	/// </summary>
	void BackGroundDraw() override;

	/// <summary>
	/// 通常のObject専用の描画処理
	/// </summary>
	void Draw() override;

	/// <summary>
	/// 前景スプライト処理
	/// </summary>
	void ForeGroundDraw() override;

	/// <summary>
	/// Skinningのモデル専用の描画処理
	/// </summary>
	void AnimationDraw() override;

	/// <summary>
	/// パーティクル専用の描画処理
	/// </summary>
	void ParticleDraw() override;

	/// <summary>
	/// 当たり判定の呼出し
	/// </summary>
	void OnCollision() override;

	/// <summary>
	/// 当たり判定の呼出し（相手情報付き）
	/// 敵グループからの接触のみ被弾として扱う
	/// </summary>
	void OnCollision(const CollisionInfo& info) override;

	/// <summary>
	/// カメラをセット
	/// </summary>
	void SetCamera(Camera* camera) override;

	void SetCameraEffect(CameraEffectController* effect) { cameraEffect_ = effect; }

	/// <summary>
	/// 入力の読み取り口を注入する（実装はシーンの GameSceneInput。所有はしない）。
	/// 移動を担う PlayerMover と、攻撃/スキルを担う武器へそのまま渡す。
	/// </summary>
	void SetPlayerInput(const IPlayerInput* input);

	/// <summary>
	/// 照準入力（アルティメットの斬撃線が使う）を注入する。所有はしない。
	/// 使うのはスキルだけなので、本体は貸し出すだけで中身を見ない。
	/// </summary>
	void SetAimInput(const IAimInput* input) { aimInput_ = input; }
	const IAimInput* GetAimInput() const { return aimInput_; }

	/// <summary>
	/// 向きだけを目標ヨー角へ寄せ始める（攻撃時のソフトロック）。移動は止めたまま。
	/// </summary>
	void StartFaceTurn(float targetYaw, float turnSeconds);

	/// <summary>
	/// カメラ相対の移動入力方向（XZ、未入力なら長さ0）。ソフトロックの基準方向に使う。
	/// </summary>
	Vector3 GetInputDirectionXZ() const;

	CameraEffectController* GetCameraEffect() const { return cameraEffect_; }

	// 任意のタイミングでキー再生したいとき用（攻撃側から呼ぶ想定）
	void PlayAnimaKey(PlayerAnimKey key);

	// speed: アニメ再生速度の倍率（1.0=等倍 / >1で速く / <1で遅く）
	// forceRestart: true で同じアニメでも必ず頭から再生し直す（同一アニメの連打用）
	void RequestAnimaKey(PlayerAnimKey key, int priority, float lockSec = 0.0f, float speed = 1.0f, bool forceRestart = false);

	bool IsAnimaLocked() const { return animaLockTimer_ > 0.0f; }

	// 現在アニメの進行度 0.0〜1.0（武器側が当たり判定区間の判定に使う）
	float GetAnimationProgress() const { return object3d_->GetAnimationProgress(); }

	// 攻撃アニメ終了時に呼ぶ：優先度/ロックを解除し、移動アニメへ戻れるようにする
	void EndAttackState() { animaLockTimer_ = 0.0f; currentAnimaPriority_ = 0; }

	/// <summary>
	/// 通常攻撃の斬撃エフェクト（NS_Slash）をプレイヤーの正面に出す（武器側が振りに合わせて呼ぶ）。
	/// エフェクトはエディタで +Z を正面に作ってあるので、プレイヤーの向きをそのまま正面として渡す。
	/// </summary>
	/// <param name="height">足元からの高さ[m]</param>
	/// <param name="rollRadians">正面を軸に回す角度（0=水平に右へ振る / π=返し斬り / 斜めは間の値）</param>
	/// <param name="size">大きさの倍率</param>
	void PlaySlashEffect(float height, float rollRadians, float size);

	PlayerIWeapon* GetWeapon() { return weapon_.get(); }

	// 当たり判定が有効なとき（通常攻撃のヒット区間／スキル中）のみコライダーを返す。
	// それ以外は nullptr を返し、Scene 側で登録されない＝判定が出ない。
	MultiCollider* GetWeaponCollider() {
		if (sword_ && sword_->IsHitEnabled()) {
			return sword_->GetMultiCollider();
		}
		return nullptr;
	}

	// 押し戻し専用の物理プロキシコライダー（ステージとの押し戻しに使う）
	MultiCollider* GetBodyProxyCollider() const { return bodyProxy_.get(); }

	void SetAnimation(const std::string& name)
	{
		if (name.empty()) return;
		if (currentAnimationName_ == name) return;
		object3d_->SetAnimation(name);
		currentAnimationName_ = name;
	}

	/// <summary>
	/// 入力ロックのセット（true=演出中・入力無効 / false=通常）
	/// </summary>
	void SetInputLocked(bool locked) { inputLocked_ = locked; }

	/// <summary>
	/// 入力ロック状態を取得
	/// </summary>
	bool IsInputLocked() const { return inputLocked_; }

	/// <summary>
	/// 無敵のセット（true=被弾無効）。スキル2の突進乱舞中などに使う。
	/// </summary>
	void SetInvincible(bool invincible) { invincible_ = invincible; }
	bool IsInvincible() const { return invincible_; }

	/// <summary>
	/// 攻撃対象の供給元を注入する（武器→スキル2の突進乱舞へ橋渡しする）。
	/// </summary>
	void SetEnemyTargetProvider(IEnemyTargetProvider* provider);

	bool  IsDead()         const { return isDead_; }
	float GetDeathTimer()  const { return deathTimer_; }

	// HP の取得（左下のHP UI 表示などに使う）
	int GetHp()    const { return hp_; }
	int GetMaxHp() const { return kMaxHP_; }
protected:

	// アニメーションを設定する関数
	void SetAnimationIfChanged(const std::string& name);

private:

	// アニメーションの名前
	std::string currentAnimationName_;
	PlayerAnimation animaCtrl_;

	// 移動・ジャンプ・ブリンクを担当するコンポーネント
	// （Player の transform を借りて動かす。詳細は PlayerMover.h を参照）
	std::unique_ptr<PlayerMover> mover_;

	// 照準入力（シーンが所有。借りるだけ。使うのはアルティメットのスキル）
	const IAimInput* aimInput_ = nullptr;

	// 1回目だけデフォルトTransformを入れる
	bool isFirstInitialize_ = true;

	std::unique_ptr<PlayerIWeapon> weapon_{};
	int currentAnimaPriority_ = 0;  // 0=移動系, 10=攻撃, 20=スキル…など
	float animaLockTimer_ = 0.0f;

	// コライダー
	float sphereRadius_ = 1.0f;
	Vector3 colliderOffset_ = {};   // 原点からのオフセット(上方向)
	Vector3 colliderTranslate_ = {}; // 当たり判定中心座標

	// 押し戻し専用の物理プロキシ（ステージとだけ当たる。ヒット判定用の本体とは分離）
	std::unique_ptr<MultiCollider> bodyProxy_;

	bool isCollided_ = false;  // 当たり判定フラグ

	// =============================
	// 演出中の入力ロックフラグ
	// =============================
	bool inputLocked_ = false;

	// 無敵フラグ（true の間は OnCollision での被弾を無視する）
	bool invincible_ = false;

	// HP関連
	int hp_ = 275;                       // 現在HP
	const int kMaxHP_ = 275;             // 最大HP
	const int kDamagePerHit_ = 10;       // 1回の衝突ダメージ

	// ===== 死亡演出 =====
	bool isDead_ = false;
	float deathTimer_ = 0.0f;
	const float kDeathDuration_ = 3.0f; // Deathアニメの長さに合わせて調整


	std::unique_ptr<Sword> sword_;

	CameraEffectController* cameraEffect_ = nullptr;

	// =============================
	// 通常状態の剣オーラ用パーティクル
	// =============================
	// 剣から立ち上るオーラ（E スキル発動中だけ出す）。
	// シーンのパーティクル窓口に持続エフェクトとして1つ作り、ハンドルで持つ（初回使用時に作成）
	jparticle::EffectHandle auraHandle_;
	// 発生の ON/OFF は状態が切り替わった瞬間だけ切り替えるための現在フラグ
	bool auraPlaying_ = false;

	// オーラの持続エフェクトが無ければ作る（止めた状態で作る）
	void EnsureAura(const Transform& transform);
	// オーラの発生を切り替える（切り替わった瞬間だけ反映）
	void SetAuraPlaying(bool playing);

	// SwordAura.json のプリセット名（ファイル名と一致）
	const std::string kSwordAuraPresetName_ = "SwordAura";

	// 通常攻撃の斬撃エフェクト（Resources/ParticleSystem/NS_Slash.json）
	const std::string kSlashEffectName_ = "NS_Slash";

	// =============================
	// 剣のトレイル（Resources/ParticleSystem/NS_SwordTrail.json）
	// =============================
	// 毎フレーム刃の根元〜先端を渡し、その間に帯を張る。振っている間だけ発生をオンにする
	// （止めて再開すると別の帯になるので、1振りごとに分かれる）
	jparticle::EffectHandle trailHandle_;
	bool trailPlaying_ = false;
	const std::string kSwordTrailEffectName_ = "NS_SwordTrail";
	// 刃の向きが決まらないとみなす長さ
	static constexpr float kMinBladeLength_ = 0.001f;

	// トレイルを剣に合わせ、発生を切り替える（毎フレーム、剣の更新後に呼ぶ）
	void UpdateSwordTrail(bool shouldPlay);

};
