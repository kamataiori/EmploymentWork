#pragma once
#include "BaseScene.h"
#include "Camera/Camera.h"
#include "DrawLine.h"

#include "JuegoParticle/Editor/ParticleEditor.h"
#include "JuegoParticle/Render/ParticleRendererDX12.h"
#include "JuegoParticle/Integration/JuegoEngine/JuegoEngineEditorHost.h"
#include "JuegoParticle/Integration/JuegoEngine/JuegoEngineParticleGfx.h"

#include <memory>

// ===============================================
// ParticleEditorScene
// JuegoParticle の ParticleEditor を JuegoEngine のシーンとして動かすための薄いホスト。
// エディタ本体（UI・アセット編集・プレビュー再生）は JuegoParticle/Editor にあり、
// このシーンは「カメラ・グリッド・パーティクル描画」と「エディタへの画面の受け渡し」だけを行う。
// ===============================================
class ParticleEditorScene : public BaseScene
{
public:
	void Initialize() override;
	void Finalize() override;
	void Update() override;
	void BackGroundDraw() override;
	void Draw() override;
	void ForeGroundDraw() override;
	void Debug() override;

private:
	std::unique_ptr<Camera> camera_;
	Plane ground_{};

	// JuegoParticle
	std::unique_ptr<jparticle::juego::JuegoEngineParticleGfx> gfx_;
	std::unique_ptr<jparticle::dx12::ParticleRendererDX12> renderer_;
	std::unique_ptr<jparticle::juego::JuegoEngineEditorHost> editorHost_;
	std::unique_ptr<jparticle::editor::ParticleEditor> editor_;
};
