#include "ParticleRendererDX12.h"
#include "../Core/ParticleWorld.h"

#include <algorithm>
#include <cstring>
#include <numbers>
#include <tuple>
#include <vector>

// D3D12SerializeRootSignature 用（利用側で追加設定しなくて済むように）
#pragma comment(lib, "d3d12.lib")

namespace jparticle::dx12 {

using Microsoft::WRL::ComPtr;

namespace {

// ルートパラメータの番号
enum RootParam : UINT {
	kRootMaterial = 0,   // b0 (PS)
	kRootInstances = 1,  // t0 (VS) StructuredBuffer
	kRootTexture = 2,    // t0 (PS) Texture2D
	kRootParamCount,
};

// 形状ごとの分割数・寸法（旧 ParticleManager と同じ値）
constexpr uint32_t kRingDivide = 32;
constexpr float kRingOuterRadius = 1.0f;
constexpr float kRingInnerRadius = 0.2f;
constexpr uint32_t kCylinderDivide = 32;
constexpr float kCylinderHeight = 1.0f;
constexpr float kCylinderRadius = 0.5f;

// ビルボードの裏表を合わせるための Y 軸 180 度回転
constexpr float kBackToFrontAngle = std::numbers::pi_v<float>;

// GPU 構造体のサイズはシェーダー側と一致している必要がある
constexpr size_t kParticleForGPUSize = 160;

D3D12_BLEND_DESC MakeBlendDesc(BlendMode mode)
{
	D3D12_BLEND_DESC desc{};
	D3D12_RENDER_TARGET_BLEND_DESC& rt = desc.RenderTarget[0];
	rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	rt.BlendEnable = TRUE;
	rt.BlendOp = D3D12_BLEND_OP_ADD;

	switch (mode) {
	case BlendMode::Normal:
		rt.SrcBlend = D3D12_BLEND_SRC_ALPHA;
		rt.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
		break;
	case BlendMode::Add:
		rt.SrcBlend = D3D12_BLEND_SRC_ALPHA;
		rt.DestBlend = D3D12_BLEND_ONE;
		break;
	case BlendMode::Subtract:
		rt.SrcBlend = D3D12_BLEND_SRC_ALPHA;
		rt.DestBlend = D3D12_BLEND_ONE;
		rt.BlendOp = D3D12_BLEND_OP_REV_SUBTRACT;
		break;
	case BlendMode::Multiply:
		rt.SrcBlend = D3D12_BLEND_ZERO;
		rt.DestBlend = D3D12_BLEND_SRC_COLOR;
		break;
	case BlendMode::Screen:
		rt.SrcBlend = D3D12_BLEND_INV_DEST_COLOR;
		rt.DestBlend = D3D12_BLEND_ONE;
		break;
	default:
		rt.BlendEnable = FALSE;
		rt.SrcBlend = D3D12_BLEND_ONE;
		rt.DestBlend = D3D12_BLEND_ZERO;
		break;
	}

	// α は書き換えない（旧実装と同じ）
	rt.SrcBlendAlpha = D3D12_BLEND_ZERO;
	rt.DestBlendAlpha = D3D12_BLEND_ONE;
	rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
	return desc;
}

} // namespace

bool ParticleRendererDX12::BatchKey::operator<(const BatchKey& o) const
{
	return std::tie(shape, blendMode, texturePath) < std::tie(o.shape, o.blendMode, o.texturePath);
}

ParticleRendererDX12::ParticleRendererDX12(IParticleGfx& gfx, const RendererDesc& desc)
	: gfx_(gfx)
	, desc_(desc)
{
	static_assert(sizeof(ParticleForGPU) == kParticleForGPUSize, "ParticleForGPU layout mismatch with shader");

	if (!CreateRootSignature() || !CreatePipelines()) {
		gfx_.Log("[jparticle] ParticleRendererDX12 : initialization failed");
		return;
	}
	CreateMeshes();
	CreateMaterial();
	valid_ = true;

	// GPU シミュレーションは無くても CPU の粒は描けるので、失敗しても valid_ はそのまま
	if (desc_.enableGpuSimulation) {
		gpuValid_ = CreateGpuPipelines();
		if (!gpuValid_) {
			gfx_.Log("[jparticle] GPU simulation is unavailable (GPU emitters will not be drawn)");
		}
	}
}

ParticleRendererDX12::~ParticleRendererDX12() = default;

// ===============================================
// 初期化
// ===============================================
bool ParticleRendererDX12::CreateRootSignature()
{
	D3D12_DESCRIPTOR_RANGE srvRange{};
	srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	srvRange.NumDescriptors = 1;
	srvRange.BaseShaderRegister = 0;
	srvRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

	D3D12_ROOT_PARAMETER params[kRootParamCount]{};
	params[kRootMaterial].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	params[kRootMaterial].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	params[kRootMaterial].Descriptor.ShaderRegister = 0;

	params[kRootInstances].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	params[kRootInstances].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
	params[kRootInstances].DescriptorTable.pDescriptorRanges = &srvRange;
	params[kRootInstances].DescriptorTable.NumDescriptorRanges = 1;

	params[kRootTexture].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	params[kRootTexture].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	params[kRootTexture].DescriptorTable.pDescriptorRanges = &srvRange;
	params[kRootTexture].DescriptorTable.NumDescriptorRanges = 1;

	// 旧実装は `if (ringSamplerAdd = true)`（代入）のため V は常に CLAMP になっていた。見た目を保つため CLAMP
	D3D12_STATIC_SAMPLER_DESC sampler{};
	sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
	sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
	sampler.MaxLOD = D3D12_FLOAT32_MAX;
	sampler.ShaderRegister = 0;
	sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	D3D12_ROOT_SIGNATURE_DESC desc{};
	desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
	desc.pParameters = params;
	desc.NumParameters = kRootParamCount;
	desc.pStaticSamplers = &sampler;
	desc.NumStaticSamplers = 1;
	return CreateRootSignatureFromDesc(desc, rootSignature_);
}

bool ParticleRendererDX12::CreateRootSignatureFromDesc(const D3D12_ROOT_SIGNATURE_DESC& desc, ComPtr<ID3D12RootSignature>& out)
{
	ComPtr<ID3DBlob> blob;
	ComPtr<ID3DBlob> error;
	if (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error))) {
		gfx_.Log(std::string("[jparticle] root signature serialize failed: ")
			+ (error ? static_cast<const char*>(error->GetBufferPointer()) : ""));
		return false;
	}
	if (FAILED(gfx_.GetDevice()->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
		IID_PPV_ARGS(&out)))) {
		gfx_.Log("[jparticle] CreateRootSignature failed");
		return false;
	}
	return true;
}

