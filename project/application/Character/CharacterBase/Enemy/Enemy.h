#pragma once
#include "ObjectBase.h"
#include "MultiCollider.h"
#include "ITarget.h"
#include <memory>
#include <list>
#include <vector>
#include <MinionEnemy.h>

class EnemyAIController;
class EnemyDropBullet;
class EnemySplitBullet;
class UIManager;
class EnemyStateManager;
class CameraEffectController;
class IDamagePopupSink;

struct SkeltonAnimationSet {
	std::string Death = "Death";
	std::string Duck = "Duck";
	std::string HitReact = "HitReact";
	std::string Idle = "Idle";
	std::string Jump = "Jump";
	std::string Jump_Idle = "Jump_Idle";
	std::string Jump_Idlea = "Jump_Idlea";
	std::string Jump_Land = "Jump_Land";
	std::string No = "No";
	std::string Punch = "Punch";
	std::string Run = "Run";
	std::string Sword = "Sword";
	std::string Walk = "Walk";
	std::string Wave = "Wave";
	std::string Yes = "Yes";
};

class Enemy : public ObjectBase, public ITarget, public IEnemyTargetProvider
{
public:

	Enemy(BaseScene* baseScene_);
	~Enemy();

	/// <summary>
	/// 初期化処理
	/// </summary>
	void Initialize() override;

	/// <summary>
	/// 更新処理
	/// </summary>
	void Update() override;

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
	/// Skiningのモデル専用の描画処理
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
	/// 当たり判定の呼出し
	/// </summary>
	void OnCollision(const CollisionInfo& info) override;

	/// <summary>
	/// カメラをセット
	/// </summary>
	void SetCamera(Camera* camera) override;

	// パーティクル窓口をセット（自分＋既存の弾・配下へ配る。以後に生成する弾・配下にも渡す）
	void SetParticles(jparticle::juego::GameParticles* particles) override;

	/// <summary>
	/// イントロ演出専用：AI/弾を動かさずに見た目だけ更新する
	/// </summary>
	void UpdateVisual();

	// 初期位置
	const Vector3& GetHomePosition() const { return homePosition_; }

	Camera* GetCamera() const { return camera_; }

	// アニメーションを設定する関数
	void SetAnimationIfChanged(const std::string& name);

	// 追尾ターゲット（Player）を渡してください
	void SetTargetTransform(const Transform* t) { target_ = t; }

	bool IsDead() const { return isDead_; }

	// 休眠制御：前哨戦（Sentinel/コア）の間はボスを完全に眠らせる。
	// active_ が false の間は Update / 各Draw が即return するので、AIも描画も止まり
	// スキニングのバリアも発行されない。BossAppearState で SetActive(true) して起こす。
	void SetActive(bool a) { active_ = a; }
	bool IsActive() const { return active_; }

	//--- 登場演出（真上から降ってくる）---
	// homePosition_ の真上へ瞬間移動してから落下を始める。SetActive(true) の後に呼ぶこと。
	// 落下中は AI・弾・雑魚を止めるが、当たり判定と見た目は本体に追従する。
	void StartDropIn();
	bool IsDropping() const { return dropping_; }

	//=== ITarget（プレイヤーの攻撃対象としてのインターフェイス）===
	// 生存判定・狙う座標・ダメージ適用を、敵の具体型を意識せず使えるようにする。
	bool IsAlive() const override { return !isDead_; }
	Vector3 GetTargetCenter() const override { return transform.translate + colliderOffset_; }
	void ApplyDamage(int amount) override;

	//=== IEnemyTargetProvider（自分＋配下の雑魚を攻撃対象として束ねる）===
	void CollectAliveTargets(std::vector<ITarget*>& out) override;

	// HPフェーズ
	enum class EnemyPhase { Phase1, Phase2, Phase3 };
	float GetHPRatio() const { return static_cast<float>(hp_) / static_cast<float>(kMaxHP_); }
	// 怒り状態（HP50%以下）
	bool IsAngry() const { return GetHPRatio() <= 0.5f; }

	EnemyPhase GetPhase() const {
		float r = GetHPRatio();
		if (r > 0.5f) return EnemyPhase::Phase1;
		if (r > 0.25f) return EnemyPhase::Phase2;
		return EnemyPhase::Phase3;
	}

	// 怒り時：分裂弾を多発（8発）
	void SpawnSplitBurstAngry(const Vector3& playerPos);

	// 大弾を投げる（ThrowBigBulletState から呼ばれる）
	void SpawnBigBullet(const Vector3& targetPos);

	// BT側が target_ を参照できるように getter を追加
	const Transform* GetTargetTransform() const { return target_; }

