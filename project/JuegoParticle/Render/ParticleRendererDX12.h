#pragma once
#include "IParticleGfx.h"
#include "RenderMath.h"
#include "../Core/EmitterAsset.h"

#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace jparticle {
class ParticleWorld;
class EmitterInstance;
struct GpuStep;
}

namespace jparticle::dx12 {

// CameraParams はグラフィックスAPIに依存しないので RenderMath.h に置いている
using jparticle::CameraParams;

struct RendererDesc {
	DXGI_FORMAT renderTargetFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
	DXGI_FORMAT depthStencilFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
	std::wstring vertexShaderPath = L"JuegoParticle/Render/Shaders/JParticle.VS.hlsl";
	std::wstring pixelShaderPath = L"JuegoParticle/Render/Shaders/JParticle.PS.hlsl";
	// GPU シミュレーション用（エミッタの「計算する場所」が GPU のとき）
	std::wstring gpuVertexShaderPath = L"JuegoParticle/Render/Shaders/JParticleGPU.VS.hlsl";
	std::wstring simulationShaderPath = L"JuegoParticle/Render/Shaders/JParticleSim.CS.hlsl";
	// 帯でつなぐ（トレイル）用。ピクセルシェーダーは pixelShaderPath と同じものを使う
	std::wstring ribbonVertexShaderPath = L"JuegoParticle/Render/Shaders/JParticleRibbon.VS.hlsl";
	// 帯1本あたりの最大の点の数（超えた古い側は描かない）
	uint32_t maxRibbonPoints = 4096;
	bool enableGpuSimulation = true;
	// テクスチャ未指定のエミッタに使うテクスチャ
	std::string defaultTexturePath = "Resources/ParticleTexture/smoke.png";
	// 1バッチ（テクスチャ×ブレンド×形状）あたりの最大粒子数
	uint32_t maxInstancesPerBatch = 10000;
	// 旧実装互換：寿命に応じて α に (1 - age) を掛ける
	bool applyLifetimeFade = true;
};

// GPU の粒を読み戻したときの1粒分（テスト・デバッグ用）
struct GpuParticleSnapshot {
	Vec3 position{};
	Vec3 velocity{};
	Vec3 scale{};
	Vec4 color{};
	float life = 0.0f;
	float maxLife = 0.0f;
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
//
// GPU シミュレーション（エミッタの simTarget == GPU）：
//   Prepare で EmitterInstance が記録した GpuStep を定数に詰め、
//   Draw でコンピュートシェーダーの計算 → ExecuteIndirect の描画を積む。
//   粒は GPU のバッファにだけあり、CPU へは数（数フレーム遅れ）しか返らない。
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

	// GPU で計算できる状態か（コンピュートシェーダーの準備に失敗したら false。GPU 指定のエミッタは描かれない）
	bool IsGpuSimulationAvailable() const { return gpuValid_; }
	// GPU で計算している粒の数（GPU から読み戻すので数フレーム遅れる。表示用）
	uint32_t GetGpuParticleCount() const { return gpuParticleCount_; }
	// 今 GPU の資源を持っているエミッタの数
	size_t GetGpuEmitterCount() const { return gpuStates_.size(); }

	// テスト・デバッグ用：次の Draw で、そのエミッタの粒を CPU へ読み戻すコマンドを積む。
	// ホストがコマンドを実行し終えてから GetGpuReadback で受け取る
	void RequestGpuReadback(uint64_t instanceId) { gpuReadbackRequest_ = instanceId; }
	bool GetGpuReadback(std::vector<GpuParticleSnapshot>& out);

private:
	struct VertexData {
		float position[4];
		float texcoord[2];
		float normal[3];
	};

	// 帯（トレイル）の頂点。位置はワールド
	struct RibbonVertex {
		float position[4];
		float texcoord[2];
		float color[4];
	};

	// 帯1本分の描画
	struct RibbonDraw {
		D3D12_VERTEX_BUFFER_VIEW view{};
		uint32_t startVertex = 0; // 1つの頂点バッファに複数の帯（区切り）を並べるので、その先頭
		uint32_t vertexCount = 0;
		BlendMode blendMode = BlendMode::Normal;
		D3D12_GPU_DESCRIPTOR_HANDLE texture{};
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
		int arcKey = 0; // 弧のときの形（ArcMeshKey）。弧以外は 0
		bool operator<(const BatchKey& o) const;
	};