bool ParticleRendererDX12::CreatePipelines()
{
	const std::vector<uint8_t> vs = gfx_.CompileShader(desc_.vertexShaderPath, L"vs_6_0");
	const std::vector<uint8_t> ps = gfx_.CompileShader(desc_.pixelShaderPath, L"ps_6_0");
	if (vs.empty() || ps.empty()) {
		gfx_.Log("[jparticle] particle shader compile failed");
		return false;
	}
	return BuildPipelines(rootSignature_.Get(), vs, ps, pipelines_);
}

bool ParticleRendererDX12::BuildPipelines(ID3D12RootSignature* rootSignature, const std::vector<uint8_t>& vs,
	const std::vector<uint8_t>& ps, PipelineArray& out)
{
	const D3D12_INPUT_ELEMENT_DESC inputElements[] = {
		{ "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT,    0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
	};

	D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
	desc.pRootSignature = rootSignature;
	desc.InputLayout = { inputElements, static_cast<UINT>(std::size(inputElements)) };
	desc.VS = { vs.data(), vs.size() };
	desc.PS = { ps.data(), ps.size() };
	desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
	desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE; // 両面描画
	desc.RasterizerState.DepthClipEnable = TRUE;
	// 深度テストはするが書き込まない（半透明のため）
	desc.DepthStencilState.DepthEnable = TRUE;
	desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
	desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
	desc.NumRenderTargets = 1;
	desc.RTVFormats[0] = desc_.renderTargetFormat;
	desc.DSVFormat = desc_.depthStencilFormat;
	desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	desc.SampleDesc.Count = 1;
	desc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;

	for (size_t i = 0; i < out.size(); ++i) {
		desc.BlendState = MakeBlendDesc(static_cast<BlendMode>(i));
		if (FAILED(gfx_.GetDevice()->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&out[i])))) {
			gfx_.Log("[jparticle] CreateGraphicsPipelineState failed (blend " + std::to_string(i) + ")");
			return false;
		}
	}
	return true;
}