	// BT側がアニメ名を参照できるように getter を追加
	const SkeltonAnimationSet& GetAnimSet() const { return animation_; }

	// 被弾リアクション中か（BTがアニメを上書きしないため）
	bool IsHitReact() const { return hitReactTimer_ > 0.0f; }

	// Dash後の1パターン用：落下弾を生成
	void SpawnDropBullet(const Vector3& targetPos);

	// 4発バースト（上昇→分裂→直線発射）
	void SpawnSplitBurstToPlayer(const Vector3& playerPos);

	// 雑魚敵を1体召喚（SummonMinionState から呼ばれる）
	void SpawnMinion(const Vector3& spawnPos);

	//=== 範囲攻撃判定（回転薙ぎ払い・ジャンプ急降下などで共用）===
	// State から呼ばれ、ボス周囲に範囲攻撃判定を展開/閉じる
	void ActivateAreaAttack(float radius);
	void DeactivateAreaAttack();
	// 判定が出ている間だけ非nullを返す（Scene 側でコライダー登録に使う）
	MultiCollider* GetActiveAreaAttackCollider() const;

	// 押し戻し専用の物理プロキシコライダー（ステージとの押し戻しに使う）
	MultiCollider* GetBodyProxyCollider() const { return bodyProxy_.get(); }

	// カメラ演出（着地時の振動などに使う）。Scene から注入される
	void SetCameraEffect(CameraEffectController* fx) { cameraEffect_ = fx; }
	CameraEffectController* GetCameraEffect() const { return cameraEffect_; }

	// ダメージ数値ポップアップの注入口（Scene が所有。Enemy・配下minionで共有）
	void SetDamagePopupSink(IDamagePopupSink* sink);

	// 回転薙ぎ払いの着地エフェクト（土煙）を pos に発生させる
	void SpawnSpinLandEffect(const Vector3& pos);

	// リストの公開（Scene側でコライダー登録用）
	const std::list<std::unique_ptr<MinionEnemy>>& GetMinions() const { return minions_; }

	// Scene側でコライダー登録するために公開
	const std::list<std::unique_ptr<EnemyDropBullet>>& GetDropBullets() const { return dropBullets_; }
	const std::list<std::unique_ptr<EnemySplitBullet>>& GetSplitBullets() const { return splitBullets_; }

	// ステートマネージャへのアクセス（BT の ExecuteStateLeaf が使う）
	EnemyStateManager* GetStateManager() { return stateManager_.get(); }
	EnemyAIController* GetAIController() const { return aiController_.get(); }

private:

	SkeltonAnimationSet animation_; // アニメーション名セット
	std::string currentAnimationName_;

	Vector3 obbSize_ = { 1.78f, 2.2f, 1.0f };
	Vector3 colliderOffset_ = { 0.0f, 1.8f, 0.0f }; // 原点(足元)→胴体中心へのオフセット
	Vector3 colliderCenter_ = {};                   // 実際のOBB中心

	float hitReactTimer_ = 0.0f;
	static inline constexpr float kHitReactDuration_ = 0.2f; // 秒

	// === 被弾リアクション層（仰け反り） ===
	// 巨体ボスは雑魚のように吹っ飛ばさず、その場で「殴られた反応」を見せる。
	// AI ステートマシンが transform を駆動しているため、ここでは transform 本体を
	// 書き換えず、object3d_ へ渡す直前に“視覚オフセット”として上乗せして減衰させる
	// （hitReactTimer_ と同じく AI に干渉しない作り）。
	// ヒットストップで世界が止まっていても震えを見せたいので、実時間(unscaled)で進める。
	float hitFxTimer_ = 0.0f;           // リアクション残り時間（実時間。0 で無効）
	Vector3 hitFxRecoilDir_{};          // 仰け反る向き（プレイヤーと反対の水平単位ベクトル）
	static constexpr float kHitFxDuration_ = 0.24f;        // リアクション全体の長さ（秒：のけぞりが読めるよう少し長め）
	static constexpr float kHitFxShakeAmplitude_ = 0.22f;  // 震えの振幅（巨体なので雑魚より控えめ）
	static constexpr float kHitFxShakeFreq_ = 95.0f;       // 震えの周波数(rad/s)
	static constexpr float kHitFxRecoilDistance_ = 1.4f;   // 後退の最大量（はっきり仰け反らせる。吹っ飛びにはしない）
	static constexpr float kHitFxSquash_ = 0.16f;          // つぶれ量（Yを縮め、XZを少し広げる）

	// AIはここに閉じ込める
	std::unique_ptr<EnemyAIController> aiController_;
	const Transform* target_ = nullptr; // Player の Transform を参照

