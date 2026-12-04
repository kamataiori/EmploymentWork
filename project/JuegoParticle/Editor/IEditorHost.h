#pragma once
#include "imgui.h"

#include <string>

namespace jparticle::editor {

// ===============================================
// IEditorHost
// ParticleEditor がホスト（ゲームエンジンのシーン / 単体エディタアプリ）から借りるものの窓口。
//
// エディタ自身は描画をしない。ホストは毎フレーム
//   1) editor.GetPreviewWorld() の粒子を editor.GetCameraTransform() のカメラで描き
//   2) その結果を GetViewportTexture() で ImGui に渡す
// という役割を持つ。
// ===============================================
class IEditorHost {
public:
	virtual ~IEditorHost() = default;

	// プレビュー画面のテクスチャ（ImGui::Image に渡す ID）。無ければ 0
	virtual ImTextureID GetViewportTexture() = 0;

	// プレビュー画面の縦横比（幅 / 高さ）。表示時に歪まないように使う
	virtual float GetViewportAspect() { return 16.0f / 9.0f; }

	// テクスチャ選択時のサムネイル。対応しないなら 0 を返せばよい
	virtual ImTextureID GetTextureThumbnail(const std::string& /*path*/) { return 0; }

	// ログ出力（任意）
	virtual void Log(const std::string& /*message*/) {}
};

} // namespace jparticle::editor