void ParticleRendererDX12::CreateMeshes()
{
	auto upload = [this](MeshShape shape, const std::vector<VertexData>& vertices) {
		MeshBuffer mesh;
		const size_t bytes = sizeof(VertexData) * vertices.size();
		mesh.resource = CreateUploadBuffer(bytes);
		if (!mesh.resource) { return; }
		void* mapped = nullptr;
		mesh.resource->Map(0, nullptr, &mapped);
		std::memcpy(mapped, vertices.data(), bytes);
		mesh.resource->Unmap(0, nullptr);
		mesh.view.BufferLocation = mesh.resource->GetGPUVirtualAddress();
		mesh.view.SizeInBytes = static_cast<UINT>(bytes);
		mesh.view.StrideInBytes = sizeof(VertexData);
		mesh.vertexCount = static_cast<uint32_t>(vertices.size());
		meshes_[shape] = std::move(mesh);
	};

	// ----- Plane（±1 の四角形） -----
	{
		const VertexData v[] = {
			{ {  1.0f,  1.0f, 0.0f, 1.0f }, { 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } },
			{ { -1.0f,  1.0f, 0.0f, 1.0f }, { 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } },
			{ {  1.0f, -1.0f, 0.0f, 1.0f }, { 0.0f, 1.0f }, { 0.0f, 0.0f, 1.0f } },
			{ {  1.0f, -1.0f, 0.0f, 1.0f }, { 0.0f, 1.0f }, { 0.0f, 0.0f, 1.0f } },
			{ { -1.0f,  1.0f, 0.0f, 1.0f }, { 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } },
			{ { -1.0f, -1.0f, 0.0f, 1.0f }, { 1.0f, 1.0f }, { 0.0f, 0.0f, 1.0f } },
		};
		upload(MeshShape::Plane, std::vector<VertexData>(std::begin(v), std::end(v)));
	}

	// ----- Ring -----
	{
		const float step = 2.0f * std::numbers::pi_v<float> / static_cast<float>(kRingDivide);
		std::vector<VertexData> v;
		v.reserve(kRingDivide * 6);
		for (uint32_t i = 0; i < kRingDivide; ++i) {
			const float s0 = std::sin(i * step), c0 = std::cos(i * step);
			const float s1 = std::sin((i + 1) * step), c1 = std::cos((i + 1) * step);
			const float u0 = static_cast<float>(i) / kRingDivide;
			const float u1 = static_cast<float>(i + 1) / kRingDivide;
			const float o = kRingOuterRadius, in = kRingInnerRadius;
			v.push_back({ { -s0 * o,  c0 * o,  0.0f, 1.0f }, { u0, 0.0f }, { 0.0f, 0.0f, 1.0f } });
			v.push_back({ { -s1 * o,  c1 * o,  0.0f, 1.0f }, { u1, 0.0f }, { 0.0f, 0.0f, 1.0f } });
			v.push_back({ { -s0 * in, c0 * in, 0.0f, 1.0f }, { u0, 1.0f }, { 0.0f, 0.0f, 1.0f } });
			v.push_back({ { -s0 * in, c0 * in, 0.0f, 1.0f }, { u0, 1.0f }, { 0.0f, 0.0f, 1.0f } });
			v.push_back({ { -s1 * o,  c1 * o,  0.0f, 1.0f }, { u1, 0.0f }, { 0.0f, 0.0f, 1.0f } });
			v.push_back({ { -s1 * in, c1 * in, 0.0f, 1.0f }, { u1, 1.0f }, { 0.0f, 0.0f, 1.0f } });
		}
		upload(MeshShape::Ring, v);
	}

	// ----- Cylinder（側面 + 上下の蓋） -----
	{
		const float step = 2.0f * std::numbers::pi_v<float> / static_cast<float>(kCylinderDivide);
		const float h = kCylinderHeight * 0.5f;
		const float r = kCylinderRadius;
		std::vector<VertexData> v;
		v.reserve(kCylinderDivide * 12);
		for (uint32_t i = 0; i < kCylinderDivide; ++i) {
			const float s0 = std::sin(i * step), c0 = std::cos(i * step);
			const float s1 = std::sin((i + 1) * step), c1 = std::cos((i + 1) * step);
			const float b0[3] = { r * c0, -h, r * s0 };
			const float b1[3] = { r * c1, -h, r * s1 };
			const float t0[3] = { r * c0,  h, r * s0 };
			const float t1[3] = { r * c1,  h, r * s1 };
			// 側面
			v.push_back({ { b0[0], b0[1], b0[2], 1.0f }, { 0.0f, 1.0f }, { c0, 0.0f, s0 } });
			v.push_back({ { b1[0], b1[1], b1[2], 1.0f }, { 1.0f, 1.0f }, { c1, 0.0f, s1 } });
			v.push_back({ { t0[0], t0[1], t0[2], 1.0f }, { 0.0f, 0.0f }, { c0, 0.0f, s0 } });
			v.push_back({ { t0[0], t0[1], t0[2], 1.0f }, { 0.0f, 0.0f }, { c0, 0.0f, s0 } });
			v.push_back({ { b1[0], b1[1], b1[2], 1.0f }, { 1.0f, 1.0f }, { c1, 0.0f, s1 } });
			v.push_back({ { t1[0], t1[1], t1[2], 1.0f }, { 1.0f, 0.0f }, { c1, 0.0f, s1 } });
			// 上面
			v.push_back({ { 0.0f, h, 0.0f, 1.0f }, { 0.5f, 0.5f }, { 0.0f, 1.0f, 0.0f } });
			v.push_back({ { t0[0], t0[1], t0[2], 1.0f }, { 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f } });
			v.push_back({ { t1[0], t1[1], t1[2], 1.0f }, { 1.0f, 0.0f }, { 0.0f, 1.0f, 0.0f } });
			// 下面
			v.push_back({ { 0.0f, -h, 0.0f, 1.0f }, { 0.5f, 0.5f }, { 0.0f, -1.0f, 0.0f } });
			v.push_back({ { b1[0], b1[1], b1[2], 1.0f }, { 0.0f, 0.0f }, { 0.0f, -1.0f, 0.0f } });
			v.push_back({ { b0[0], b0[1], b0[2], 1.0f }, { 1.0f, 0.0f }, { 0.0f, -1.0f, 0.0f } });
		}
		upload(MeshShape::Cylinder, v);
	}
}

