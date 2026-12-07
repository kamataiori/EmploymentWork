#include "GameParticles.h"
#include "JuegoEngineParticleGfx.h"
#include "../../Render/ParticleRendererDX12.h"

#include "Camera/Camera.h"
#include "Logger.h"
#include "Matrix4x4.h"

#include <algorithm>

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

EffectHandle GameParticles::PlayEmitter(const std::string& name, const ::Transform& transform, Lifetime lifetime,
	const EffectParams& params)
{
	return world_.PlayEmitter(name, ToJp(transform), lifetime, params);
}

EffectHandle GameParticles::PlaySystem(const std::string& name, const ::Transform& transform, Lifetime lifetime,
	const EffectParams& params)
{
	return world_.PlaySystem(name, ToJp(transform), lifetime, params);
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

void GameParticles::SetTransform(EffectHandle handle, const Vector3& position, const Vector3& forward, const Vector3& up)
{
	SetTransform(handle, MakeEffectTransform(position, forward, up));
}

void GameParticles::SetTransform(EffectHandle handle, const Matrix4x4& world)
{
	SetTransform(handle, MakeEffectTransform(world));
}

::Transform MakeEffectTransform(const Vector3& position, const Vector3& forward, const Vector3& up)
{
	::Transform t{};
	t.scale = { 1.0f, 1.0f, 1.0f };
	t.translate = position;
	if (Length(ToJp(forward)) > 0.0f) {
		t.rotate = ToEngine(EulerFromForward(ToJp(forward), ToJp(up)));
	}
	return t;
}

::Transform MakeEffectTransform(const Matrix4x4& world)
{
	// 各行が回転後の X・Y・Z 軸（長さが拡大率）
	const Vec3 axisX{ world.m[0][0], world.m[0][1], world.m[0][2] };
	const Vec3 axisY{ world.m[1][0], world.m[1][1], world.m[1][2] };
	const Vec3 axisZ{ world.m[2][0], world.m[2][1], world.m[2][2] };
	::Transform t{};
	t.scale = { Length(axisX), Length(axisY), Length(axisZ) };
	t.translate = { world.m[3][0], world.m[3][1], world.m[3][2] };
	// 正面（Z）を優先して直交化し、拡大縮小・わずかなゆがみを取り除く
	t.rotate = ToEngine(EulerFromForward(axisZ, axisY));
	return t;
}

void GameParticles::SetEmitting(EffectHandle handle, bool emitting)
{
	if (SystemInstance* instance = world_.Find(handle)) {
		instance->SetEmitting(emitting);
	}
}

void GameParticles::SetParams(EffectHandle handle, const EffectParams& params)
{
	if (SystemInstance* instance = world_.Find(handle)) {
		instance->SetParams(params);
	}
}

GameParticles::ListenerId GameParticles::AddEventListener(EventListener listener)
{
	const ListenerId id = nextListenerId_++;
	if (nextListenerId_ == 0) { nextListenerId_ = 1; } // 0 は使わない
	listeners_.push_back({ id, std::move(listener) });
	return id;
}

void GameParticles::RemoveEventListener(ListenerId id)
{
	for (Listener& l : listeners_) {
		if (l.id == id) { l.fn = nullptr; }
	}
}

void GameParticles::DispatchEvents()
{
	// 外されたものを詰める（配信中には詰めない）
	listeners_.erase(std::remove_if(listeners_.begin(), listeners_.end(),
		[](const Listener& l) { return !l.fn; }), listeners_.end());

	const std::vector<EffectEvent>& events = world_.GetEvents();
	if (events.empty()) { return; }
	// 受け取り中に追加されたものは今回は呼ばない。
	// 受け取り中の追加で配列が作り直されても壊れないよう、添字で回し、呼ぶ関数は写してから呼ぶ
	const size_t count = listeners_.size();
	for (const EffectEvent& event : events) {
		for (size_t i = 0; i < count; ++i) {
			const EventListener fn = listeners_[i].fn;
			if (fn) { fn(event); }
		}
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
	DispatchEvents();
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