	std::list<std::unique_ptr<EnemyDropBullet>> dropBullets_;
	std::list<std::unique_ptr<EnemySplitBullet>> splitBullets_;

	// 生成時（Initialize時）の位置を保存しておく
	Vector3 homePosition_{};

	// HP（kDamagePerHit_ で割り切れる値にして、必要ヒット数をはっきりさせる）
	int hp_ = 420;                   // 現在HP
	const int kMaxHP_ = 420;         // 最大HP（30ダメージ×14ヒットで撃破）
	const int kDamagePerHit_ = 30;   // 被弾時のダメージ量

	// 被弾時の火花パーティクル（プレイヤーの攻撃が当たった瞬間に飛び散る）
	static constexpr const char* kHitSparkPreset_ = "HitSpark"; // Resources/Particle/HitSpark.json
	static constexpr float kHitSparkOffsetY_ = 3.5f;            // 火花の発生高さ（胴体あたり）

	// === HPバー表示用 ===
	std::unique_ptr<UIManager> uiManager_;

	bool isDead_ = false;        // 死亡状態かどうか
	bool active_ = false;        // 休眠フラグ（false=眠っている。BossAppearで起こす）

	// === 登場演出（真上から落下）===
	bool  dropping_ = false;      // 落下中（この間はAIを動かさない）
	float dropVelocity_ = 0.0f;   // 落下速度（加速していく）
	static constexpr float kDropInHeight_  =  60.0f; // homePosition_ の何m上から落ちるか
	static constexpr float kDropInGravity_ = 160.0f; // 落下の加速度（約0.87秒で着地）
	// 着地の手応え
	static constexpr float kDropLandShakeDuration_  = 0.45f; // カメラ振動の長さ
	static constexpr float kDropLandShakeAmplitude_ = 0.9f;  // カメラ振動の強さ
	static constexpr float kDropLandEffectOffsetY_  = 0.5f;  // 着地エフェクトの発生高さ（足元）
	static constexpr const char* kDropLandPreset_ = "Explosion"; // Resources/Particle/Explosion.json

	void UpdateDropIn(float dt); // 落下の進行。地面に着いたら着地の演出を出す
	void OnDropInLanded();       // 着地した瞬間の演出（振動・土煙・ヒットストップ）
	float deathTimer_ = 0.0f;    // 死亡経過時間
	const float kDeathToTitleDelay_ = 8.5f; // タイトルへ戻るまでの秒数

	// 死亡時のスケール（ここから 0 まで縮小していく）
	Vector3 deathStartScale_{ 1.0f, 1.0f, 1.0f };
	// 爆破エフェクトをすでに出したかどうか
	bool hasSpawnedExplosion_ = false;

	Vector3 explosionPos = {};

	// 死亡エフェクト用パーティクル
	Transform deathParticleTransform_{}; // Emit位置用

	// 被弾・撃破の "ADE" System。旧 EmitSystemByName と同じく、再生中は重ねて出さない
	jparticle::EffectHandle adeHandle_;

	// ステートマネージャ（BT が選んだ攻撃の実行を管理）
	std::unique_ptr<EnemyStateManager> stateManager_;

	// 雑魚敵リスト
	std::list<std::unique_ptr<MinionEnemy>> minions_;

	// 回転薙ぎ払いの攻撃判定（EnemyAreaAttack 型の球コライダー）
	// 本体コライダーとは別物。Spin 中だけ Scene へ登録される
	std::unique_ptr<MultiCollider> spinHitbox_;

	// 押し戻し専用の物理プロキシ（ステージとだけ当たる Capsule。ヒット用OBBとは分離）
	std::unique_ptr<MultiCollider> bodyProxy_;
	bool  spinHitboxActive_ = false;
	float spinHitboxRadius_ = 6.0f;
	void UpdateSpinHitbox();

	// カメラ演出コントローラ（Scene 所有。Enemy は参照のみ）
	CameraEffectController* cameraEffect_ = nullptr;

	// ダメージ数値ポップアップの注入口（Scene 所有。Enemy は参照のみ）
	IDamagePopupSink* damageSink_ = nullptr;

	// 現在突進シーケンスを実行中の雑魚敵（1体ずつ順番に動かす）
	MinionEnemy* activeMinion_ = nullptr;

	// SplitBullet の順次発射制御
	float splitFireTimer_ = 0.0f;
	float splitFireInterval_ = 0.3f;
	bool  splitFireActive_ = false;

	void UpdateSplitBulletFiring(float dt);

	// 雑魚敵を1体ずつ順番に突進させるコーディネーター
	void UpdateMinionCoordinator();
};