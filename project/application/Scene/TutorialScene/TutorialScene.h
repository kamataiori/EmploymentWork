#pragma once
#include "BaseScene.h"
#include "Object3d.h"
#include "DrawLine.h"
#include "DrawTriangle.h"
#include "Sprite.h"
#include "Fade.h"
#include "SkyBox.h"
#include <CollisionManager.h>
#include <FollowCamera.h>
#include <Player.h>
#include "JuegoParticle/Integration/JuegoEngine/GameParticles.h"
#include "GameSceneInput.h"
#include "application/Scene/TutorialScene/TutorialController.h"
#include <memory>

class TutorialScene : public BaseScene
{
public:
	//------メンバ関数------

	/// <summary>
	/// 初期化
	/// </summary>
	void Initialize() override;

	/// <summary>
	/// 終了
	/// </summary>
	void Finalize() override;

	/// <summary>
	/// 更新
	/// </summary>
	void Update() override;

	/// <summary>
	/// 背景描画
	/// </summary>
	void BackGroundDraw() override;

	/// <summary>
	/// 描画
	/// </summary>
	void Draw() override;

	/// <summary>
	/// 前景描画
	/// </summary>
	void ForeGroundDraw() override;

	/// <summary>
	/// デバッグ
	/// </summary>
	void Debug() override;

	/// <summary>
	/// 衝突判定と応答
	/// </summary>
	void CheckAllColisions();

	// マウスカーソル設定: チュートリアルもゲーム操作中なので非表示+閉じ込め
	bool ShouldShowCursor() const override { return false; }
	bool ShouldConfineCursor() const override { return true; }

private:

	// このシーンの入力。操作一式はゲームプレイと同じなので GameSceneInput を共用する
	// （同じ操作に別の割り当て表を2つ持たないため）。
	std::unique_ptr<GameSceneInput> sceneInput_;

	// シーンのパーティクル（プレイヤーより先に宣言して後に破棄させる）
	std::unique_ptr<jparticle::juego::GameParticles> particles_;

	std::unique_ptr<FollowCamera> followCamera;

	std::unique_ptr<Object3d> ground;

	std::unique_ptr<Object3d> sky;

	std::unique_ptr<Player> player_;

	std::unique_ptr<CollisionManager> collisionManager_;

	TutorialController tutorial_;
	std::unique_ptr<Sprite> guideSprite_;
	std::string currentGuidePath_;

};