void ParticleRendererDX12::CreateMaterial()
{
	// 定数バッファは 256 バイト境界
	constexpr size_t kConstantBufferAlignment = 256;
	materialBuffer_ = CreateUploadBuffer(kConstantBufferAlignment);
	if (!materialBuffer_) { return; }

	Material* material = nullptr;
	materialBuffer_->Map(0, nullptr, reinterpret_cast<void**>(&material));
	material->color = { 1.0f, 1.0f, 1.0f, 1.0f };
	material->enableLighting = 0;
	material->uvTransform = MakeIdentity();
	materialBuffer_->Unmap(0, nullptr);
}

ComPtr<ID3D12Resource> ParticleRendererDX12::CreateUploadBuffer(size_t sizeInBytes)
{
	D3D12_HEAP_PROPERTIES heap{};
	heap.Type = D3D12_HEAP_TYPE_UPLOAD;

	D3D12_RESOURCE_DESC desc{};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	desc.Width = sizeInBytes;
	desc.Height = 1;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.SampleDesc.Count = 1;
	desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

	ComPtr<ID3D12Resource> resource;
	if (FAILED(gfx_.GetDevice()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
		D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&resource)))) {
		gfx_.Log("[jparticle] CreateCommittedResource failed");
		return nullptr;
	}
	return resource;
}

