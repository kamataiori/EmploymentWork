#include "EditorApp.h"
#include "AppProtocol.h"

#include "imgui.h"
#include "imgui_impl_dx12.h"
#include "imgui_impl_win32.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <system_error>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace jparticle::app {

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

namespace {

const wchar_t* const kAppTitle = L"JuegoParticle Editor";
constexpr UINT kInitialWindowWidth = 1600;
constexpr UINT kInitialWindowHeight = 900;
// ビューポート（プレビュー）の解像度。エンジンの画面と同じ 16:9
constexpr UINT kViewportWidth = 1280;
constexpr UINT kViewportHeight = 720;

constexpr float kNearClip = 0.1f;
constexpr float kFarClip = 1000.0f;
constexpr float kMaxFrameDelta = 0.1f;       // 一時停止明けなどで dt が跳ねないように
constexpr float kTitleRefreshInterval = 0.5f;
constexpr DWORD kMinimizedSleepMs = 16;

constexpr float kFontSize = 18.0f;
const char* const kJapaneseFontPath = "Resources/fonts/NotoSansJP-VariableFont_wght.ttf";

const float kViewportClearColor[4] = { 0.10f, 0.10f, 0.12f, 1.0f };
const float kBackBufferClearColor[4] = { 0.06f, 0.06f, 0.06f, 1.0f };

// 剛体変換（スケール 1）の逆行列
Mat4 InverseRigid(const Mat4& m)
{
	Mat4 r = MakeIdentity();
	for (int i = 0; i < 3; ++i) {
		for (int j = 0; j < 3; ++j) { r.m[i][j] = m.m[j][i]; }
	}
	for (int j = 0; j < 3; ++j) {
		r.m[3][j] = -(m.m[3][0] * r.m[0][j] + m.m[3][1] * r.m[1][j] + m.m[3][2] * r.m[2][j]);
	}
	return r;
}

// エンジンの MakePerspectiveFovMatrix と同じ（左手系・行ベクトル）
Mat4 MakePerspective(float fovY, float aspect, float nearClip, float farClip)
{
	Mat4 m{};
	const float cot = 1.0f / std::tan(fovY * 0.5f);
	m.m[0][0] = cot / aspect;
	m.m[1][1] = cot;
	m.m[2][2] = farClip / (farClip - nearClip);
	m.m[2][3] = 1.0f;
	m.m[3][2] = -nearClip * farClip / (farClip - nearClip);
	return m;
}

void Transition(ID3D12GraphicsCommandList* list, ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
{
	D3D12_RESOURCE_BARRIER barrier{};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Transition.pResource = resource;
	barrier.Transition.StateBefore = before;
	barrier.Transition.StateAfter = after;
	barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
	list->ResourceBarrier(1, &barrier);
}

// Resources/Particle を含むフォルダ（= アセットのルート）を探す
fs::path FindProjectRoot()
{
	auto isRoot = [](const fs::path& p) {
		std::error_code ec;
		return fs::is_directory(p / "Resources" / "Particle", ec);
	};
	std::error_code ec;
	const fs::path cwd = fs::current_path(ec);
	if (isRoot(cwd)) { return cwd; }

	wchar_t exePath[MAX_PATH]{};
	GetModuleFileNameW(nullptr, exePath, MAX_PATH);
	for (fs::path dir = fs::path(exePath).parent_path(); !dir.empty(); dir = dir.parent_path()) {
		if (isRoot(dir)) { return dir; }
		if (isRoot(dir / "project")) { return dir / "project"; }
		if (dir == dir.parent_path()) { break; }
	}
	return {};
}


} // namespace

// ===============================================
// Host（IEditorHost）
// ===============================================
ImTextureID EditorApp::Host::GetViewportTexture()
{
	return static_cast<ImTextureID>(app_.viewportSrv_.gpu.ptr);
}

float EditorApp::Host::GetViewportAspect()
{
	return static_cast<float>(app_.viewportWidth_) / static_cast<float>(app_.viewportHeight_);
}

ImTextureID EditorApp::Host::GetTextureThumbnail(const std::string& path)
{
	return static_cast<ImTextureID>(app_.gfx_.LoadTexture(path).ptr);
}

void EditorApp::Host::Log(const std::string& message)
{
	app_.gfx_.Log(message);
}

// ===============================================
// 起動・終了
// ===============================================
EditorApp::EditorApp() = default;

EditorApp::~EditorApp()
{
	if (imguiInitialized_) {
		gfx_.WaitForGpu();
		ImGui_ImplDX12_Shutdown();
		ImGui_ImplWin32_Shutdown();
		ImGui::DestroyContext();
	}
	editor_.reset();
	host_.reset();
	renderer_.reset();
	gfx_.Finalize();
	if (hwnd_) { DestroyWindow(hwnd_); }
}

int EditorApp::Run(const AppOptions& options)
{
	// ----- アセットのルートを決めてカレントにする（相対パスの基準） -----
	const fs::path root = options.rootDirectory.empty() ? FindProjectRoot() : fs::path(options.rootDirectory);
	std::error_code ec;
	if (root.empty() || !fs::is_directory(root / "Resources" / "Particle", ec)) {
		MessageBoxW(nullptr,
			L"アセットのフォルダ（Resources/Particle を含むフォルダ）が見つかりません。\n"
			L"--root <フォルダ> で指定してください。", kAppTitle, MB_ICONERROR);
		return 1;
	}
	fs::current_path(root, ec);

	if (!gfx_.Initialize(options.debugLayer)) {
		MessageBoxW(nullptr, L"Direct3D 12 の初期化に失敗しました。", kAppTitle, MB_ICONERROR);
		return 1;
	}
	if (!CreateAppWindow() || !CreateSwapChain() || !CreateViewportTarget(kViewportWidth, kViewportHeight)) {
		MessageBoxW(nullptr, L"ウィンドウ / スワップチェーンの作成に失敗しました。", kAppTitle, MB_ICONERROR);
		return 1;
	}
	grid_.Initialize(gfx_, kRenderTargetViewFormat, kDepthFormat); // 失敗してもグリッドが出ないだけ

	renderer_ = std::make_unique<dx12::ParticleRendererDX12>(gfx_);
	if (!renderer_->IsValid()) {
		MessageBoxW(nullptr, L"パーティクル描画の初期化に失敗しました（シェーダー / dxcompiler.dll を確認）。", kAppTitle, MB_ICONERROR);
		return 1;
	}
	if (!InitializeImGui()) { return 1; }

	host_ = std::make_unique<Host>(*this);
	editor_ = std::make_unique<editor::ParticleEditor>(*host_);
	if (!options.openAsset.empty() && !editor_->OpenSystem(options.openAsset)) {
		editor_->OpenEmitter(options.openAsset);
	}

	ShowWindow(hwnd_, SW_SHOWDEFAULT);
	UpdateWindow(hwnd_);
	lastTime_ = std::chrono::steady_clock::now();

	// ----- メインループ -----
	MSG msg{};
	while (running_) {
		while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
			TranslateMessage(&msg);
			DispatchMessageW(&msg);
			if (msg.message == WM_QUIT) { running_ = false; }
		}
		if (!running_) { break; }

		const auto now = std::chrono::steady_clock::now();
		float dt = std::chrono::duration<float>(now - lastTime_).count();
		lastTime_ = now;
		dt = (std::min)(dt, kMaxFrameDelta);

		if (clientWidth_ == 0 || clientHeight_ == 0) {
			Sleep(kMinimizedSleepMs); // 最小化中は描かない
			continue;
		}
		Frame(dt);
	}
	return 0;
}

