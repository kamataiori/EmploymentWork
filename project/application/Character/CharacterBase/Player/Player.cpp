#include "Player.h"
#include "PlayerWeapon.h"
#include <FollowCamera.h>
#include "engine/TimeManager.h"
#include "JuegoParticle/Integration/JuegoEngine/GameParticles.h"

#ifdef max
#undef max
#endif
#ifdef min
#undef min
#endif

Player::~Player()
{
	// オーラを手放す（残っている粒子は消えるまで描かれ、その後自動で片付く）
	if (particles_) {
		particles_->Release(auraHandle_);
		particles_->Release(trailHandle_);
	}
}

void Player::Initialize()
{
	// object3dの初期化
	object3d_->Initialize();


	object3d_->SetModel("Warrior.gltf");
	// アニメ切替の補間（コンボ用に短め）
	object3d_->SetBlendDuration(0.10f);

	// ここを毎回実行しない
	if (isFirstInitialize_) {
		//const float halfH = 1.0f; // = playerOBB.size.y と同じ値
		transform.translate = { 0.0f, 0.0f, -10.0f }; // 底がちょうどy=0に来る
		transform.rotate = { 0.0f, 0.0f,  0.0f };
		transform.scale = { 1.0f, 1.0f,  1.0f };
		isFirstInitialize_ = false;
	}

	// ここは常に現在のtransformを反映
	object3d_->SetTranslate(transform.translate);
	object3d_->SetRotate(transform.rotate);
	object3d_->SetScale(transform.scale);

	// コライダーを生成
	// --- 原点が足元 → 股下(例: 上方向0.9f) にオフセット ---
	colliderOffset_ = { 0.0f, 1.0f, 0.0f };
	colliderTranslate_ = transform.translate + colliderOffset_;

	Sphere playerSp{};
	playerSp.center = colliderTranslate_;
	playerSp.radius = sphereRadius_;

	Shape first{};
	first.kind = ShapeKind::Sphere;
	first.sphere = playerSp;

	*multiCollider_ = MultiCollider(first);
	// 種別登録
	multiCollider_->SetTypeID(static_cast<uint32_t>(CollisionTypeIdDef::kPlayer));
	// コールバック登録
	// 相手の種別を見て被弾を判定するため Ex 版で登録する
	// （SetHitCallback だと種別情報が捨てられ、何に当たっても無条件で被弾する）
	multiCollider_->SetHitCallbackEx(
		[this](const CollisionInfo& info) { this->OnCollision(info); });

	// --- 押し戻し専用の物理プロキシ（ステージとだけ当たる Sphere） ---
	// ヒット判定用の本体(multiCollider_)とは分離し、押し戻し(physics)だけを担当する。
	bodyProxy_ = std::make_unique<MultiCollider>();
	{
		Sphere sp{};
		sp.center = colliderTranslate_;
		sp.radius = sphereRadius_;
		bodyProxy_->AddSphere(sp);
	}
	bodyProxy_->SetTypeID(static_cast<uint32_t>(CollisionTypeIdDef::kPlayerBody));
	bodyProxy_->SetResponse(CollisionResponse::Blocking);
	bodyProxy_->SetMovable(true);
	bodyProxy_->SetPushOutCallback([this](const Vector3& mtv) {
		// ステージにめり込んだ分だけ押し戻す。位置と各同期物を即時反映。
		transform.translate += mtv;
		colliderTranslate_ = transform.translate + colliderOffset_;
		object3d_->SetTranslate(transform.translate);
		// このコールバックは Object3d::Update() より後、同一フレームに複数回呼ばれ得る。
		// Update() はスキニングのDispatchとリソースバリアを含むので、ここでは行列だけ更新する。
		object3d_->UpdateTransform();
		if (!bodyProxy_->GetShapes().empty()) {
			bodyProxy_->MutableSphere(0).center = colliderTranslate_;
		}
	});

	// 移動コンポーネントを生成し、本体の Transform と接地情報を共有する
	mover_ = std::make_unique<PlayerMover>();
	mover_->Initialize(&transform);
	mover_->SetGroundParams(sphereRadius_, colliderOffset_);
	mover_->SetCamera(camera_); // camera_ が後で入るなら SetCamera() 側でも呼ぶ

	sword_ = std::make_unique<Sword>(baseScene_);
	sword_->Initialize();
	sword_->SetCamera(camera_); // camera_ が後で入るなら SetCamera() 側でも呼ぶ
	sword_->SetPlayerTransform(&transform);
	// ボーン名は実際の名前に合わせて修正が必要
	sword_->AttachTo(object3d_.get(), "Fist.R");

	// 武器（攻撃・スキルの調停）を生成。スキルが駆動する剣を注入してから初期化する。
	weapon_ = std::make_unique<PlayerWeapon>();
	weapon_->SetOwner(this);
	weapon_->SetPlayerTransform(&transform);
	static_cast<PlayerWeapon*>(weapon_.get())->SetSword(sword_.get());
	weapon_->Initialize();


	// ===== 剣オーラ用パーティクル =====
	// 持続エフェクトはシーンのパーティクル窓口に初回使用時に作る（EnsureAura）。
	// 再初期化（リトライ等）のときは止めた状態に戻す。
	if (particles_) {
		particles_->SetEmitting(auraHandle_, false);
		particles_->SetEmitting(trailHandle_, false);
	}
	auraPlaying_ = false;
	trailPlaying_ = false;
}