// ===============================================
// バッチ
// ===============================================
D3D12_GPU_DESCRIPTOR_HANDLE ParticleRendererDX12::GetTexture(const std::string& path)
{
	auto it = textures_.find(path);
	if (it != textures_.end()) { return it->second; }
	const D3D12_GPU_DESCRIPTOR_HANDLE handle = gfx_.LoadTexture(path);
	if (handle.ptr == 0) {
		gfx_.Log("[jparticle] failed to load texture: " + path);
	}
	textures_.emplace(path, handle);
	return handle;
}

ParticleRendererDX12::Batch* ParticleRendererDX12::GetOrCreateBatch(const EmitterSettingsModule& settings)
{
	BatchKey key;
	key.texturePath = settings.textureFilePath.empty() ? desc_.defaultTexturePath : settings.textureFilePath;
	key.blendMode = settings.blendMode;
	key.shape = settings.vertexType;

	auto it = batches_.find(key);
	if (it != batches_.end()) { return &it->second; }

	Batch batch;
	batch.texture = GetTexture(key.texturePath);
	if (batch.texture.ptr == 0) { return nullptr; }

	batch.instanceBuffer = CreateUploadBuffer(sizeof(ParticleForGPU) * desc_.maxInstancesPerBatch);
	if (!batch.instanceBuffer) { return nullptr; }
	// アップロードヒープは永続 Map のままでよい
	batch.instanceBuffer->Map(0, nullptr, reinterpret_cast<void**>(&batch.mapped));

	batch.instanceSrv = gfx_.AllocateSrv();
	if (!batch.instanceSrv.IsValid()) {
		gfx_.Log("[jparticle] AllocateSrv failed");
		return nullptr;
	}
	D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
	srv.Format = DXGI_FORMAT_UNKNOWN;
	srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
	srv.Buffer.FirstElement = 0;
	srv.Buffer.NumElements = desc_.maxInstancesPerBatch;
	srv.Buffer.StructureByteStride = sizeof(ParticleForGPU);
	srv.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_NONE;
	gfx_.GetDevice()->CreateShaderResourceView(batch.instanceBuffer.Get(), &srv, batch.instanceSrv.cpu);

	return &batches_.emplace(std::move(key), std::move(batch)).first->second;
}

const ParticleRendererDX12::MeshBuffer* ParticleRendererDX12::FindMesh(MeshShape shape) const
{
	auto it = meshes_.find(shape);
	return it != meshes_.end() ? &it->second : nullptr;
}

ID3D12PipelineState* ParticleRendererDX12::SelectPipeline(const PipelineArray& pipelines, BlendMode mode) const
{
	const size_t index = static_cast<size_t>(mode);
	return index < pipelines.size() ? pipelines[index].Get() : pipelines[static_cast<size_t>(BlendMode::Normal)].Get();
}

