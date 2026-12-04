#include "GridRenderer.h"

#include <cstring>
#include <vector>

namespace jparticle::app {

using Microsoft::WRL::ComPtr;

namespace {

constexpr int   kGridHalfLines = 20;    // 原点から片側に何本引くか
constexpr float kGridSpacing = 1.0f;    // 線の間隔
constexpr int   kMajorLineInterval = 5; // 何本ごとに太線（明るい線）にするか
constexpr UINT  kViewProjectionConstants = 16;

struct GridVertex {
	float position[3];
	float color[4];
};

const float kMinorColor[4] = { 0.30f, 0.30f, 0.33f, 1.0f };
const float kMajorColor[4] = { 0.45f, 0.45f, 0.50f, 1.0f };
const float kAxisXColor[4] = { 0.80f, 0.25f, 0.25f, 1.0f };
const float kAxisZColor[4] = { 0.25f, 0.40f, 0.85f, 1.0f };

void PushLine(std::vector<GridVertex>& v, float x0, float z0, float x1, float z1, const float color[4])
{
	v.push_back({ { x0, 0.0f, z0 }, { color[0], color[1], color[2], color[3] } });
	v.push_back({ { x1, 0.0f, z1 }, { color[0], color[1], color[2], color[3] } });
}

} // namespace

bool GridRenderer::Initialize(StandaloneGfx& gfx, DXGI_FORMAT rtvFormat, DXGI_FORMAT dsvFormat)
{
	ID3D12Device* device = gfx.GetDevice();

	// ----- ルートシグネチャ：ViewProjection をルート定数で渡すだけ -----
	D3D12_ROOT_PARAMETER param{};
	param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	param.ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
	param.Constants.ShaderRegister = 0;
	param.Constants.Num32BitValues = kViewProjectionConstants;
	D3D12_ROOT_SIGNATURE_DESC rsDesc{};
	rsDesc.NumParameters = 1;
	rsDesc.pParameters = &param;
	rsDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
	ComPtr<ID3DBlob> blob, error;
	if (FAILED(D3D12SerializeRootSignature(&rsDesc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error)) ||
		FAILED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&rootSignature_)))) {
		gfx.Log("[ParticleEditorApp] grid root signature failed");
		return false;
	}

	// ----- パイプライン -----
	const std::vector<uint8_t> vs = gfx.CompileShader(L"JuegoParticle/App/Shaders/Grid.VS.hlsl", L"vs_6_0");
	const std::vector<uint8_t> ps = gfx.CompileShader(L"JuegoParticle/App/Shaders/Grid.PS.hlsl", L"ps_6_0");
	if (vs.empty() || ps.empty()) { return false; }

	const D3D12_INPUT_ELEMENT_DESC layout[] = {
		{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
	};
	D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
	desc.pRootSignature = rootSignature_.Get();
	desc.InputLayout = { layout, static_cast<UINT>(std::size(layout)) };
	desc.VS = { vs.data(), vs.size() };
	desc.PS = { ps.data(), ps.size() };
	desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
	desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
	desc.RasterizerState.DepthClipEnable = TRUE;
	desc.DepthStencilState.DepthEnable = TRUE;
	desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
	desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
	desc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;
	desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE;
	desc.NumRenderTargets = 1;
	desc.RTVFormats[0] = rtvFormat;
	desc.DSVFormat = dsvFormat;
	desc.SampleDesc.Count = 1;
	if (FAILED(device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pipeline_)))) {
		gfx.Log("[ParticleEditorApp] grid pipeline failed");
		return false;
	}

	// ----- 頂点 -----
	std::vector<GridVertex> vertices;
	const float extent = kGridHalfLines * kGridSpacing;
	for (int i = -kGridHalfLines; i <= kGridHalfLines; ++i) {
		const float p = i * kGridSpacing;
		const bool major = (i % kMajorLineInterval) == 0;
		// Z 方向の線（x = p）
		PushLine(vertices, p, -extent, p, extent, i == 0 ? kAxisZColor : (major ? kMajorColor : kMinorColor));
		// X 方向の線（z = p）
		PushLine(vertices, -extent, p, extent, p, i == 0 ? kAxisXColor : (major ? kMajorColor : kMinorColor));
	}
	vertexCount_ = static_cast<UINT>(vertices.size());

	const UINT64 bytes = sizeof(GridVertex) * vertices.size();
	D3D12_HEAP_PROPERTIES heap{};
	heap.Type = D3D12_HEAP_TYPE_UPLOAD;
	D3D12_RESOURCE_DESC bufferDesc{};
	bufferDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	bufferDesc.Width = bytes;
	bufferDesc.Height = 1;
	bufferDesc.DepthOrArraySize = 1;
	bufferDesc.MipLevels = 1;
	bufferDesc.SampleDesc.Count = 1;
	bufferDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &bufferDesc,
		D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&vertexBuffer_)))) {
		return false;
	}
	void* mapped = nullptr;
	vertexBuffer_->Map(0, nullptr, &mapped);
	std::memcpy(mapped, vertices.data(), static_cast<size_t>(bytes));
	vertexBuffer_->Unmap(0, nullptr);
	vertexView_.BufferLocation = vertexBuffer_->GetGPUVirtualAddress();
	vertexView_.SizeInBytes = static_cast<UINT>(bytes);
	vertexView_.StrideInBytes = sizeof(GridVertex);
	return true;
}

void GridRenderer::Draw(ID3D12GraphicsCommandList* commandList, const Mat4& viewProjection)
{
	if (!pipeline_) { return; }
	commandList->SetGraphicsRootSignature(rootSignature_.Get());
	commandList->SetPipelineState(pipeline_.Get());
	commandList->SetGraphicsRoot32BitConstants(0, kViewProjectionConstants, viewProjection.m, 0);
	commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_LINELIST);
	commandList->IASetVertexBuffers(0, 1, &vertexView_);
	commandList->DrawInstanced(vertexCount_, 1, 0, 0);
}

} // namespace jparticle::app
