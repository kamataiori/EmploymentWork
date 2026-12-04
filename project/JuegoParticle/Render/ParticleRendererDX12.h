#pragma once
#include "IParticleGfx.h"
#include "RenderMath.h"
#include "../Core/EmitterAsset.h"

#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>

namespace jparticle {
class ParticleWorld;
}

namespace jparticle::dx12 {

// CameraParams はグラフィックスAPIに依存しないので RenderMath.h に置いている
using jparticle::CameraParams;

struct RendererDesc {
	DXGI_FORMAT renderTargetFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
	DXGI_FORMAT depthStencilFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
	std::wstring vertexShaderPath = L"JuegoParticle/Render/Shaders/JParticle.VS.hlsl";
	std::wstring pixelShaderPath = L"JuegoParticle/Render/Shaders/JParticle.PS.hlsl";
	// テクスチャ未指定のエミッタに使うテクスチャ
	std::string defaultTexturePath = "Resources/ParticleTexture/smoke.png";
	// 1バッチ（テクスチャ×ブレンド×形状）あたりの最大粒子数
	uint32_t maxInstancesPerBatch = 10000;
	// 旧実装互換：寿命に応じて α に (1 - age) を掛ける
	bool applyLifetimeFade = true;
};

// ===============================================
// ParticleRendererDX12
// ParticleWorld の粒子を DX12 のインスタンシングで描画する。
// 旧 ParticleManager の描画部分を切り出したもの。
//
// 使い方（毎フレーム）：
//   renderer.Prepare(world, camera); // CPU：インスタンスバッファへ書き込み（Update 中でも可）
//   renderer.Draw();                 // GPU コマンドを積む（RT/深度/ヒープ設定済みの状態で）
//
// ※インスタンスバッファは1組なので、1フレームに1つのカメラ用。
//   複数ビューに描くならビューごとに Renderer を作る。
// ===============================================
class ParticleRendererDX12 {
public:
	explicit ParticleRendererDX12(IParticleGfx& gfx, const RendererDesc& desc = {});
	~ParticleRendererDX12();

	ParticleRendererDX12(const ParticleRendererDX12&) = delete;
	ParticleRendererDX12& operator=(const ParticleRendererDX12&) = delete;

	// 初期化に成功したか（シェーダーのコンパイル失敗などで false）
	bool IsValid() const { return valid_; }

	void Prepare(const ParticleWorld& world, const CameraParams& camera);
	void Draw();

	// 直近の Prepare で書き込んだ粒子数（デバッグ表示用）
	uint32_t GetPreparedInstanceCount() const { return preparedInstanceCount_; }

private:
	struct VertexData {
		float position[4];
		float texcoord[2];
		float normal[3];
	};

	struct ParticleForGPU {
		Mat4  wvp;
		Mat4  world;
		Vec4  color;
		float flipY;
		float padding[3];
	};

	struct Material {
		Vec4    color;
		int32_t enableLighting;
		float   padding[3];
		Mat4    uvTransform;
	};

	struct MeshBuffer {
		Microsoft::WRL::ComPtr<ID3D12Resource> resource;
		D3D12_VERTEX_BUFFER_VIEW view{};
		uint32_t vertexCount = 0;
	};

	// テクスチャ × ブレンド × 形状 ごとに1回の DrawInstanced
	struct BatchKey {
		std::string texturePath;
		BlendMode blendMode = BlendMode::Normal;
		MeshShape shape = MeshShape::Plane;
		bool operator<(const BatchKey& o) const;
	};

	struct Batch {
		D3D12_GPU_DESCRIPTOR_HANDLE texture{};
		Microsoft::WRL::ComPtr<ID3D12Resource> instanceBuffer;
		ParticleForGPU* mapped = nullptr;
		SrvHandle instanceSrv;
		uint32_t count = 0;
	};

	bool CreateRootSignature();
	bool CreatePipelines();
	void CreateMeshes();
	void CreateMaterial();
	Batch* GetOrCreateBatch(const EmitterSettingsModule& settings);
	D3D12_GPU_DESCRIPTOR_HANDLE GetTexture(const std::string& path);
	Microsoft::WRL::ComPtr<ID3D12Resource> CreateUploadBuffer(size_t sizeInBytes);
	const MeshBuffer* FindMesh(MeshShape shape) const;

	IParticleGfx& gfx_;
	RendererDesc desc_;
	bool valid_ = false;

	Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
	// BlendMode ごとの PSO（index = BlendMode の値）
	std::array<Microsoft::WRL::ComPtr<ID3D12PipelineState>, static_cast<size_t>(BlendMode::Count)> pipelines_;

	std::unordered_map<MeshShape, MeshBuffer> meshes_;
	Microsoft::WRL::ComPtr<ID3D12Resource> materialBuffer_;
	std::map<BatchKey, Batch> batches_;
	std::unordered_map<std::string, D3D12_GPU_DESCRIPTOR_HANDLE> textures_;

	uint32_t preparedInstanceCount_ = 0;
};

} // namespace jparticle::dx12