// ===============================================
// ウィンドウ・スワップチェーン
// ===============================================
bool EditorApp::CreateAppWindow()
{
	WNDCLASSEXW wc{};
	wc.cbSize = sizeof(wc);
	wc.style = CS_HREDRAW | CS_VREDRAW;
	wc.lpfnWndProc = &EditorApp::WndProc;
	wc.hInstance = GetModuleHandleW(nullptr);
	wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
	wc.lpszClassName = kWindowClassName;
	RegisterClassExW(&wc);

	RECT rect{ 0, 0, static_cast<LONG>(kInitialWindowWidth), static_cast<LONG>(kInitialWindowHeight) };
	AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);
	hwnd_ = CreateWindowExW(0, kWindowClassName, kAppTitle, WS_OVERLAPPEDWINDOW,
		CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left, rect.bottom - rect.top,
		nullptr, nullptr, wc.hInstance, this);
	if (!hwnd_) { return false; }

	RECT client{};
	GetClientRect(hwnd_, &client);
	clientWidth_ = static_cast<UINT>(client.right - client.left);
	clientHeight_ = static_cast<UINT>(client.bottom - client.top);
	return true;
}

bool EditorApp::CreateSwapChain()
{
	DXGI_SWAP_CHAIN_DESC1 desc{};
	desc.Width = clientWidth_;
	desc.Height = clientHeight_;
	desc.Format = kBackBufferFormat;
	desc.SampleDesc.Count = 1;
	desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	desc.BufferCount = kBackBufferCount;
	desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;

	ComPtr<IDXGISwapChain1> swapChain1;
	if (FAILED(gfx_.GetFactory()->CreateSwapChainForHwnd(gfx_.GetQueue(), hwnd_, &desc, nullptr, nullptr, &swapChain1))) {
		return false;
	}
	gfx_.GetFactory()->MakeWindowAssociation(hwnd_, DXGI_MWA_NO_ALT_ENTER);
	swapChain1.As(&swapChain_);

	// RTV：バックバッファ分 + ビューポート 1
	D3D12_DESCRIPTOR_HEAP_DESC rtvDesc{};
	rtvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
	rtvDesc.NumDescriptors = kBackBufferCount + 1;
	if (FAILED(gfx_.GetDevice()->CreateDescriptorHeap(&rtvDesc, IID_PPV_ARGS(&rtvHeap_)))) { return false; }
	rtvDescriptorSize_ = gfx_.GetDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

	D3D12_DESCRIPTOR_HEAP_DESC dsvDesc{};
	dsvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
	dsvDesc.NumDescriptors = 1;
	if (FAILED(gfx_.GetDevice()->CreateDescriptorHeap(&dsvDesc, IID_PPV_ARGS(&dsvHeap_)))) { return false; }

	CreateBackBufferViews();
	return true;
}

