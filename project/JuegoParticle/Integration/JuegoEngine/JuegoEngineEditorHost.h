#pragma once
// ===============================================
// JuegoEngine のシーン内で ParticleEditor を動かすためのホスト実装
// ・ビューポート = エンジンの最終画面（PostEffectManager の出力）
// ・サムネイル   = TextureManager で読み込んだテクスチャ
// ※ゲームプロジェクト側でコンパイルする（エンジンのヘッダが必要なため）
// ===============================================
#include "../../Editor/IEditorHost.h"

class PostEffectManager;
class SrvManager;
class TextureManager;

namespace jparticle::juego {

class JuegoEngineEditorHost final : public editor::IEditorHost {
public:
	JuegoEngineEditorHost(SrvManager& srvManager, TextureManager& textureManager, PostEffectManager& postEffectManager);

	ImTextureID GetViewportTexture() override;
	float GetViewportAspect() override;
	ImTextureID GetTextureThumbnail(const std::string& path) override;
	void Log(const std::string& message) override;

private:
	SrvManager& srvManager_;
	TextureManager& textureManager_;
	PostEffectManager& postEffectManager_;
};

} // namespace jparticle::juego
