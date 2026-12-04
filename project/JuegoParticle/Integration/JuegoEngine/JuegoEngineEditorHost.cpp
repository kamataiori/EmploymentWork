#include "JuegoEngineEditorHost.h"

#include "Logger.h"
#include "PostEffectManager.h"
#include "SrvManager.h"
#include "TextureManager.h"
#include "WinApp.h"

#include <filesystem>
#include <system_error>

namespace jparticle::juego {

JuegoEngineEditorHost::JuegoEngineEditorHost(SrvManager& srvManager, TextureManager& textureManager, PostEffectManager& postEffectManager)
	: srvManager_(srvManager)
	, textureManager_(textureManager)
	, postEffectManager_(postEffectManager)
{
}

ImTextureID JuegoEngineEditorHost::GetViewportTexture()
{
	// MyGame の中央パネルと同じく、ポストエフェクト後の最終画面を表示する
	return static_cast<ImTextureID>(srvManager_.GetGPUDescriptorHandle(postEffectManager_.GetSrvIndex()).ptr);
}

float JuegoEngineEditorHost::GetViewportAspect()
{
	return static_cast<float>(WinApp::kClientWidth) / static_cast<float>(WinApp::kClientHeight);
}

ImTextureID JuegoEngineEditorHost::GetTextureThumbnail(const std::string& path)
{
	// TextureManager は存在しないファイルで止まることがあるので先に確認する
	std::error_code ec;
	if (!std::filesystem::exists(path, ec)) { return 0; }
	textureManager_.LoadTexture(path);
	return static_cast<ImTextureID>(textureManager_.GetSrvHandleGPU(path).ptr);
}

void JuegoEngineEditorHost::Log(const std::string& message)
{
	Logger::Log(message + "\n");
}

} // namespace jparticle::juego