void Player::EnsureAura(const Transform& auraTransform)
{
	if (!particles_ || particles_->IsAlive(auraHandle_)) {
		return;
	}
	// repeat=true のプリセットを手動寿命で作り、止めた状態にしておく
	auraHandle_ = particles_->PlayEmitter(kSwordAuraPresetName_, auraTransform, jparticle::Lifetime::Manual);
	particles_->SetEmitting(auraHandle_, false);
	auraPlaying_ = false;
}

void Player::SetAuraPlaying(bool playing)
{
	if (!particles_ || playing == auraPlaying_) {
		return;
	}
	// 発生タイマーが戻るので、切り替わった瞬間だけ反映する
	particles_->SetEmitting(auraHandle_, playing);
	auraPlaying_ = playing;
}

void Player::UpdateSwordTrail(bool shouldPlay)
{
	if (!particles_ || !sword_) {
		return;
	}
	// 根元と先端の中点に置き、エミッタの正面（+Z）を根元→先端へ向ける。
	// エフェクトは「エミッタの Z 軸の向きに、幅 1m × 大きさ倍率」の帯なので、倍率に刃の長さを渡すと根元〜先端ちょうどになる
	const Vector3 root = sword_->GetBladeRootWorld();
	const Vector3 tip = sword_->GetBladeTipWorld();
	const Vector3 blade = tip - root;
	const float bladeLength = Length(blade);
	if (bladeLength <= kMinBladeLength_) {
		return;
	}
	const Vector3 center = (root + tip) * 0.5f;
	const Transform trailTf = jparticle::juego::MakeEffectTransform(center, blade);

	if (!particles_->IsAlive(trailHandle_)) {
		jparticle::EffectParams params;
		params.size = bladeLength;
		trailHandle_ = particles_->PlaySystem(kSwordTrailEffectName_, trailTf, jparticle::Lifetime::Manual, params);
		particles_->SetEmitting(trailHandle_, false);
		trailPlaying_ = false;
	}
	particles_->SetTransform(trailHandle_, trailTf);
	// 切り替わった瞬間だけ反映する（再開すると新しい帯になる）
	if (shouldPlay != trailPlaying_) {
		particles_->SetEmitting(trailHandle_, shouldPlay);
		trailPlaying_ = shouldPlay;
	}
}