	struct Batch {
		const MeshBuffer* mesh = nullptr;
		D3D12_GPU_DESCRIPTOR_HANDLE texture{};
		Microsoft::WRL::ComPtr<ID3D12Resource> instanceBuffer;
		ParticleForGPU* mapped = nullptr;
		SrvHandle instanceSrv;
		uint32_t count = 0;
	};

	using PipelineArray = std::array<Microsoft::WRL::ComPtr<ID3D12PipelineState>, static_cast<size_t>(BlendMode::Count)>;

	bool CreateRootSignature();
	bool CreatePipelines();
	bool CreateRootSignatureFromDesc(const D3D12_ROOT_SIGNATURE_DESC& desc, Microsoft::WRL::ComPtr<ID3D12RootSignature>& out);
	bool BuildPipelines(ID3D12RootSignature* rootSignature, const std::vector<uint8_t>& vs, const std::vector<uint8_t>& ps, PipelineArray& out);
	bool BuildPipelines(ID3D12RootSignature* rootSignature, const std::vector<uint8_t>& vs, const std::vector<uint8_t>& ps,
		const D3D12_INPUT_LAYOUT_DESC& inputLayout, PipelineArray& out);
	ID3D12PipelineState* SelectPipeline(const PipelineArray& pipelines, BlendMode mode) const;
	void CreateMeshes();
	MeshBuffer UploadMesh(const std::vector<VertexData>& vertices);
	// 形の頂点（弧は角度・太さごとに作って使い回す）
	const MeshBuffer* GetMesh(const EmitterSettingsModule& settings);
	bool CreateRibbonPipelines();
	void PrepareRibbon(const EmitterInstance& emitter, const CameraParams& camera);
	void DrawRibbons(ID3D12GraphicsCommandList* cmd);
	void CreateMaterial();
	Batch* GetOrCreateBatch(const EmitterSettingsModule& settings);
	std::string ResolveTexturePath(const EmitterSettingsModule& settings) const;
	D3D12_GPU_DESCRIPTOR_HANDLE GetTexture(const std::string& path);
	Microsoft::WRL::ComPtr<ID3D12Resource> CreateUploadBuffer(size_t sizeInBytes);
	const MeshBuffer* FindMesh(MeshShape shape) const;

	// ----- GPU シミュレーション（ParticleRendererDX12Gpu.cpp） -----
	// 同時に GPU が使っているかもしれないフレーム数（この数だけ前のフレームの資源は再利用してよい）
	static constexpr uint32_t kFramesInFlight = 3;

	// GPU が書き換えるバッファ。状態はコマンドリストを実行し終えると COMMON に戻る（バッファの決まり）
	struct GpuBuffer {
		Microsoft::WRL::ComPtr<ID3D12Resource> resource;
		D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
	};

	// エミッタ1つ分の GPU 資源
	struct GpuEmitterState {
		uint32_t capacity = 0;
		GpuBuffer particles; // 粒
		GpuBuffer freeList;  // 空いている粒の番号
		GpuBuffer counters;  // 空きの数・描く数
		GpuBuffer drawList;  // 生きている粒の番号
		GpuBuffer args;      // ExecuteIndirect の引数
		uint64_t lastSerial = 0;   // 処理済みの GpuStep
		uint64_t lastUsedFrame = 0;
		bool needsInit = true;
		bool hasArgs = false;      // 描画の引数を一度でも書いたか
		uint32_t aliveCount = 0;   // 読み戻した生きている粒の数
	};

	// 定数の置き場（フレームごと。使い終わるまで kFramesInFlight フレーム待ってから使い回す）
	struct UploadChunk {
		Microsoft::WRL::ComPtr<ID3D12Resource> resource;
		uint8_t* mapped = nullptr;
		size_t size = 0;
		size_t used = 0;
	};
	struct UploadAllocation {
		void* cpu = nullptr;
		D3D12_GPU_VIRTUAL_ADDRESS gpu = 0;
	};
	struct GpuFrame {
		std::vector<UploadChunk> chunks;
		// 生きている粒の数の読み戻し先（エミッタ1つにつき8バイト）
		Microsoft::WRL::ComPtr<ID3D12Resource> readback;
		size_t readbackSlots = 0;
		std::vector<uint64_t> readbackIds;
	};