// ===============================================
// 毎フレーム
// ===============================================
void ParticleRendererDX12::Prepare(const ParticleWorld& world, const CameraParams& camera)
{
	preparedInstanceCount_ = 0;
	for (auto& kv : batches_) { kv.second.count = 0; }
	if (!valid_) { return; }

	// ビルボード行列（カメラの回転のみ）
	Mat4 billboard = Multiply(MakeRotateY(kBackToFrontAngle), camera.cameraWorld);
	billboard.m[3][0] = billboard.m[3][1] = billboard.m[3][2] = 0.0f;
	const Mat4 identity = MakeIdentity();

	BeginGpuFrame();
	world.ForEachEmitter([&](const EmitterInstance& emitter, const SystemInstance&) {
		if (emitter.IsGpu()) {
			PrepareGpuEmitter(emitter, camera, billboard);
			return;
		}
		const EmitterAsset* asset = emitter.GetAsset();
		if (!asset || emitter.GetParticles().empty() || !emitter.IsVisible()) { return; }

		Batch* batch = GetOrCreateBatch(asset->emitterSettings);
		if (!batch) { return; }

		const bool useBillboard = asset->render.useBillboard;
		const bool localSpace = asset->emitterSpawn.useLocalSpace;
		const float flipY = asset->render.flipY ? 1.0f : 0.0f;
		const Vec3& emitterPos = emitter.GetTransform().translate;

		for (const Particle& p : emitter.GetParticles()) {
			if (!p.active) { continue; }
			if (batch->count >= desc_.maxInstancesPerBatch) { break; }

			Vec3 position = p.position;
			if (localSpace) { position += emitterPos; }

			// world = S * Billboard * R * T（旧実装と同じ順）
			Mat4 rotate;
			if (useBillboard) {
				rotate = MakeRotateZ(p.rotation.z); // ビルボード時は Z 回転のみ
			}
			else {
				rotate = Multiply(MakeRotateZ(p.rotation.z), Multiply(MakeRotateY(p.rotation.y), MakeRotateX(p.rotation.x)));
			}
			const Mat4 worldMatrix = Multiply(Multiply(Multiply(
				MakeScale(p.scale), useBillboard ? billboard : identity), rotate), MakeTranslate(position));

			Vec4 color = p.color;
			if (desc_.applyLifetimeFade) {
				const float age = std::clamp(p.NormalizedAge(), 0.0f, 1.0f);
				// windows.h の max マクロを避けるため括弧で囲む
				color.w = (std::max)(0.0f, color.w * (1.0f - age));
			}

			ParticleForGPU& gpu = batch->mapped[batch->count++];
			gpu.wvp = Multiply(worldMatrix, camera.viewProjection);
			gpu.world = worldMatrix;
			gpu.color = color;
			gpu.flipY = flipY;
		}
	});

	EndGpuFrame();

	for (const auto& kv : batches_) { preparedInstanceCount_ += kv.second.count; }
}

void ParticleRendererDX12::Draw()
{
	if (!valid_) { return; }

	ID3D12GraphicsCommandList* cmd = gfx_.GetCommandList();
	// GPU の粒：計算（コンピュート）→ 描画（ExecuteIndirect）
	DrawGpu(cmd);
	if (preparedInstanceCount_ == 0) { return; }

	cmd->SetGraphicsRootSignature(rootSignature_.Get());
	cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	cmd->SetGraphicsRootConstantBufferView(kRootMaterial, materialBuffer_->GetGPUVirtualAddress());

	for (const auto& [key, batch] : batches_) {
		if (batch.count == 0) { continue; }
		const MeshBuffer* mesh = FindMesh(key.shape);
		if (!mesh) { continue; }

		cmd->SetPipelineState(SelectPipeline(pipelines_, key.blendMode));
		cmd->IASetVertexBuffers(0, 1, &mesh->view);
		cmd->SetGraphicsRootDescriptorTable(kRootInstances, batch.instanceSrv.gpu);
		cmd->SetGraphicsRootDescriptorTable(kRootTexture, batch.texture);
		cmd->DrawInstanced(mesh->vertexCount, batch.count, 0, 0);
	}
}

} // namespace jparticle::dx12
