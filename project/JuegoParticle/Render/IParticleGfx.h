#pragma once

#include <d3d12.h>

#include <cstdint>
#include <string>
#include <vector>

namespace jparticle::dx12 {

// shader-visible な CBV/SRV/UAV ヒープ上の1枠
struct SrvHandle {
	D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
	D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
	bool IsValid() const { return gpu.ptr != 0; }
};

// ===============================================
// IParticleGfx
// ParticleRendererDX12 がホスト（ゲームエンジン / エディタ）から借りるものの窓口。
// JuegoParticle を別のエンジンへ持ち込むときは、このインターフェースだけを実装する。
//
// 前提：
//  ・Draw を呼ぶ時点で、AllocateSrv / LoadTexture が返すハンドルの属する
//    ディスクリプタヒープが SetDescriptorHeaps 済みであること
//  ・レンダーターゲット / 深度バッファ / ビューポートはホストが設定済みであること
// ===============================================
class IParticleGfx {
public:
	virtual ~IParticleGfx() = default;

	virtual ID3D12Device* GetDevice() = 0;

	// 今フレームの描画コマンドを積むコマンドリスト
	virtual ID3D12GraphicsCommandList* GetCommandList() = 0;

	// shader-visible ヒープから SRV を1枠確保する（StructuredBuffer 用）
	virtual SrvHandle AllocateSrv() = 0;

	// テクスチャを読み込み（済みならキャッシュから）、SRV の GPU ハンドルを返す。
	// 失敗時は ptr == 0 を返す
	virtual D3D12_GPU_DESCRIPTOR_HANDLE LoadTexture(const std::string& path) = 0;

	// HLSL ファイルをコンパイルしてバイトコードを返す。失敗時は空
	virtual std::vector<uint8_t> CompileShader(const std::wstring& path, const wchar_t* profile) = 0;

	// ログ出力（任意）
	virtual void Log(const std::string& /*message*/) {}
};

} // namespace jparticle::dx12
