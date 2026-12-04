#include "StandaloneGfx.h"

#include <d3d12.h>
#include <dxcapi.h>
#include <DirectXTex/DirectXTex.h>
#include <DirectXTex/d3dx12.h>

#include <filesystem>
#include <system_error>

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dxcompiler.lib")

namespace jparticle::app {

using Microsoft::WRL::ComPtr;

namespace {

std::wstring ToWide(const std::string& s)
{
	if (s.empty()) { return {}; }
	const int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
	std::wstring w(static_cast<size_t>(len), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), len);
	return w;
}

std::string ToUtf8(const std::wstring& w)
{
	if (w.empty()) { return {}; }
	const int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
	std::string s(static_cast<size_t>(len), '\0');
	WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), len, nullptr, nullptr);
	return s;
}

} // namespace

bool StandaloneGfx::Initialize(bool enableDebugLayer)
{
	if (enableDebugLayer) {
		ComPtr<ID3D12Debug> debug;
		if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) {
			debug->EnableDebugLayer();
		}
	}

	if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory_)))) { return false; }

	// 高性能 GPU を優先して選ぶ
	ComPtr<IDXGIAdapter1> adapter;
	for (UINT i = 0; factory_->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter)) != DXGI_ERROR_NOT_FOUND; ++i) {
		DXGI_ADAPTER_DESC1 desc{};
		adapter->GetDesc1(&desc);
		if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) { continue; }
		if (SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device_)))) {
			Log("[ParticleEditorApp] GPU: " + ToUtf8(desc.Description));
			break;
		}
	}
	if (!device_) { return false; }

	D3D12_COMMAND_QUEUE_DESC queueDesc{};
	queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
	if (FAILED(device_->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&queue_)))) { return false; }
	if (FAILED(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator_)))) { return false; }
	if (FAILED(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator_.Get(), nullptr, IID_PPV_ARGS(&commandList_)))) { return false; }
	if (FAILED(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)))) { return false; }
	fenceEvent_ = CreateEvent(nullptr, FALSE, FALSE, nullptr);

	D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
	heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	heapDesc.NumDescriptors = kSrvHeapSize;
	heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
	if (FAILED(device_->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&srvHeap_)))) { return false; }
	srvDescriptorSize_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	return true;
}

void StandaloneGfx::Finalize()
{
	if (queue_) { WaitForGpu(); }
	textures_.clear();
	if (fenceEvent_) {
		CloseHandle(fenceEvent_);
		fenceEvent_ = nullptr;
	}
}

dx12::SrvHandle StandaloneGfx::AllocateSrv()
{
	if (srvNext_ >= kSrvHeapSize) {
		Log("[ParticleEditorApp] SRV heap is full");
		return {};
	}
	dx12::SrvHandle handle;
	handle.cpu = srvHeap_->GetCPUDescriptorHandleForHeapStart();
	handle.gpu = srvHeap_->GetGPUDescriptorHandleForHeapStart();
	handle.cpu.ptr += static_cast<SIZE_T>(srvDescriptorSize_) * srvNext_;
	handle.gpu.ptr += static_cast<UINT64>(srvDescriptorSize_) * srvNext_;
	++srvNext_;
	return handle;
}

void StandaloneGfx::WaitForGpu()
{
	queue_->Signal(fence_.Get(), ++fenceValue_);
	if (fence_->GetCompletedValue() < fenceValue_) {
		fence_->SetEventOnCompletion(fenceValue_, fenceEvent_);
		WaitForSingleObject(fenceEvent_, INFINITE);
	}
}

void StandaloneGfx::ExecuteAndWait()
{
	commandList_->Close();
	ID3D12CommandList* lists[] = { commandList_.Get() };
	queue_->ExecuteCommandLists(1, lists);
	WaitForGpu();
	allocator_->Reset();
	commandList_->Reset(allocator_.Get(), nullptr);
}

