#pragma once
#include "../Render/IParticleGfx.h"

#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <map>
#include <string>
#include <vector>

namespace jparticle::app {

// ===============================================
// StandaloneGfx
// 単体エディタアプリ用の最小 DX12 基盤。エンジンに依存しない。
// ・デバイス / コマンドキュー / コマンドリスト / フェンス
// ・shader-visible な SRV ヒープ（線形に払い出すだけ）
// ・テクスチャ読み込み（DirectXTex。エンジンの TextureManager と同じ読み方）
// ・HLSL コンパイル（DXC）
// IParticleGfx を実装するので、そのまま ParticleRendererDX12 に渡せる。
// ===============================================
class StandaloneGfx final : public dx12::IParticleGfx {
public:
	static constexpr UINT kSrvHeapSize = 4096;

	bool Initialize(bool enableDebugLayer);
	void Finalize();

	// ----- IParticleGfx -----
	ID3D12Device* GetDevice() override { return device_.Get(); }
	ID3D12GraphicsCommandList* GetCommandList() override { return commandList_.Get(); }
	dx12::SrvHandle AllocateSrv() override;
	D3D12_GPU_DESCRIPTOR_HANDLE LoadTexture(const std::string& path) override;
	std::vector<uint8_t> CompileShader(const std::wstring& path, const wchar_t* profile) override;
	void Log(const std::string& message) override;

	// ----- アプリ向け -----
	IDXGIFactory6* GetFactory() const { return factory_.Get(); }
	ID3D12CommandQueue* GetQueue() const { return queue_.Get(); }
	ID3D12DescriptorHeap* GetSrvHeap() const { return srvHeap_.Get(); }

	// コマンドリストを閉じて実行し、GPU の完了を待ってから開き直す
	void ExecuteAndWait();
	// GPU の完了を待つ（スワップチェーンのリサイズ前など）
	void WaitForGpu();

private:
	Microsoft::WRL::ComPtr<IDXGIFactory6> factory_;
	Microsoft::WRL::ComPtr<ID3D12Device> device_;
	Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue_;
	Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator_;
	Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> commandList_;
	Microsoft::WRL::ComPtr<ID3D12Fence> fence_;
	UINT64 fenceValue_ = 0;
	HANDLE fenceEvent_ = nullptr;

	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> srvHeap_;
	UINT srvDescriptorSize_ = 0;
	UINT srvNext_ = 0;

	// 読み込み済みテクスチャ（失敗したパスも記録して何度も読みに行かない）
	struct Texture {
		Microsoft::WRL::ComPtr<ID3D12Resource> resource;
		D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
	};
	std::map<std::string, Texture> textures_;
};

} // namespace jparticle::app