void Player::PlaySlashEffect(float height, float rollRadians, float size)
{
	if (!particles_) {
		return;
	}
	// 正面（向いている方向）と、正面を軸に rollRadians だけ倒した上方向を作る
	const float yaw = transform.rotate.y;
	const Vector3 forward = { std::sin(yaw), 0.0f, std::cos(yaw) };
	const Vector3 right = { std::cos(yaw), 0.0f, -std::sin(yaw) };
	const Vector3 worldUp = { 0.0f, 1.0f, 0.0f };
	const Vector3 up = worldUp * std::cos(rollRadians) + right * std::sin(rollRadians);
	const Vector3 position = transform.translate + worldUp * height;

	jparticle::EffectParams params;
	params.size = size;
	// 単発なので再生したら放っておく（終わったら自動で片付く）
	particles_->PlaySystem(kSlashEffectName_, jparticle::juego::MakeEffectTransform(position, forward, up),
		jparticle::Lifetime::AutoRelease, params);
}

void Player::SetPlayerInput(const IPlayerInput* input)
{
	// プレイヤー本体は入力を読まない。移動と攻撃の担当へ配るだけ。
	if (mover_)  mover_->SetPlayerInput(input);
	if (weapon_) weapon_->SetPlayerInput(input);
}

void Player::StartFaceTurn(float targetYaw, float turnSeconds)
{
	if (mover_) mover_->StartFaceTurn(targetYaw, turnSeconds);
}

Vector3 Player::GetInputDirectionXZ() const
{
	return mover_ ? mover_->GetInputDirectionXZ() : Vector3{ 0.0f, 0.0f, 0.0f };
}

void Player::SetEnemyTargetProvider(IEnemyTargetProvider* provider)
{
	// 武器（調停役）経由でスキル2（突進乱舞）へ供給元を渡す。
	if (weapon_) weapon_->SetEnemyTargetProvider(provider);
}

