#include "JuegoEngineParticleGfx.h"

#include "Camera/Camera.h"
#include "DirectXCommon.h"
#include "Logger.h"
#include "MathFunctions.h"
#include "SrvManager.h"
#include "TextureManager.h"

#include <cstring>
#include <filesystem>
#include <system_error>

namespace jparticle::juego {

namespace {

Mat4 ToJp(const Matrix4x4& m)
{
	Mat4 r;
	std::memcpy(r.m, m.m, sizeof(r.m));
	return r;
}

} // namespace

JuegoEngineParticleGfx::JuegoEngineParticleGfx(DirectXCommon& dxCommon, SrvManager& srvManager, TextureManager& textureManager)
	: dxCommon_(dxCommon)
	, srvManager_(srvManager)
	, textureManager_(textureManager)
{
}

ID3D12Device* JuegoEngineParticleGfx::GetDevice()
{
	return dxCommon_.GetDevice().Get();
}

ID3D12GraphicsCommandList* JuegoEngineParticleGfx::GetCommandList()
{
	return dxCommon_.GetCommandList().Get();
}

dx12::SrvHandle JuegoEngineParticleGfx::AllocateSrv()
{
	if (!srvManager_.IsBelowMaxCount()) {
		Logger::Log("[jparticle] SrvManager is full\n");
		return {};
	}
	const uint32_t index = srvManager_.Allocate();
	dx12::SrvHandle handle;
	handle.cpu = srvManager_.GetCPUDescriptorHandle(index);
	handle.gpu = srvManager_.GetGPUDescriptorHandle(index);
	return handle;
}

D3D12_GPU_DESCRIPTOR_HANDLE JuegoEngineParticleGfx::LoadTexture(const std::string& path)
{
	// TextureManager は存在しないファイルで止まることがあるので先に確認する
	std::error_code ec;
	if (!std::filesystem::exists(path, ec)) { return {}; }
	textureManager_.LoadTexture(path);
	return textureManager_.GetSrvHandleGPU(path);
}

std::vector<uint8_t> JuegoEngineParticleGfx::CompileShader(const std::wstring& path, const wchar_t* profile)
{
	Microsoft::WRL::ComPtr<IDxcBlob> blob = dxCommon_.CompileShader(path, profile);
	if (!blob) { return {}; }
	const uint8_t* begin = static_cast<const uint8_t*>(blob->GetBufferPointer());
	return std::vector<uint8_t>(begin, begin + blob->GetBufferSize());
}

void JuegoEngineParticleGfx::Log(const std::string& message)
{
	Logger::Log(message + "\n");
}

dx12::CameraParams MakeCameraParams(const Camera& camera)
{
	dx12::CameraParams params;
	params.viewProjection = ToJp(camera.GetViewProjectionMatrix());
	// 旧 ParticleManager と同じく、スケール 1 のアフィン行列をカメラのワールド行列とする
	params.cameraWorld = ToJp(MakeAffineMatrix({ 1.0f, 1.0f, 1.0f }, camera.GetRotate(), camera.GetTranslate()));
	return params;
}

} // namespace jparticle::juego
