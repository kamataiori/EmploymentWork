// ParticleRendererDX12 のうち「帯でつなぐ（トレイル）」の描画
// 粒を生まれた順につなぎ、1本の三角形ストリップとして毎フレーム頂点を作る（CPU で計算する Emitter のみ）
#include "ParticleRendererDX12.h"
#include "../Core/EmitterInstance.h"

#include <algorithm>
#include <cstring>

namespace jparticle::dx12 {

namespace {

// 帯のルートパラメータの番号
enum RibbonRootParam : UINT {
	kRibbonRootMaterial = 0,  // b0 (PS)
	kRibbonRootConstants = 1, // b1 (VS) viewProjection
	kRibbonRootTexture = 2,   // t0 (PS)
	kRibbonRootParamCount,
};

constexpr uint32_t kRibbonVerticesPerPoint = 2;
constexpr float kRibbonHalf = 0.5f; // 幅の半分ずつ両側へ
// 向きが決まらない最初の点で使う広げる向き
const Vec3 kRibbonDefaultSide{ 0.0f, 1.0f, 0.0f };

struct RibbonConstants {
	Mat4 viewProjection;
};

} // namespace

bool ParticleRendererDX12::CreateRibbonPipelines()
{
	D3D12_DESCRIPTOR_RANGE srvRange{};
	srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	srvRange.NumDescriptors = 1;
	srvRange.BaseShaderRegister = 0;
	srvRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

	D3D12_ROOT_PARAMETER params[kRibbonRootParamCount]{};
	params[kRibbonRootMaterial].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	params[kRibbonRootMaterial].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	params[kRibbonRootMaterial].Descriptor.ShaderRegister = 0;

	params[kRibbonRootConstants].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	params[kRibbonRootConstants].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
	params[kRibbonRootConstants].Descriptor.ShaderRegister = 1;

	params[kRibbonRootTexture].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	params[kRibbonRootTexture].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	params[kRibbonRootTexture].DescriptorTable.pDescriptorRanges = &srvRange;
	params[kRibbonRootTexture].DescriptorTable.NumDescriptorRanges = 1;

	// U（帯の長さ方向）は端をにじませないよう CLAMP
	D3D12_STATIC_SAMPLER_DESC sampler{};
	sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
	sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
	sampler.MaxLOD = D3D12_FLOAT32_MAX;
	sampler.ShaderRegister = 0;
	sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	D3D12_ROOT_SIGNATURE_DESC desc{};
	desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
	desc.pParameters = params;
	desc.NumParameters = kRibbonRootParamCount;
	desc.pStaticSamplers = &sampler;
	desc.NumStaticSamplers = 1;
	if (!CreateRootSignatureFromDesc(desc, ribbonRootSignature_)) { return false; }

	const std::vector<uint8_t> vs = gfx_.CompileShader(desc_.ribbonVertexShaderPath, L"vs_6_0");
	const std::vector<uint8_t> ps = gfx_.CompileShader(desc_.pixelShaderPath, L"ps_6_0");
	if (vs.empty() || ps.empty()) {
		gfx_.Log("[jparticle] ribbon shader compile failed");
		return false;
	}
	const D3D12_INPUT_ELEMENT_DESC inputElements[] = {
		{ "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
	};
	return BuildPipelines(ribbonRootSignature_.Get(), vs, ps,
		{ inputElements, static_cast<UINT>(std::size(inputElements)) }, ribbonPipelines_);
}

void ParticleRendererDX12::PrepareRibbon(const EmitterInstance& emitter, const CameraParams& camera)
{
	if (!ribbonValid_) { return; }
	const EmitterAsset* asset = emitter.GetAsset();
	if (!asset) { return; }

	// 生まれた順（番号の小さい順 = 古い順）に並べる
	std::vector<const Particle*> points;
	points.reserve(emitter.GetParticles().size());
	for (const Particle& p : emitter.GetParticles()) {
		if (p.active) { points.push_back(&p); }
	}
	if (points.size() < 2) { return; }
	std::sort(points.begin(), points.end(), [](const Particle* a, const Particle* b) { return a->id < b->id; });
	if (points.size() > desc_.maxRibbonPoints) {
		points.erase(points.begin(), points.end() - desc_.maxRibbonPoints);
	}

	const RibbonFacing facing = asset->render.ribbon.facing;
	const bool localSpace = asset->emitterSpawn.useLocalSpace;
	// ローカル空間で回転にもついていくときは、位置と広げる向きをエミッタの回転で回す
	const Vec3 localRotate = RotatesInLocalSpace(asset->emitterSpawn) ? emitter.GetTransform().rotate : Vec3{};
	const Vec3 emitterPos = emitter.GetTransform().translate;
	const Vec3 cameraPos{ camera.cameraWorld.m[3][0], camera.cameraWorld.m[3][1], camera.cameraWorld.m[3][2] };
	auto worldPosition = [&](const Particle& p) {
		return localSpace ? RotateEuler(p.position, localRotate) + emitterPos : p.position;
	};

	const size_t count = points.size();
	const size_t bytes = sizeof(RibbonVertex) * kRibbonVerticesPerPoint * count;
	const UploadAllocation vb = AllocateUpload(bytes);
	if (!vb.cpu) { return; }
	RibbonVertex* out = static_cast<RibbonVertex*>(vb.cpu);

	Vec3 side = kRibbonDefaultSide;
	for (size_t i = 0; i < count; ++i) {
		const Particle& p = *points[i];
		const Vec3 position = worldPosition(p);
		if (facing == RibbonFacing::Camera) {
			// 帯の進む向きと、カメラへの向きの両方に直交する向きへ広げる（向きが決まらなければ前の点と同じ）
			const Vec3 tangent = worldPosition(*points[(std::min)(i + 1, count - 1)]) - worldPosition(*points[i > 0 ? i - 1 : 0]);
			side = Normalize(Cross(tangent, cameraPos - position), side);
		}
		else {
			side = Normalize(RotateEuler(p.ribbonAxis, localRotate), side);
		}
		const Vec3 offset = side * (p.scale.x * kRibbonHalf);

		Vec4 color = p.color;
		const float age = std::clamp(p.NormalizedAge(), 0.0f, 1.0f);
		if (desc_.applyLifetimeFade) {
			color.w = (std::max)(0.0f, color.w * (1.0f - age));
		}
		const float u = 1.0f - age; // 新しい側 1 → 古い側 0
		const Vec3 corners[kRibbonVerticesPerPoint] = { position + offset, position - offset };
		for (uint32_t k = 0; k < kRibbonVerticesPerPoint; ++k) {
			RibbonVertex& v = out[i * kRibbonVerticesPerPoint + k];
			v.position[0] = corners[k].x;
			v.position[1] = corners[k].y;
			v.position[2] = corners[k].z;
			v.position[3] = 1.0f;
			v.texcoord[0] = u;
			v.texcoord[1] = static_cast<float>(k); // + 側 0 / - 側 1
			v.color[0] = color.x;
			v.color[1] = color.y;
			v.color[2] = color.z;
			v.color[3] = color.w;
		}
	}

	if (ribbonConstants_ == 0) {
		const UploadAllocation cb = AllocateUpload(sizeof(RibbonConstants));
		if (!cb.cpu) { return; }
		RibbonConstants constants{ camera.viewProjection };
		std::memcpy(cb.cpu, &constants, sizeof(constants));
		ribbonConstants_ = cb.gpu;
	}

	RibbonDraw draw;
	draw.view.BufferLocation = vb.gpu;
	draw.view.SizeInBytes = static_cast<UINT>(bytes);
	draw.view.StrideInBytes = sizeof(RibbonVertex);
	draw.vertexCount = static_cast<uint32_t>(count * kRibbonVerticesPerPoint);
	draw.blendMode = asset->emitterSettings.blendMode;
	draw.texture = GetTexture(ResolveTexturePath(asset->emitterSettings));
	if (draw.texture.ptr == 0) { return; }
	ribbonDraws_.push_back(draw);
}

void ParticleRendererDX12::DrawRibbons(ID3D12GraphicsCommandList* cmd)
{
	if (!ribbonValid_ || ribbonDraws_.empty() || ribbonConstants_ == 0) { return; }
	cmd->SetGraphicsRootSignature(ribbonRootSignature_.Get());
	cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	cmd->SetGraphicsRootConstantBufferView(kRibbonRootMaterial, materialBuffer_->GetGPUVirtualAddress());
	cmd->SetGraphicsRootConstantBufferView(kRibbonRootConstants, ribbonConstants_);
	for (const RibbonDraw& d : ribbonDraws_) {
		cmd->SetPipelineState(SelectPipeline(ribbonPipelines_, d.blendMode));
		cmd->IASetVertexBuffers(0, 1, &d.view);
		cmd->SetGraphicsRootDescriptorTable(kRibbonRootTexture, d.texture);
		cmd->DrawInstanced(d.vertexCount, 1, 0, 0);
	}
}

} // namespace jparticle::dx12