void EditorApp::CreateBackBufferViews()
{
	// UNORM のバッファに sRGB のビューで書く（エンジンと同じ）
	D3D12_RENDER_TARGET_VIEW_DESC rtv{};
	rtv.Format = kRenderTargetViewFormat;
	rtv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
	D3D12_CPU_DESCRIPTOR_HANDLE handle = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
	for (UINT i = 0; i < kBackBufferCount; ++i) {
		swapChain_->GetBuffer(i, IID_PPV_ARGS(&backBuffers_[i]));
		gfx_.GetDevice()->CreateRenderTargetView(backBuffers_[i].Get(), &rtv, handle);
		handle.ptr += rtvDescriptorSize_;
	}
}

void EditorApp::ResizeSwapChain(UINT width, UINT height)
{
	clientWidth_ = width;
	clientHeight_ = height;
	if (!swapChain_ || width == 0 || height == 0) { return; }
	gfx_.WaitForGpu();
	for (auto& buffer : backBuffers_) { buffer.Reset(); }
	swapChain_->ResizeBuffers(kBackBufferCount, width, height, kBackBufferFormat, 0);
	CreateBackBufferViews();
}

bool EditorApp::CreateViewportTarget(UINT width, UINT height)
{
	ID3D12Device* device = gfx_.GetDevice();
	viewportWidth_ = width;
	viewportHeight_ = height;

	D3D12_HEAP_PROPERTIES heap{};
	heap.Type = D3D12_HEAP_TYPE_DEFAULT;

	// 色（描画後は SRV として ImGui に渡すので初期状態は PIXEL_SHADER_RESOURCE）
	D3D12_RESOURCE_DESC color{};
	color.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	color.Width = width;
	color.Height = height;
	color.DepthOrArraySize = 1;
	color.MipLevels = 1;
	color.Format = kRenderTargetViewFormat;
	color.SampleDesc.Count = 1;
	color.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
	D3D12_CLEAR_VALUE colorClear{};
	colorClear.Format = kRenderTargetViewFormat;
	std::copy(std::begin(kViewportClearColor), std::end(kViewportClearColor), colorClear.Color);
	if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &color,
		D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &colorClear, IID_PPV_ARGS(&viewportColor_)))) {
		return false;
	}

	D3D12_RESOURCE_DESC depth = color;
	depth.Format = kDepthFormat;
	depth.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
	D3D12_CLEAR_VALUE depthClear{};
	depthClear.Format = kDepthFormat;
	depthClear.DepthStencil.Depth = 1.0f;
	if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &depth,
		D3D12_RESOURCE_STATE_DEPTH_WRITE, &depthClear, IID_PPV_ARGS(&viewportDepth_)))) {
		return false;
	}

	D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
	rtv.ptr += static_cast<SIZE_T>(rtvDescriptorSize_) * kBackBufferCount;
	device->CreateRenderTargetView(viewportColor_.Get(), nullptr, rtv);
	device->CreateDepthStencilView(viewportDepth_.Get(), nullptr, dsvHeap_->GetCPUDescriptorHandleForHeapStart());

	viewportSrv_ = gfx_.AllocateSrv();
	D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
	srv.Format = kRenderTargetViewFormat;
	srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srv.Texture2D.MipLevels = 1;
	device->CreateShaderResourceView(viewportColor_.Get(), &srv, viewportSrv_.cpu);
	return true;
}

