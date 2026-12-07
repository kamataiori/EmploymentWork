// ParticleRendererDX12 のうち「帯でつなぐ（トレイル）」の描画
// 粒を生まれた順につなぎ、1本の三角形ストリップとして毎フレーム頂点を作る（CPU で計算する Emitter のみ）
#include "ParticleRendererDX12.h"
#include "../Core/EmitterInstance.h"

#include <algorithm>
#include <cmath>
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

// 点と点の間を曲線で細かく分ける（速い振りでも多角形に見えないように）。
// 両端のうち大きく動いた方の移動距離をこの長さごとに分ける
constexpr float kRibbonSubdivisionLength = 0.08f;
constexpr uint32_t kRibbonMaxSubdivisions = 16; // 1区間あたりの分割数の上限
constexpr float kCatmullRomHalf = 0.5f;

// 帯の1点（両端の位置・色・U）
struct RibbonPoint {
	Vec3 edge[kRibbonVerticesPerPoint];
	Vec4 color;
	float u = 0.0f;
};

// 一様 Catmull-Rom 曲線：p1 → p2 の間の t（0〜1）の位置（p0・p3 は前後の点）
Vec3 CatmullRom(const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3, float t)
{
	const float t2 = t * t;
	const float t3 = t2 * t;
	const Vec3 a = p1 * 2.0f;
	const Vec3 b = p2 - p0;
	const Vec3 c = p0 * 2.0f - p1 * 5.0f + p2 * 4.0f - p3;
	const Vec3 d = p1 * 3.0f - p0 - p2 * 3.0f + p3;
	return (a + b * t + c * t2 + d * t3) * kCatmullRomHalf;
}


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

	// まず各点の両端を求める
	const size_t count = points.size();
	std::vector<RibbonPoint> ribbon(count);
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

		RibbonPoint& rp = ribbon[i];
		rp.color = p.color;
		const float age = std::clamp(p.NormalizedAge(), 0.0f, 1.0f);
		if (desc_.applyLifetimeFade) {
			rp.color.w = (std::max)(0.0f, rp.color.w * (1.0f - age));
		}
		rp.u = 1.0f - age; // 新しい側 1 → 古い側 0
		rp.edge[0] = position + offset; // + 側（V=0）
		rp.edge[1] = position - offset; // - 側（V=1）
	}

	// 区切り（発生を止めて再開した所）ごとに分け、区間を曲線で細かく分ける
	struct Strip {
		size_t first;
		size_t last; // 含む
	};
	std::vector<Strip> strips;
	for (size_t i = 0; i < count;) {
		size_t j = i;
		while (j + 1 < count && points[j + 1]->ribbonStrip == points[i]->ribbonStrip) { ++j; }
		if (j > i) { strips.push_back({ i, j }); }
		i = j + 1;
	}
	if (strips.empty()) { return; }

	auto subdivisions = [&](size_t i) {
		const float move = (std::max)(Length(ribbon[i + 1].edge[0] - ribbon[i].edge[0]), Length(ribbon[i + 1].edge[1] - ribbon[i].edge[1]));
		const float pieces = std::ceil(move / kRibbonSubdivisionLength);
		return std::clamp(static_cast<uint32_t>(pieces), 1u, kRibbonMaxSubdivisions);
	};
	size_t totalPoints = 0;
	for (const Strip& strip : strips) {
		totalPoints += 1;
		for (size_t i = strip.first; i < strip.last; ++i) { totalPoints += subdivisions(i); }
	}
	const size_t bytes = sizeof(RibbonVertex) * kRibbonVerticesPerPoint * totalPoints;
	const UploadAllocation vb = AllocateUpload(bytes);
	if (!vb.cpu) { return; }
	RibbonVertex* out = static_cast<RibbonVertex*>(vb.cpu);
	size_t written = 0;
	auto emit = [&](const Vec3 (&edge)[kRibbonVerticesPerPoint], const Vec4& color, float u) {
		for (uint32_t k = 0; k < kRibbonVerticesPerPoint; ++k) {
			RibbonVertex& v = out[written * kRibbonVerticesPerPoint + k];
			v.position[0] = edge[k].x;
			v.position[1] = edge[k].y;
			v.position[2] = edge[k].z;
			v.position[3] = 1.0f;
			v.texcoord[0] = u;
			v.texcoord[1] = static_cast<float>(k);
			v.color[0] = color.x;
			v.color[1] = color.y;
			v.color[2] = color.z;
			v.color[3] = color.w;
		}
		++written;
	};

	const D3D12_GPU_DESCRIPTOR_HANDLE texture = GetTexture(ResolveTexturePath(asset->emitterSettings));
	if (texture.ptr == 0) { return; }
	RibbonDraw draw;
	draw.view.BufferLocation = vb.gpu;
	draw.view.SizeInBytes = static_cast<UINT>(bytes);
	draw.view.StrideInBytes = sizeof(RibbonVertex);
	draw.blendMode = asset->emitterSettings.blendMode;
	draw.texture = texture;

	for (const Strip& strip : strips) {
		const size_t begin = written;
		for (size_t i = strip.first; i < strip.last; ++i) {
			// 前後の点（帯の端では端の点をそのまま使う）
			const RibbonPoint& p0 = ribbon[i > strip.first ? i - 1 : i];
			const RibbonPoint& p1 = ribbon[i];
			const RibbonPoint& p2 = ribbon[i + 1];
			const RibbonPoint& p3 = ribbon[i + 1 < strip.last ? i + 2 : i + 1];
			const uint32_t pieces = subdivisions(i);
			for (uint32_t n = 0; n < pieces; ++n) {
				const float t = static_cast<float>(n) / static_cast<float>(pieces);
				Vec3 edge[kRibbonVerticesPerPoint];
				for (uint32_t k = 0; k < kRibbonVerticesPerPoint; ++k) {
					edge[k] = CatmullRom(p0.edge[k], p1.edge[k], p2.edge[k], p3.edge[k], t);
				}
				emit(edge, Lerp(p1.color, p2.color, t), p1.u + (p2.u - p1.u) * t);
			}
		}
		const RibbonPoint& tail = ribbon[strip.last];
		emit(tail.edge, tail.color, tail.u);
		draw.startVertex = static_cast<uint32_t>(begin * kRibbonVerticesPerPoint);
		draw.vertexCount = static_cast<uint32_t>((written - begin) * kRibbonVerticesPerPoint);
		ribbonDraws_.push_back(draw);
	}

	if (ribbonConstants_ == 0) {
		const UploadAllocation cb = AllocateUpload(sizeof(RibbonConstants));
		if (!cb.cpu) { return; }
		RibbonConstants constants{ camera.viewProjection };
		std::memcpy(cb.cpu, &constants, sizeof(constants));
		ribbonConstants_ = cb.gpu;
	}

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
		cmd->DrawInstanced(d.vertexCount, 1, d.startVertex, 0);
	}
}

} // namespace jparticle::dx12