D3D12_GPU_DESCRIPTOR_HANDLE StandaloneGfx::LoadTexture(const std::string& path)
{
	auto cached = textures_.find(path);
	if (cached != textures_.end()) { return cached->second.gpu; }
	Texture& entry = textures_[path]; // 失敗時も空のまま登録する

	const std::wstring widePath = ToWide(path);
	std::error_code ec;
	if (!std::filesystem::exists(widePath, ec)) {
		Log("[ParticleEditorApp] texture not found: " + path);
		return {};
	}

	// エンジンの TextureManager と同じ読み方（DDS はそのまま、それ以外は sRGB として WIC で読み、ミップを作る）
	DirectX::ScratchImage image;
	const bool isDds = std::filesystem::path(widePath).extension() == L".dds";
	HRESULT hr = isDds
		? DirectX::LoadFromDDSFile(widePath.c_str(), DirectX::DDS_FLAGS_NONE, nullptr, image)
		: DirectX::LoadFromWICFile(widePath.c_str(), DirectX::WIC_FLAGS_FORCE_SRGB, nullptr, image);
	if (FAILED(hr)) {
		Log("[ParticleEditorApp] texture load failed: " + path);
		return {};
	}
	DirectX::ScratchImage mipImages;
	if (DirectX::IsCompressed(image.GetMetadata().format)) {
		mipImages = std::move(image);
	}
	else if (FAILED(DirectX::GenerateMipMaps(image.GetImages(), image.GetImageCount(), image.GetMetadata(),
		DirectX::TEX_FILTER_SRGB, 0, mipImages))) {
		mipImages = std::move(image);
	}
	const DirectX::TexMetadata& metadata = mipImages.GetMetadata();

	ComPtr<ID3D12Resource> texture;
	if (FAILED(DirectX::CreateTexture(device_.Get(), metadata, &texture))) {
		Log("[ParticleEditorApp] CreateTexture failed: " + path);
		return {};
	}

	std::vector<D3D12_SUBRESOURCE_DATA> subresources;
	DirectX::PrepareUpload(device_.Get(), mipImages.GetImages(), mipImages.GetImageCount(), metadata, subresources);
	const UINT64 uploadSize = GetRequiredIntermediateSize(texture.Get(), 0, static_cast<UINT>(subresources.size()));

	D3D12_HEAP_PROPERTIES uploadHeap{};
	uploadHeap.Type = D3D12_HEAP_TYPE_UPLOAD;
	const D3D12_RESOURCE_DESC uploadDesc = CD3DX12_RESOURCE_DESC::Buffer(uploadSize);
	ComPtr<ID3D12Resource> upload;
	if (FAILED(device_->CreateCommittedResource(&uploadHeap, D3D12_HEAP_FLAG_NONE, &uploadDesc,
		D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload)))) {
		return {};
	}

	// 描画中のコマンドリストを汚さないよう、専用のリストで転送して待つ
	ComPtr<ID3D12CommandAllocator> uploadAllocator;
	ComPtr<ID3D12GraphicsCommandList> uploadList;
	device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&uploadAllocator));
	device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, uploadAllocator.Get(), nullptr, IID_PPV_ARGS(&uploadList));
	UpdateSubresources(uploadList.Get(), texture.Get(), upload.Get(), 0, 0,
		static_cast<UINT>(subresources.size()), subresources.data());
	const D3D12_RESOURCE_BARRIER barrier = CD3DX12_RESOURCE_BARRIER::Transition(texture.Get(),
		D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	uploadList->ResourceBarrier(1, &barrier);
	uploadList->Close();
	ID3D12CommandList* lists[] = { uploadList.Get() };
	queue_->ExecuteCommandLists(1, lists);
	WaitForGpu();

	const dx12::SrvHandle srv = AllocateSrv();
	if (!srv.IsValid()) { return {}; }
	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
	srvDesc.Format = metadata.format;
	srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srvDesc.Texture2D.MipLevels = static_cast<UINT>(metadata.mipLevels);
	device_->CreateShaderResourceView(texture.Get(), &srvDesc, srv.cpu);

	entry.resource = texture;
	entry.gpu = srv.gpu;
	return entry.gpu;
}

std::vector<uint8_t> StandaloneGfx::CompileShader(const std::wstring& path, const wchar_t* profile)
{
	ComPtr<IDxcUtils> utils;
	ComPtr<IDxcCompiler3> compiler;
	ComPtr<IDxcIncludeHandler> includeHandler;
	if (FAILED(DxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(&utils))) ||
		FAILED(DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler)))) {
		Log("[ParticleEditorApp] dxcompiler.dll が見つかりません");
		return {};
	}
	utils->CreateDefaultIncludeHandler(&includeHandler);

	ComPtr<IDxcBlobEncoding> source;
	if (FAILED(utils->LoadFile(path.c_str(), nullptr, &source))) {
		Log("[ParticleEditorApp] shader not found: " + ToUtf8(path));
		return {};
	}
	const DxcBuffer buffer{ source->GetBufferPointer(), source->GetBufferSize(), DXC_CP_UTF8 };
	LPCWSTR args[] = { path.c_str(), L"-E", L"main", L"-T", profile, L"-Zi", L"-Qembed_debug" };
	ComPtr<IDxcResult> result;
	compiler->Compile(&buffer, args, static_cast<UINT32>(std::size(args)), includeHandler.Get(), IID_PPV_ARGS(&result));

	ComPtr<IDxcBlobUtf8> errors;
	result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
	if (errors && errors->GetStringLength() > 0) {
		Log(std::string("[ParticleEditorApp] ") + errors->GetStringPointer());
	}
	HRESULT status = S_OK;
	result->GetStatus(&status);
	if (FAILED(status)) { return {}; }

	ComPtr<IDxcBlob> object;
	result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr);
	const uint8_t* begin = static_cast<const uint8_t*>(object->GetBufferPointer());
	return std::vector<uint8_t>(begin, begin + object->GetBufferSize());
}

void StandaloneGfx::Log(const std::string& message)
{
	OutputDebugStringW((ToWide(message) + L"\n").c_str());
}

} // namespace jparticle::app