void Player::Update()
{
	// ===== Δt =====
	float dt = TimeManager::GetInstance()->GetDeltaTime();

	// ===== CCD用：移動前（＝前フレームの押し戻し後）のコライダー中心を控える =====
	// ダッシュ等で1フレームの移動量が半径を超えると離散判定では壁をすり抜けるため、
	// ここから現在位置までを CollisionManager にスイープさせる。
	const Vector3 prevColliderCenter = colliderTranslate_;

	// ===== 死亡突入（hp_が0になった瞬間に1回だけ） =====
	if (!isDead_ && hp_ <= 0) {
		isDead_ = true;
		deathTimer_ = kDeathDuration_;
		inputLocked_ = true;
		object3d_->SetAnimationSpeed(1.0f); // 攻撃の速度倍率が残らないよう等倍に戻す
		object3d_->SetAnimationOneShot("Death");
	}

	// ===== 死亡中：タイマーだけ進めてアニメを回す =====
	if (isDead_) {
		deathTimer_ -= dt;
		if (deathTimer_ < 0.0f) deathTimer_ = 0.0f;

		object3d_->SetTranslate(transform.translate);
		object3d_->SetRotate(transform.rotate);
		object3d_->SetScale(transform.scale);
		object3d_->Update();

		if (sword_) {
			sword_->SetHitEnabled(false);
			sword_->Update();
		}

		// 死亡中はオーラ・トレイルを止める（残っている粒子はフェードしながら消える）
		SetAuraPlaying(false);
		UpdateSwordTrail(false);

		return;
	}

	// ロックの減衰
	if (animaLockTimer_ > 0.0f) {
		animaLockTimer_ -= dt;
		if (animaLockTimer_ <= 0.0f) {
			animaLockTimer_ = 0.0f;
			currentAnimaPriority_ = 0;
		}
	}

	// ==================================================
	// 更新順のねらい
	//   1) 攻撃の進行（コンボ／キャンセル／終了）
	//   2) 攻撃・スキルの入力   … ここまでで「今フレームは攻撃中か」が確定する
	//   3) 移動                 … 攻撃中なら足を止める（1フレームも動かさない）
	//   4) スキルの駆動         … 剣の配置はプレイヤー位置が確定してから
	// ==================================================
	bool weaponAttacking = false;     // 攻撃モーション中（アニメ上書き禁止＆移動停止用）

	if (weapon_) {
		// 1) 通常攻撃の進行（スキル発動中は何もしない）
		weapon_->Update();

		// 2) 入力
		if (!inputLocked_) {
			weapon_->NormalAttack();
			weapon_->Skill();
			weapon_->Skill2();
			weapon_->Ultimate();
		}

		if (auto w = dynamic_cast<PlayerWeapon*>(weapon_.get())) {
			weaponAttacking = w->IsAttacking();
		}
	}

	// 3) playerの基本となる動き（移動コンポーネントに委譲）
	//    攻撃モーション中は移動と向き変更だけを止める（落下やダッシュは止めない）
	mover_->SetMoveLocked(weaponAttacking);
	mover_->Update(inputLocked_);

	// 4) スキルの駆動（剣のワールド配置はプレイヤー位置が決まってから行う）
	if (weapon_) {
		weapon_->UpdateSkills();
	}

	// object3d_->Update() の前にアニメーションを決める
	if (!IsAnimaLocked() && !weaponAttacking) {
		if (mover_->IsMoving()) {
			RequestAnimaKey(PlayerAnimKey::RunWeapon, 0);
		}
		else {
			RequestAnimaKey(PlayerAnimKey::Idle, 0);
		}
	}

	// --- 先に Player 本体を更新する ---
	colliderTranslate_ = transform.translate + colliderOffset_;

	object3d_->SetTranslate(transform.translate);
	object3d_->SetRotate(transform.rotate);
	object3d_->SetScale(transform.scale);
	object3d_->Update();

	// Player 本体更新後に Sword を更新
	// （当たり判定ON/OFF・サイズ・ワールド配置は weapon_/スキルが既に設定済み。
	//   ここではその状態を反映するだけ）
	if (sword_) {
		sword_->Update();
	}

	// Player 本体コライダー更新
	isCollided_ = false;
	Sphere& sp = multiCollider_->MutableSphere(0);
	sp.center = colliderTranslate_;
	sp.radius = sphereRadius_;

	// 押し戻しプロキシも本体と同じ位置へ同期
	if (bodyProxy_ && !bodyProxy_->GetShapes().empty()) {
		Sphere& psp = bodyProxy_->MutableSphere(0);
		psp.center = colliderTranslate_;
		psp.radius = sphereRadius_;
		// すり抜け防止のスイープ用に、このフレームの移動元を渡す
		bodyProxy_->SetPrevCenter(prevColliderCenter);
	}

	// ===== E スキル（回転斬り）発動中だけ剣からオーラを出す =====
	bool eSkillActive = false;
	if (auto w = dynamic_cast<PlayerWeapon*>(weapon_.get())) {
		eSkillActive = w->IsESkillActive();
	}
	const bool auraShouldPlay = !isDead_ && eSkillActive;
	if (particles_) {
		// 剣そのもののワールド座標へエミッタを追従させる
		// （手に持っている間も、スキルで切り離して振り回している間も剣の位置に付いてくる）
		Transform auraTf = transform;
		if (sword_) {
			auraTf.translate = sword_->GetWorldPosition();
		}
		EnsureAura(auraTf);
		particles_->SetTransform(auraHandle_, auraTf);
		SetAuraPlaying(auraShouldPlay);
	}

	// ===== 剣を振っている間だけ、刃の根元〜先端にトレイルを張る =====
	bool trailShouldPlay = false;
	if (auto w = dynamic_cast<PlayerWeapon*>(weapon_.get())) {
		trailShouldPlay = w->IsSwordTrailActive();
	}
	UpdateSwordTrail(trailShouldPlay);
	// パーティクルの更新はシーンが GameParticles::Update でまとめて行う
}

void Player::UpdateVisual()
{
	object3d_->SetTranslate(transform.translate);
	object3d_->SetRotate(transform.rotate);
	object3d_->SetScale(transform.scale);
	object3d_->Update();

	if (sword_) {
		sword_->SetHitEnabled(false);
		sword_->Update();
	}
}

void Player::BackGroundDraw()
{
}

void Player::Draw()
{
	multiCollider_->Draw();
	sword_->Draw();
}

void Player::ForeGroundDraw()
{
	// アルティメット発動中のロックオン枠・斬撃線など、武器/スキルが持つ前景UIを描画する。
	if (weapon_) weapon_->ForeGroundDraw();
}

