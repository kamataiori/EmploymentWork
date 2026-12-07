#include "ParticleEditorScene.h"

#include "DirectXCommon.h"
#include "Logger.h"
#include "Object3dCommon.h"
#include "PostEffectManager.h"
#include "Skinning.h"
#include "SpriteCommon.h"
#include "SrvManager.h"
#include "TextureManager.h"
#include "engine/TimeManager.h"

namespace {
// グリッド（旧エディタと同じ見た目）
constexpr float kGroundNormalY = 5.0f;
constexpr float kGroundDistance = -0.5f;
constexpr float kGroundSize = 100.0f;
constexpr int   kGroundDivisions = 36;
} // namespace

void ParticleEditorScene::Initialize()
{
	// ===== ライト =====
	BaseScene::GetLight()->Initialize();
	BaseScene::GetLight()->SetDirectionalLightIntensity({ 1.0f });
	BaseScene::GetLight()->SetDirectionalLightColor({ 1.0f, 1.0f, 1.0f, 1.0f });

	// ===== カメラ（姿勢は毎フレームエディタのオービットカメラから反映） =====
	camera_ = std::make_unique<Camera>();

	// ===== グリッド =====
	DrawLine::GetInstance()->SetCamera(camera_.get());
	ground_.normal = { 0.0f, kGroundNormalY, 0.0f };
	ground_.distance = kGroundDistance;
	ground_.size = kGroundSize;
	ground_.divisions = kGroundDivisions;

	// ===== JuegoParticle：描画 =====
	gfx_ = std::make_unique<jparticle::juego::JuegoEngineParticleGfx>(
		*DirectXCommon::GetInstance(), *SrvManager::GetInstance(), *TextureManager::GetInstance());
	renderer_ = std::make_unique<jparticle::dx12::ParticleRendererDX12>(*gfx_);
	if (!renderer_->IsValid()) {
		Logger::Log("[ParticleEditorScene] particle renderer init failed\n");
		renderer_.reset();
	}

	// ===== JuegoParticle：エディタ =====
	editorHost_ = std::make_unique<jparticle::juego::JuegoEngineEditorHost>(
		*SrvManager::GetInstance(), *TextureManager::GetInstance(), *PostEffectManager::GetInstance());
	editor_ = std::make_unique<jparticle::editor::ParticleEditor>(*editorHost_);
}

void ParticleEditorScene::Finalize()
{
	editor_.reset();
	editorHost_.reset();
	renderer_.reset();
	gfx_.reset();
}

void ParticleEditorScene::Update()
{
	// エディタのプレビューはゲームのタイムスケールに影響されない時間で回す
	const float dt = TimeManager::GetInstance()->GetUnscaledDeltaTime();

	editor_->Update(dt);

	// エディタのオービットカメラ → エンジンのカメラ
	const jparticle::Transform cameraTransform = editor_->GetCameraTransform();
	camera_->SetTranslate(jparticle::juego::ToEngine(cameraTransform.translate));
	camera_->SetRotate(jparticle::juego::ToEngine(cameraTransform.rotate));
	camera_->Update();

	if (renderer_) {
		renderer_->Prepare(editor_->GetPreviewWorld(), jparticle::juego::MakeCameraParams(*camera_));
		editor_->SetGpuParticleCount(renderer_->GetGpuParticleCount());
	}

	Debug();
}

void ParticleEditorScene::BackGroundDraw()
{
	SpriteCommon::GetInstance()->CommonSetting();
}

void ParticleEditorScene::Draw()
{
	Object3dCommon::GetInstance()->CommonSetting();
	Skinning::GetInstance()->CommonSetting();

	DrawLine::GetInstance()->DrawPlane(ground_);
}

void ParticleEditorScene::ForeGroundDraw()
{
	SpriteCommon::GetInstance()->CommonSetting();

	if (renderer_) {
		renderer_->Draw();
	}
}

void ParticleEditorScene::Debug()
{
#ifdef USE_IMGUI
	// エディタはメインビューポートの作業領域いっぱいに描く
	const ImGuiViewport* viewport = ImGui::GetMainViewport();
	editor_->DrawUI(viewport->WorkPos, viewport->WorkSize);
#endif // USE_IMGUI
}