	struct GpuDispatch {
		uint32_t mode = 0;
		uint32_t threads = 0;
		D3D12_GPU_VIRTUAL_ADDRESS constants = 0;
	};
	// 今フレームにするエミッタ1つ分の仕事
	struct GpuWork {
		uint64_t instanceId = 0;
		GpuEmitterState* state = nullptr;
		std::vector<GpuDispatch> dispatches;
		bool visible = true;
		D3D12_GPU_VIRTUAL_ADDRESS drawConstants = 0;
		BlendMode blendMode = BlendMode::Normal;
		const MeshBuffer* mesh = nullptr;
		D3D12_GPU_DESCRIPTOR_HANDLE texture{};
	};

	bool CreateGpuPipelines();
	void BeginGpuFrame();
	void PrepareGpuEmitter(const EmitterInstance& emitter, const CameraParams& camera, const Mat4& billboard);
	void EndGpuFrame();
	void DrawGpu(ID3D12GraphicsCommandList* cmd);
	GpuEmitterState* AcquireGpuState(uint64_t instanceId, uint32_t capacity);
	bool CreateGpuState(GpuEmitterState& state, uint32_t capacity);
	Microsoft::WRL::ComPtr<ID3D12Resource> CreateDefaultBuffer(size_t sizeInBytes);
	Microsoft::WRL::ComPtr<ID3D12Resource> CreateReadbackBuffer(size_t sizeInBytes);
	UploadAllocation AllocateUpload(size_t sizeInBytes);
	void Transition(ID3D12GraphicsCommandList* cmd, GpuBuffer& buffer, D3D12_RESOURCE_STATES state);

	IParticleGfx& gfx_;
	RendererDesc desc_;
	bool valid_ = false;

	Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
	// BlendMode ごとの PSO（index = BlendMode の値）
	std::array<Microsoft::WRL::ComPtr<ID3D12PipelineState>, static_cast<size_t>(BlendMode::Count)> pipelines_;

	std::unordered_map<MeshShape, MeshBuffer> meshes_;
	std::map<int, MeshBuffer> arcMeshes_; // キーは ArcMeshKey（角度と太さを丸めたもの）
	Microsoft::WRL::ComPtr<ID3D12Resource> materialBuffer_;
	std::map<BatchKey, Batch> batches_;
	std::unordered_map<std::string, D3D12_GPU_DESCRIPTOR_HANDLE> textures_;

	uint32_t preparedInstanceCount_ = 0;

	// 帯でつなぐ（トレイル）
	bool ribbonValid_ = false;
	Microsoft::WRL::ComPtr<ID3D12RootSignature> ribbonRootSignature_;
	PipelineArray ribbonPipelines_;
	std::vector<RibbonDraw> ribbonDraws_;
	D3D12_GPU_VIRTUAL_ADDRESS ribbonConstants_ = 0;

	// GPU シミュレーション
	bool gpuValid_ = false;
	Microsoft::WRL::ComPtr<ID3D12RootSignature> computeRootSignature_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> computePipeline_;
	Microsoft::WRL::ComPtr<ID3D12RootSignature> gpuDrawRootSignature_;
	PipelineArray gpuDrawPipelines_;
	Microsoft::WRL::ComPtr<ID3D12CommandSignature> drawCommandSignature_;
	std::unordered_map<uint64_t, std::unique_ptr<GpuEmitterState>> gpuStates_;
	// 使い終わった資源（同じ容量の新しいエミッタに使い回す）
	std::vector<std::pair<uint64_t, std::unique_ptr<GpuEmitterState>>> retiredGpuStates_;
	std::array<GpuFrame, kFramesInFlight> gpuFrames_;
	uint64_t frameCounter_ = 0;
	std::vector<GpuWork> gpuWorks_;
	uint32_t gpuParticleCount_ = 0;
	bool gpuUnavailableLogged_ = false;
	// デバッグ用の読み戻し
	uint64_t gpuReadbackRequest_ = 0;
	Microsoft::WRL::ComPtr<ID3D12Resource> debugReadback_;
	uint32_t debugReadbackCapacity_ = 0;
	bool debugReadbackReady_ = false;
};

} // namespace jparticle::dx12