void Player::AnimationDraw()
{
	object3d_->Draw();
}

void Player::ParticleDraw()
{
	// パーティクルはシーンが GameParticles::Draw でまとめて描く
}

void Player::OnCollision()
{
	// 相手が敵でなければ何もしない（武器や弾との衝突を無視）
	/*if (other->GetTypeID() != (uint32_t)CollisionTypeIdDef::kEnemy) {
		return;
	}*/

	// ====== HP減少処理 ======
	/*hp_ -= kDamagePerHit_;
	if (hp_ < 0) hp_ = 0;*/

	if (isDead_) return; // 死亡中は被弾無視
	if (invincible_) return; // 無敵中（スキル2の突進乱舞中など）は被弾無視

	hp_ -= kDamagePerHit_;
	if (hp_ < 0) hp_ = 0;

	isCollided_ = true;

	/*poweder->EmitByPresetName("powder", transform);
	poweder->Update();*/

	// ====== HPチェック ======
	if (hp_ <= 0) {
		// 死亡アニメーション
		//PlayAnimKey(PlayerAnimKey::Death);

		object3d_->SetAnimationOneShot("Death");

		//// デバッグ出力
		//ImGui::Begin("Player HP");
		//ImGui::TextColored(ImVec4(1, 0, 0, 1), "Player Died! HP = 0");
		//ImGui::End();

		return; // 死亡時はここで抜けて以降の処理を止める
	}

	// ====== 被弾時アニメーション（生存時のみ） ======
	//PlayAnimaKey(PlayerAnimKey::RecieveHit);

	// 当たった時にフラグON
	isCollided_ = true;
}

void Player::OnCollision(const CollisionInfo& info)
{
	// 敵グループ（敵本体・雑魚・敵弾・範囲攻撃）からの接触のみ被弾する。
	// プレイヤー自身の武器や弾（kPlayerWeapon 等）では被弾しない。
	const auto otherType = static_cast<CollisionTypeIdDef>(info.otherType);
	if (GetGroup(otherType) == CollisionGroup::Enemy) {
		OnCollision();
	}
}

void Player::SetCamera(Camera* camera)
{
	// まずは ObjectBase 側の処理（camera_ と object3d_ にセット）
	ObjectBase::SetCamera(camera);

	if (mover_) mover_->SetCamera(camera);

	sword_->SetCamera(camera);

	// 必要なら武器や他のオブジェクトにもここで渡せる
	// if (weapon_) { weapon_->SetCamera(camera); } みたいな感じで拡張可能
}

void Player::PlayAnimaKey(PlayerAnimKey key)
{
	SetAnimationIfChanged(animaCtrl_.Resolve(key));
}

void Player::RequestAnimaKey(PlayerAnimKey key, int priority, float lockSec, float speed, bool forceRestart)
{
	// 低い優先度からの上書きは禁止（攻撃中に移動で潰さない）
	if (priority < currentAnimaPriority_) return;

	// 同名でも頭から再生し直したい場合は、SetAnimationIfChanged の同名ガードを外す。
	if (forceRestart) currentAnimationName_.clear();

	PlayAnimaKey(key);
	currentAnimaPriority_ = priority;

	// このアニメの再生速度を反映（移動系は既定の 1.0 で等倍に戻る）
	object3d_->SetAnimationSpeed(speed);

	// ロックは長い方を採用で上書き
	if (lockSec > 0.0f) {
		if (animaLockTimer_ < lockSec) animaLockTimer_ = lockSec;
	}
}

void Player::SetAnimationIfChanged(const std::string& name)
{
	if (name.empty()) return;              // 安全ガード
	if (currentAnimationName_ == name) return;

	// 攻撃系はワンショット再生にして、ブレンドで繋ぐ
	if (name.rfind("Attack", 0) == 0 || name.rfind("Skill", 0) == 0 || name.rfind("Ultimate", 0) == 0) {
		object3d_->SetAnimationOneShot(name);
	}
	else {
		object3d_->SetAnimation(name);
	}
	currentAnimationName_ = name;
}
