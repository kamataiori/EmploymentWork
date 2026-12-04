#include "GameParticles.h"
#include "JuegoEngineParticleGfx.h"
#include "../../Render/ParticleRendererDX12.h"

#include "Camera/Camera.h"
#include "Logger.h"

namespace jparticle::juego {

GameParticles::GameParticles(DirectXCommon& dxCommon, SrvManager& srvManager, TextureManager& textureManager,
	const AssetPaths& paths)
	: library_(paths)
	, world_(library_)
{
	library_.SetLogHandler([](const std::string& message) { Logger::Log(message + "\n"); });
	library_.LoadAll();

	gfx_ = std::make_unique<JuegoEngineParticleGfx>(dxCommon, srvManager, textureManager);
	renderer_ = std::make_unique<dx12::ParticleRendererDX12>(*gfx_);
	if (!renderer_->IsValid()) {
		Logger::Log("[GameParticles] particle renderer init failed\n");
		renderer_.reset();
	}
}

GameParticles::~GameParticles() = default;

EffectHandle GameParticles::PlayEmitter(const std::string& name, const ::Transform& transform, Lifetime lifetime)
{
	return world_.PlayEmitter(name, ToJp(transform), lifetime);
}

EffectHandle GameParticles::PlaySystem(const std::string& name, const ::Transform& transform, Lifetime lifetime)
{
	return world_.PlaySystem(name, ToJp(transform), lifetime);
}

void GameParticles::PlaySystemIfIdle(EffectHandle& handle, const std::string& name, const ::Transform& transform)
{
	if (SystemInstance* instance = world_.Find(handle)) {
		instance->SetTransform(ToJp(transform));
		return;
	}
	handle = PlaySystem(name, transform);
}

void GameParticles::SetTransform(EffectHandle handle, const ::Transform& transform)
{
	if (SystemInstance* instance = world_.Find(handle)) {
		instance->SetTransform(ToJp(transform));
	}
}

void GameParticles::SetEmitting(EffectHandle handle, bool emitting)
{
	if (SystemInstance* instance = world_.Find(handle)) {
		instance->SetEmitting(emitting);
	}
}

bool GameParticles::IsAlive(EffectHandle handle) const
{
	return world_.Find(handle) != nullptr;
}

void GameParticles::Release(EffectHandle handle)
{
	world_.Release(handle);
}

void GameParticles::Destroy(EffectHandle handle)
{
	world_.Destroy(handle);
}

void GameParticles::Update(float dt)
{
	PollHotReload();
	world_.Update(dt);
}

void GameParticles::PollHotReload()
{
	if (!hotReloadEnabled_) { return; }

	// ファイルの更新確認は軽いが毎フレームは不要。エディタで保存してから反映までこの程度で十分
	constexpr std::chrono::milliseconds kHotReloadInterval{ 500 };
	const auto now = std::chrono::steady_clock::now();
	if (now - lastHotReloadCheck_ < kHotReloadInterval) { return; }
	lastHotReloadCheck_ = now;

	const AssetLibrary::ReloadReport report = library_.ReloadModified();
	if (report.Empty()) { return; }

	std::string message = "[GameParticles] hot reload:";
	for (const std::string& name : report.emitters) { message += " " + name; }
	for (const std::string& name : report.systems) { message += " " + name; }
	if (report.failed > 0) { message += " (failed " + std::to_string(report.failed) + ")"; }
	Logger::Log(message + "\n");
}

void GameParticles::Draw(const Camera& camera)
{
	if (!renderer_) { return; }
	renderer_->Prepare(world_, MakeCameraParams(camera));
	renderer_->Draw();
}

} // namespace jparticle::juego