bool EditorApp::InitializeImGui()
{
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGuiIO& io = ImGui::GetIO();
	io.IniFilename = nullptr; // レイアウトはエディタが毎フレーム決めるので保存しない
	ImGui::StyleColorsDark();

	std::error_code ec;
	if (fs::exists(kJapaneseFontPath, ec)) {
		ImFontConfig config;
		config.OversampleH = 3;
		config.OversampleV = 3;
		config.PixelSnapH = true;
		io.Fonts->AddFontFromFileTTF(kJapaneseFontPath, kFontSize, &config, io.Fonts->GetGlyphRangesJapanese());
	}
	else {
		gfx_.Log("[ParticleEditorApp] 日本語フォントが見つからないため既定フォントを使います");
	}

	ImGui_ImplWin32_Init(hwnd_);
	imguiFontSrv_ = gfx_.AllocateSrv();
	ImGui_ImplDX12_Init(gfx_.GetDevice(), static_cast<int>(kBackBufferCount), kRenderTargetViewFormat,
		gfx_.GetSrvHeap(), imguiFontSrv_.cpu, imguiFontSrv_.gpu);
	imguiInitialized_ = true;
	return true;
}

// ===============================================
// 毎フレーム
// ===============================================
void EditorApp::Frame(float dt)
{
	ImGui_ImplDX12_NewFrame();
	ImGui_ImplWin32_NewFrame();
	ImGui::NewFrame();

	editor_->Update(dt);

	// エディタのオービットカメラから行列を作る
	const Transform cameraTransform = editor_->GetCameraTransform();
	CameraParams camera;
	camera.cameraWorld = MakeAffine({ 1.0f, 1.0f, 1.0f }, cameraTransform.rotate, cameraTransform.translate);
	const float aspect = static_cast<float>(viewportWidth_) / static_cast<float>(viewportHeight_);
	camera.viewProjection = Multiply(InverseRigid(camera.cameraWorld),
		MakePerspective(editor_->GetCamera().fovY, aspect, kNearClip, kFarClip));
	renderer_->Prepare(editor_->GetPreviewWorld(), camera);
	editor_->SetGpuParticleCount(renderer_->GetGpuParticleCount());

	const ImGuiViewport* mainViewport = ImGui::GetMainViewport();
	editor_->DrawUI(mainViewport->WorkPos, mainViewport->WorkSize);
	ImGui::Render();

	ID3D12GraphicsCommandList* list = gfx_.GetCommandList();
	ID3D12DescriptorHeap* heaps[] = { gfx_.GetSrvHeap() };
	list->SetDescriptorHeaps(1, heaps);

	// ----- 1) ビューポートにグリッドとパーティクルを描く -----
	D3D12_CPU_DESCRIPTOR_HANDLE viewportRtv = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
	viewportRtv.ptr += static_cast<SIZE_T>(rtvDescriptorSize_) * kBackBufferCount;
	const D3D12_CPU_DESCRIPTOR_HANDLE dsv = dsvHeap_->GetCPUDescriptorHandleForHeapStart();

	Transition(list, viewportColor_.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
	list->OMSetRenderTargets(1, &viewportRtv, FALSE, &dsv);
	list->ClearRenderTargetView(viewportRtv, kViewportClearColor, 0, nullptr);
	list->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
	const D3D12_VIEWPORT viewport{ 0.0f, 0.0f, static_cast<float>(viewportWidth_), static_cast<float>(viewportHeight_), 0.0f, 1.0f };
	const D3D12_RECT scissor{ 0, 0, static_cast<LONG>(viewportWidth_), static_cast<LONG>(viewportHeight_) };
	list->RSSetViewports(1, &viewport);
	list->RSSetScissorRects(1, &scissor);
	grid_.Draw(list, camera.viewProjection);
	renderer_->Draw();
	Transition(list, viewportColor_.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

	// ----- 2) バックバッファに ImGui を描く -----
	const UINT backIndex = swapChain_->GetCurrentBackBufferIndex();
	D3D12_CPU_DESCRIPTOR_HANDLE backRtv = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
	backRtv.ptr += static_cast<SIZE_T>(rtvDescriptorSize_) * backIndex;
	Transition(list, backBuffers_[backIndex].Get(), D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
	list->OMSetRenderTargets(1, &backRtv, FALSE, nullptr);
	list->ClearRenderTargetView(backRtv, kBackBufferClearColor, 0, nullptr);
	ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), list);
	Transition(list, backBuffers_[backIndex].Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);

	// 毎フレーム GPU を待つ単純な同期（エディタなので十分）
	gfx_.ExecuteAndWait();
	swapChain_->Present(1, 0);

	titleTimer_ -= dt;
	if (titleTimer_ <= 0.0f) {
		UpdateWindowTitle();
		titleTimer_ = kTitleRefreshInterval;
	}
}

void EditorApp::UpdateWindowTitle()
{
	std::wstring title = kAppTitle;
	std::error_code ec;
	title += L" - " + fs::current_path(ec).wstring();
	if (editor_ && editor_->HasUnsavedChanges()) { title += L" *"; }
	SetWindowTextW(hwnd_, title.c_str());
}

bool EditorApp::ConfirmClose()
{
	if (!editor_ || !editor_->HasUnsavedChanges()) { return true; }
	const int answer = MessageBoxW(hwnd_, L"未保存の変更があります。保存して終了しますか？", kAppTitle,
		MB_YESNOCANCEL | MB_ICONWARNING);
	if (answer == IDYES) {
		editor_->SaveAll();
		return true;
	}
	return answer == IDNO;
}

// ===============================================
// ウィンドウメッセージ
// ===============================================
LRESULT CALLBACK EditorApp::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	if (msg == WM_NCCREATE) {
		const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
		SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
	}
	if (ImGui::GetCurrentContext() && ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam)) {
		return true;
	}
	auto* app = reinterpret_cast<EditorApp*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
	if (app && app->hwnd_ == hwnd) {
		return app->HandleMessage(msg, wParam, lParam);
	}
	return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT EditorApp::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam)
{
	switch (msg) {
	case WM_SIZE:
		if (wParam == SIZE_MINIMIZED) {
			clientWidth_ = 0;
			clientHeight_ = 0;
		}
		else {
			ResizeSwapChain(LOWORD(lParam), HIWORD(lParam));
		}
		return 0;
	case WM_CLOSE:
		if (ConfirmClose()) { running_ = false; }
		return 0;
	case WM_DESTROY:
		PostQuitMessage(0);
		return 0;
	case WM_COPYDATA: {
		// ゲームなど外部から「このアセットを開いて」（AppProtocol.h 参照）
		const auto* data = reinterpret_cast<const COPYDATASTRUCT*>(lParam);
		if (data && data->dwData == kCopyDataOpenAsset && editor_) {
			const std::string asset(static_cast<const char*>(data->lpData), data->cbData);
			if (!editor_->OpenSystem(asset)) { editor_->OpenEmitter(asset); }
			return TRUE;
		}
		break;
	}
	default:
		break;
	}
	return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

} // namespace jparticle::app
