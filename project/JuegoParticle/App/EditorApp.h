#pragma once
#include "StandaloneGfx.h"
#include "GridRenderer.h"
#include "../Editor/ParticleEditor.h"
#include "../Render/ParticleRendererDX12.h"

#include <windows.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <array>
#include <chrono>
#include <memory>
#include <string>

namespace jparticle::app {

// 起動オプション
struct AppOptions {
	std::wstring rootDirectory;   // 空なら自動検出（Resources/Particle を含むフォルダ）
	std::string openAsset;        // 起動時に開く System / Emitter 名
	bool debugLayer = false;
};

// ===============================================
// EditorApp
// ParticleEditor を単体で動かすアプリ本体（Win32 ウィンドウ + DX12 + ImGui）。
// ゲームエンジン（Framework / SceneManager / DirectXCommon など）は一切使わない。
// ===============================================
class EditorApp {
public:
	EditorApp();
	~EditorApp();

	int Run(const AppOptions& options);

private:
	// IEditorHost：ビューポート = 自前のオフスクリーン RT
	class Host final : public editor::IEditorHost {
	public:
		explicit Host(EditorApp& app) : app_(app) {}
		ImTextureID GetViewportTexture() override;
		float GetViewportAspect() override;
		ImTextureID GetTextureThumbnail(const std::string& path) override;
		void Log(const std::string& message) override;
	private:
		EditorApp& app_;
	};

	static constexpr UINT kBackBufferCount = 2;
	static constexpr DXGI_FORMAT kBackBufferFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
	static constexpr DXGI_FORMAT kRenderTargetViewFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
	static constexpr DXGI_FORMAT kDepthFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;

	bool CreateAppWindow();
	bool CreateSwapChain();
	void CreateBackBufferViews();
	void ResizeSwapChain(UINT width, UINT height);
	bool CreateViewportTarget(UINT width, UINT height);
	bool InitializeImGui();
	void Frame(float dt);
	void UpdateWindowTitle();
	bool ConfirmClose();

	static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
	LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

	HWND hwnd_ = nullptr;
	bool running_ = true;
	UINT clientWidth_ = 0;
	UINT clientHeight_ = 0;

	StandaloneGfx gfx_;

	// スワップチェーン
	Microsoft::WRL::ComPtr<IDXGISwapChain4> swapChain_;
	std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, kBackBufferCount> backBuffers_;
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvHeap_;
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> dsvHeap_;
	UINT rtvDescriptorSize_ = 0;

	// ビューポート（パーティクルのプレビュー先）
	Microsoft::WRL::ComPtr<ID3D12Resource> viewportColor_;
	Microsoft::WRL::ComPtr<ID3D12Resource> viewportDepth_;
	dx12::SrvHandle viewportSrv_;
	UINT viewportWidth_ = 0;
	UINT viewportHeight_ = 0;

	dx12::SrvHandle imguiFontSrv_;
	bool imguiInitialized_ = false;

	GridRenderer grid_;
	std::unique_ptr<dx12::ParticleRendererDX12> renderer_;
	std::unique_ptr<Host> host_;
	std::unique_ptr<editor::ParticleEditor> editor_;

	std::chrono::steady_clock::time_point lastTime_;
	float titleTimer_ = 0.0f;
};

} // namespace jparticle::app
