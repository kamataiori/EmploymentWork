// ===============================================
// ParticleRendererDX12 の GPU シミュレーション部分
//
// 流れ（エミッタ1つにつき）：
//   Prepare : EmitterInstance が記録した GpuStep（dt・発生要求・位置など）を定数に詰める
//   Draw    : [初期化] → (発生 → 更新) × 更新の数 → 引数 の順にコンピュートを積み、
//             粒のバッファを SRV にして ExecuteIndirect で描く
// シェーダー：Shaders/JParticleSim.CS.hlsl（計算）/ JParticleGPU.VS.hlsl（描画）
// ===============================================
#include "ParticleRendererDX12.h"
#include "../Core/EmitterInstance.h"
#include "../Core/SimConstants.h"

#include <algorithm>
#include <cstring>

namespace jparticle::dx12 {

using Microsoft::WRL::ComPtr;

namespace {

// ----- シェーダーと合わせる値 -----
// 計算シェーダーの [numthreads]
constexpr uint32_t kSimThreadGroupSize = 256;
// 1回の発生ディスパッチで扱う発生のまとまり（MAX_SPAWNS）
constexpr size_t kSpawnsPerDispatch = 4;
// カーブ・グラデーションのキーの上限（これより多いキーは等間隔に取り直す）
constexpr size_t kMaxGpuCurveKeys = sim::kMaxGpuCurveKeys;
constexpr size_t kCurveVec4Count = kMaxGpuCurveKeys / 2;   // float4 に (t, v) を2つずつ
constexpr size_t kGradientTVec4Count = kMaxGpuCurveKeys / 4; // float4 に t を4つずつ

// 計算シェーダーの処理（gMode）
enum SimMode : uint32_t {
	kModeInit = 0,
	kModeEmit = 1,
	kModeUpdate = 2,
	kModeArgs = 3,
};

// 計算シェーダーのフラグ（JParticleSim.CS.hlsl の F_*）
enum GpuSimFlag : uint32_t {
	kFlagVelocityRandom = 1u << 0,
	kFlagOffsetRandom = 1u << 1,
	kFlagScaleRandom = 1u << 2,
	kFlagRotateRandom = 1u << 3,
	kFlagRotationSpeedRandom = 1u << 4,
	kFlagScaleSpeedRandom = 1u << 5,
	kFlagLifetimeRandom = 1u << 6,
	kFlagColorRandom = 1u << 7,
	kFlagShape = 1u << 8,
	kFlagOutwardRandom = 1u << 9,
	kFlagLocalSpace = 1u << 10,
	kFlagRandomPosition = 1u << 11,
	kFlagGravity = 1u << 12,
	kFlagDrag = 1u << 13,
	kFlagCurl = 1u << 14,
	kFlagCurlAsForce = 1u << 15,
	kFlagVortex = 1u << 16,
	kFlagKillAtCenter = 1u << 17,
	kFlagFloor = 1u << 18,
	kFlagFloorKill = 1u << 19,
	kFlagGradient = 1u << 20,
	kFlagFollowRotation = 1u << 21,
};

// 描画シェーダーのフラグ（JParticleGPU.VS.hlsl の D_*）
enum GpuDrawFlag : uint32_t {
	kDrawBillboard = 1u << 0,
	kDrawFlipY = 1u << 1,
	kDrawFade = 1u << 2,
	kDrawAlignToEmitter = 1u << 3,
	kDrawRotateLocal = 1u << 4, // ローカル空間の粒の位置をエミッタの回転で回す
};

// 計算シェーダーのルートパラメータ
enum ComputeRootParam : UINT {
	kComputeRootSim = 0,     // b0 SimConstants
	kComputeRootMode = 1,    // b1 gMode（32bit 定数1つ）
	kComputeRootParticles,   // u0
	kComputeRootFreeList,    // u1
	kComputeRootCounters,    // u2
	kComputeRootDrawList,    // u3
	kComputeRootArgs,        // u4
	kComputeRootParamCount,
};

// GPU 描画のルートパラメータ
enum GpuDrawRootParam : UINT {
	kGpuDrawRootMaterial = 0,  // b0 (PS)
	kGpuDrawRootDraw = 1,      // b1 (VS)
	kGpuDrawRootParticles = 2, // t0 (VS)
	kGpuDrawRootDrawList = 3,  // t1 (VS)
	kGpuDrawRootTexture = 4,   // t0 (PS) テーブル
	kGpuDrawRootParamCount,
};

struct UInt4 {
	uint32_t x = 0, y = 0, z = 0, w = 0;
};

// JParticleSim.CS.hlsl の SimConstants と同じ並び（すべて 16 バイト単位）
struct SimConstants {
	UInt4 counts;       // x=1粒の頂点数 y=容量 z=乱数の種 w=flags
	UInt4 counts2;      // x=発生の形 y=ノイズの種 z=グラデーションのキー数
	UInt4 curveCounts;  // x=大きさ y=明るさ z=色の進み w=速さ
	UInt4 curveCounts2; // x=カールの強さ
	UInt4 spawnCounts;
	Vec4 spawnFrom[kSpawnsPerDispatch];
	Vec4 spawnTo[kSpawnsPerDispatch];
	Vec4 timeInfo;
	Vec4 emitterPos;
	Vec4 emitterRot;
	Vec4 velocity;
	Vec4 velocityMin;
	Vec4 velocityMax;
	Vec4 offset;
	Vec4 offsetMin;
	Vec4 offsetMax;
	Vec4 scale;
	Vec4 scaleMin;
	Vec4 scaleMax;
	Vec4 rotate;
	Vec4 rotateMin;
	Vec4 rotateMax;
	Vec4 rotSpeed;
	Vec4 rotSpeedMin;
	Vec4 rotSpeedMax;
	Vec4 scaleSpeed;
	Vec4 scaleSpeedMin;
	Vec4 scaleSpeedMax;
	Vec4 lifetime;
	Vec4 color;
	Vec4 otherColor;
	Vec4 paramColor;
	Vec4 inheritedVelocity;
	Vec4 shape;
	Vec4 shapeOutward;
	Vec4 shapeRotate;
	Vec4 drag;
	Vec4 curl;
	Vec4 vortexCenter;
	Vec4 vortexAxis;
	Vec4 floorParams;
	Vec4 scaleCurve[kCurveVec4Count];
	Vec4 colorCurve[kCurveVec4Count];
	Vec4 gradTimeCurve[kCurveVec4Count];
	Vec4 speedCurve[kCurveVec4Count];
	Vec4 curlCurve[kCurveVec4Count];
	Vec4 gradientT[kGradientTVec4Count];
	Vec4 gradientColor[kMaxGpuCurveKeys];
};
constexpr size_t kSimConstantsVec4Count = 77;
static_assert(sizeof(SimConstants) == kSimConstantsVec4Count * sizeof(Vec4), "SimConstants layout mismatch with shader");

// JParticleGPU.VS.hlsl の DrawConstants と同じ並び
struct DrawConstants {
	Mat4 viewProjection;
	Mat4 billboard;
	Mat4 emitterRotation; // エミッタの向きに合わせるときの回転（X → Y → Z）
	Vec4 emitterOffset;
	UInt4 flags;
};

// JParticleSim.CS.hlsl の Particle と同じ並び（読み戻し用）
struct GpuParticle {
	Vec3 position;
	float life;
	Vec3 velocity;
	float maxLife;
	Vec3 rotation;
	float alive;
	Vec3 rotationSpeed;
	float padding0;
	Vec3 scale;
	float padding1;
	Vec3 scaleSpeed;
	float padding2;
	Vec3 initialScale;
	float padding3;
	Vec4 initialColor;
	Vec4 color;
};
constexpr size_t kGpuParticleSize = 144;
static_assert(sizeof(GpuParticle) == kGpuParticleSize, "GpuParticle layout mismatch with shader");

// counters バッファ：+0 空きの数 / +4 描く数
constexpr size_t kCounterBufferSize = sizeof(uint32_t) * 2;
constexpr size_t kDrawCountOffset = sizeof(uint32_t);
// DrawInstanced の引数（頂点数・インスタンス数・開始頂点・開始インスタンス）
constexpr size_t kDrawArgsSize = sizeof(D3D12_DRAW_ARGUMENTS);

// 定数バッファの置き場所は 256 バイト境界
constexpr size_t kConstantBufferAlignment = D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT;
// 定数の置き場を1つ作るときの最小サイズ
constexpr size_t kMinUploadChunkSize = 256 * 1024;
// 使い終わった資源を取っておくフレーム数と個数の上限
constexpr uint64_t kRetiredKeepFrames = 300;
constexpr size_t kMaxRetiredStates = 16;

// ----- 乱数の種を混ぜる（同じ種が続かないように） -----
constexpr uint32_t kSeedMulA = 0x9e3779b1u;
constexpr uint32_t kSeedMulB = 0x85ebca77u;
constexpr uint32_t kSeedShift = 15u;

uint32_t MixSeed(uint32_t seed, uint64_t serial, uint32_t chunk)
{
	uint32_t h = seed ^ (static_cast<uint32_t>(serial) * kSeedMulA) ^ (static_cast<uint32_t>(serial >> 32) * kSeedMulB);
	h ^= (chunk + 1u) * kSeedMulB;
	h ^= h >> kSeedShift;
	h *= kSeedMulA;
	h ^= h >> kSeedShift;
	return h;
}

uint32_t DivideRoundUp(uint32_t value, uint32_t divisor) { return (value + divisor - 1) / divisor; }

size_t AlignUp(size_t value, size_t alignment) { return (value + alignment - 1) / alignment * alignment; }

Vec4 ToVec4(const Vec3& v, float w = 0.0f) { return { v.x, v.y, v.z, w }; }

// RandomRange3 を (固定値, 最小, 最大) に詰める
void PackRange(const RandomRange3& range, const Vec3& fixedValue, Vec4& value, Vec4& minValue, Vec4& maxValue)
{
	value = ToVec4(fixedValue, value.w);
	minValue = ToVec4(range.minValue);
	maxValue = ToVec4(range.maxValue);
}

// カーブを (t, v) の組で詰める。キーが多ければ等間隔に取り直す。無効なら 0 個（シェーダーは 1 を返す）
uint32_t PackCurve(const Curve1D& curve, Vec4 (&out)[kCurveVec4Count])
{
	if (!curve.IsActive()) { return 0; }
	float keys[kMaxGpuCurveKeys * 2]{};
	size_t count = curve.keys.size();
	if (count <= kMaxGpuCurveKeys) {
		for (size_t i = 0; i < count; ++i) {
			keys[i * 2] = curve.keys[i].t;
			keys[i * 2 + 1] = curve.keys[i].v;
		}
	}
	else {
		count = kMaxGpuCurveKeys;
		const float first = curve.keys.front().t;
		const float last = curve.keys.back().t;
		for (size_t i = 0; i < count; ++i) {
			const float t = first + (last - first) * static_cast<float>(i) / static_cast<float>(count - 1);
			keys[i * 2] = t;
			keys[i * 2 + 1] = curve.Evaluate(t);
		}
	}
	std::memcpy(out, keys, sizeof(keys));
	return static_cast<uint32_t>(count);
}

uint32_t PackGradient(const ColorGradient& gradient, Vec4 (&times)[kGradientTVec4Count], Vec4 (&colors)[kMaxGpuCurveKeys])
{
	if (!gradient.IsActive()) { return 0; }
	float t[kMaxGpuCurveKeys]{};
	size_t count = gradient.keys.size();
	if (count <= kMaxGpuCurveKeys) {
		for (size_t i = 0; i < count; ++i) {
			t[i] = gradient.keys[i].t;
			colors[i] = gradient.keys[i].color;
		}
	}
	else {
		count = kMaxGpuCurveKeys;
		const float first = gradient.keys.front().t;
		const float last = gradient.keys.back().t;
		for (size_t i = 0; i < count; ++i) {
			t[i] = first + (last - first) * static_cast<float>(i) / static_cast<float>(count - 1);
			colors[i] = gradient.Evaluate(t[i]);
		}
	}
	std::memcpy(times, t, sizeof(t));
	return static_cast<uint32_t>(count);
}

// アセットから決まる部分（毎更新で変わらない部分）
SimConstants MakeBaseConstants(const EmitterAsset& asset, uint32_t capacity, uint32_t vertexCount, uint32_t noiseSeed)
{
	const EmitterSpawnModule& spawn = asset.emitterSpawn;
	const ParticleSpawnModule& pSpawn = asset.particleSpawn;
	const ParticleUpdateModule& update = asset.particleUpdate;
	const RenderModule& render = asset.render;

	SimConstants c{};
	uint32_t flags = 0;
	auto flagIf = [&flags](bool condition, uint32_t flag) {
		if (condition) { flags |= flag; }
	};
	flagIf(update.velocityRandom.useRandom, kFlagVelocityRandom);
	flagIf(pSpawn.initialOffsetRandom.useRandom, kFlagOffsetRandom);
	flagIf(pSpawn.initialScaleRandom.useRandom, kFlagScaleRandom);
	flagIf(pSpawn.initialRotateRandom.useRandom, kFlagRotateRandom);
	flagIf(update.rotationRandom.useRandom, kFlagRotationSpeedRandom);
	flagIf(update.scaleRandom.useRandom, kFlagScaleSpeedRandom);
	flagIf(update.lifeTimeRandom.useRandom, kFlagLifetimeRandom);
	flagIf(render.colorRandom.enabled, kFlagColorRandom);
	flagIf(spawn.shape.enabled, kFlagShape);
	flagIf(spawn.shape.outwardSpeedRandom.useRandom, kFlagOutwardRandom);
	flagIf(spawn.useLocalSpace, kFlagLocalSpace);
	flagIf(spawn.useRandomPosition, kFlagRandomPosition);
	flagIf(update.useGravity, kFlagGravity);
	flagIf(update.drag.enabled, kFlagDrag);
	flagIf(update.curlNoise.enabled, kFlagCurl);
	flagIf(update.curlNoise.asForce, kFlagCurlAsForce);
	flagIf(update.vortex.enabled, kFlagVortex);
	flagIf(update.vortex.killAtCenter, kFlagKillAtCenter);
	flagIf(update.floor.enabled, kFlagFloor);
	flagIf(update.floor.killOnHit, kFlagFloorKill);
	flagIf(render.colorGradient.IsActive(), kFlagGradient);
	flagIf(spawn.followEmitterRotation, kFlagFollowRotation);

	c.counts = { vertexCount, capacity, 0, flags };
	c.counts2.x = static_cast<uint32_t>(spawn.shape.shape);
	c.counts2.y = noiseSeed;
	c.counts2.z = PackGradient(render.colorGradient, c.gradientT, c.gradientColor);
	c.curveCounts.x = PackCurve(update.scaleCurve, c.scaleCurve);
	c.curveCounts.y = PackCurve(render.colorCurve, c.colorCurve);
	c.curveCounts.z = PackCurve(render.gradientTimeCurve, c.gradTimeCurve);
	c.curveCounts.w = PackCurve(update.speedCurve, c.speedCurve);
	c.curveCounts2.x = PackCurve(update.curlNoise.strengthCurve, c.curlCurve);

	PackRange(update.velocityRandom, update.velocity, c.velocity, c.velocityMin, c.velocityMax);
	PackRange(pSpawn.initialOffsetRandom, pSpawn.initialOffset, c.offset, c.offsetMin, c.offsetMax);
	PackRange(pSpawn.initialScaleRandom, pSpawn.initialScale, c.scale, c.scaleMin, c.scaleMax);
	PackRange(pSpawn.initialRotateRandom, pSpawn.initialRotate, c.rotate, c.rotateMin, c.rotateMax);
	PackRange(update.rotationRandom, update.rotationSpeed, c.rotSpeed, c.rotSpeedMin, c.rotSpeedMax);
	PackRange(update.scaleRandom, update.scaleSpeed, c.scaleSpeed, c.scaleSpeedMin, c.scaleSpeedMax);
	c.lifetime = { update.lifeTime, update.lifeTimeRandom.minValue, update.lifeTimeRandom.maxValue, 0.0f };
	c.color = render.color;
	c.otherColor = render.colorRandom.otherColor;

	const SpawnShapeFeature& shape = spawn.shape;
	const float cosLimit = std::cos(std::clamp(shape.coneAngle, 0.0f, sim::kMaxConeAngle) * kDegToRad);
	c.shape = { shape.radius, cosLimit, shape.outwardSpeed, 0.0f };
	c.shapeOutward = { shape.outwardSpeedRandom.minValue, shape.outwardSpeedRandom.maxValue, 0.0f, 0.0f };
	c.shapeRotate = ToVec4(shape.rotate * kDegToRad);
	c.drag = { update.drag.strength, 0.0f, 0.0f, 0.0f };
	c.curl = { update.curlNoise.strength, update.curlNoise.frequency, update.curlNoise.scrollSpeed, 0.0f };
	c.floorParams = { 0.0f, update.floor.bounce, update.floor.friction, 0.0f };
	return c;
}

// 1回の更新で変わる部分（EmitterInstance::UpdateParticles と同じ求め方）
void ApplyStep(SimConstants& c, const EmitterAsset& asset, const GpuStep& step)
{
	const ParticleUpdateModule& update = asset.particleUpdate;
	const Transform& t = step.transform;
	const bool localSpace = asset.emitterSpawn.useLocalSpace;

	c.timeInfo = { step.dt, step.time, sim::kRandomPositionExtent, sim::kGravity };
	// ローカル空間で回転にもついていくときは計算では回さず、描くときに回す（CPU と同じ）
	const Vec3 rotate = SimulationRotation(asset.emitterSpawn, t.rotate);
	c.emitterPos = ToVec4(t.translate);
	c.emitterRot = ToVec4(rotate);
	c.velocity.w = step.params.speed;
	c.scale.w = step.params.size;
	c.paramColor = step.params.color;
	c.inheritedVelocity = ToVec4(step.inheritedVelocity);

	if (update.vortex.enabled) {
		const Vec3 up{ 0.0f, 1.0f, 0.0f };
		Vec3 center = RotateEuler(update.vortex.centerOffset, rotate);
		if (!localSpace) { center += t.translate; }
		const Vec3 axis = RotateEuler(RotateEuler(up, update.vortex.axisTilt * kDegToRad), rotate);
		c.vortexCenter = ToVec4(center, update.vortex.orbitSpeed);
		c.vortexAxis = ToVec4(axis, update.vortex.pullSpeed);
	}
	if (update.floor.enabled) {
		const float worldFloor = update.floor.height + (update.floor.relativeToEmitter ? t.translate.y : 0.0f);
		c.floorParams.x = localSpace ? worldFloor - t.translate.y : worldFloor;
	}
}

} // namespace

// ===============================================
// 初期化
// ===============================================
bool ParticleRendererDX12::CreateGpuPipelines()
{
	ID3D12Device* device = gfx_.GetDevice();

	// ----- 計算 -----
	{
		D3D12_ROOT_PARAMETER params[kComputeRootParamCount]{};
		params[kComputeRootSim].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
		params[kComputeRootSim].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		params[kComputeRootSim].Descriptor.ShaderRegister = 0;
		params[kComputeRootMode].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
		params[kComputeRootMode].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		params[kComputeRootMode].Constants.ShaderRegister = 1;
		params[kComputeRootMode].Constants.Num32BitValues = 1;
		for (UINT i = kComputeRootParticles; i < kComputeRootParamCount; ++i) {
			params[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
			params[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
			params[i].Descriptor.ShaderRegister = i - kComputeRootParticles;
		}
		D3D12_ROOT_SIGNATURE_DESC desc{};
		desc.pParameters = params;
		desc.NumParameters = kComputeRootParamCount;
		if (!CreateRootSignatureFromDesc(desc, computeRootSignature_)) { return false; }

		const std::vector<uint8_t> cs = gfx_.CompileShader(desc_.simulationShaderPath, L"cs_6_0");
		if (cs.empty()) {
			gfx_.Log("[jparticle] GPU simulation shader compile failed");
			return false;
		}
		D3D12_COMPUTE_PIPELINE_STATE_DESC pso{};
		pso.pRootSignature = computeRootSignature_.Get();
		pso.CS = { cs.data(), cs.size() };
		if (FAILED(device->CreateComputePipelineState(&pso, IID_PPV_ARGS(&computePipeline_)))) {
			gfx_.Log("[jparticle] CreateComputePipelineState failed");
			return false;
		}
	}

	// ----- 描画 -----
	{
		D3D12_DESCRIPTOR_RANGE textureRange{};
		textureRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		textureRange.NumDescriptors = 1;
		textureRange.BaseShaderRegister = 0;
		textureRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_ROOT_PARAMETER params[kGpuDrawRootParamCount]{};
		params[kGpuDrawRootMaterial].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
		params[kGpuDrawRootMaterial].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		params[kGpuDrawRootMaterial].Descriptor.ShaderRegister = 0;
		params[kGpuDrawRootDraw].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
		params[kGpuDrawRootDraw].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
		params[kGpuDrawRootDraw].Descriptor.ShaderRegister = 1;
		params[kGpuDrawRootParticles].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
		params[kGpuDrawRootParticles].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
		params[kGpuDrawRootParticles].Descriptor.ShaderRegister = 0;
		params[kGpuDrawRootDrawList].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
		params[kGpuDrawRootDrawList].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
		params[kGpuDrawRootDrawList].Descriptor.ShaderRegister = 1;
		params[kGpuDrawRootTexture].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		params[kGpuDrawRootTexture].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		params[kGpuDrawRootTexture].DescriptorTable.pDescriptorRanges = &textureRange;
		params[kGpuDrawRootTexture].DescriptorTable.NumDescriptorRanges = 1;

		// CPU 版と同じサンプラー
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
		desc.NumParameters = kGpuDrawRootParamCount;
		desc.pStaticSamplers = &sampler;
		desc.NumStaticSamplers = 1;
		if (!CreateRootSignatureFromDesc(desc, gpuDrawRootSignature_)) { return false; }

		const std::vector<uint8_t> vs = gfx_.CompileShader(desc_.gpuVertexShaderPath, L"vs_6_0");
		const std::vector<uint8_t> ps = gfx_.CompileShader(desc_.pixelShaderPath, L"ps_6_0");
		if (vs.empty() || ps.empty()) {
			gfx_.Log("[jparticle] GPU particle shader compile failed");
			return false;
		}
		if (!BuildPipelines(gpuDrawRootSignature_.Get(), vs, ps, gpuDrawPipelines_)) { return false; }
	}

	// ----- ExecuteIndirect（DrawInstanced 1回分） -----
	D3D12_INDIRECT_ARGUMENT_DESC argument{};
	argument.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW;
	D3D12_COMMAND_SIGNATURE_DESC signature{};
	signature.ByteStride = static_cast<UINT>(kDrawArgsSize);
	signature.NumArgumentDescs = 1;
	signature.pArgumentDescs = &argument;
	if (FAILED(device->CreateCommandSignature(&signature, nullptr, IID_PPV_ARGS(&drawCommandSignature_)))) {
		gfx_.Log("[jparticle] CreateCommandSignature failed");
		return false;
	}
	return true;
}

ComPtr<ID3D12Resource> ParticleRendererDX12::CreateDefaultBuffer(size_t sizeInBytes)
{
	D3D12_HEAP_PROPERTIES heap{};
	heap.Type = D3D12_HEAP_TYPE_DEFAULT;
	D3D12_RESOURCE_DESC desc{};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	desc.Width = sizeInBytes;
	desc.Height = 1;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.SampleDesc.Count = 1;
	desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
	ComPtr<ID3D12Resource> resource;
	if (FAILED(gfx_.GetDevice()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
		D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&resource)))) {
		gfx_.Log("[jparticle] CreateCommittedResource (GPU particles) failed");
		return nullptr;
	}
	return resource;
}

ComPtr<ID3D12Resource> ParticleRendererDX12::CreateReadbackBuffer(size_t sizeInBytes)
{
	D3D12_HEAP_PROPERTIES heap{};
	heap.Type = D3D12_HEAP_TYPE_READBACK;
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
		D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&resource)))) {
		gfx_.Log("[jparticle] CreateCommittedResource (readback) failed");
		return nullptr;
	}
	return resource;
}

bool ParticleRendererDX12::CreateGpuState(GpuEmitterState& state, uint32_t capacity)
{
	state.capacity = capacity;
	state.particles.resource = CreateDefaultBuffer(static_cast<size_t>(capacity) * kGpuParticleSize);
	state.freeList.resource = CreateDefaultBuffer(static_cast<size_t>(capacity) * sizeof(uint32_t));
	state.counters.resource = CreateDefaultBuffer(kCounterBufferSize);
	state.drawList.resource = CreateDefaultBuffer(static_cast<size_t>(capacity) * sizeof(uint32_t));
	state.args.resource = CreateDefaultBuffer(kDrawArgsSize);
	return state.particles.resource && state.freeList.resource && state.counters.resource &&
		state.drawList.resource && state.args.resource;
}

ParticleRendererDX12::GpuEmitterState* ParticleRendererDX12::AcquireGpuState(uint64_t instanceId, uint32_t capacity)
{
	auto it = gpuStates_.find(instanceId);
	if (it != gpuStates_.end()) {
		if (it->second->capacity == capacity) { return it->second.get(); }
		// 上限を変えた：作り直す（古いほうはまだ GPU が使っているかもしれないので退避）
		retiredGpuStates_.emplace_back(frameCounter_, std::move(it->second));
		gpuStates_.erase(it);
	}

	// 同じ容量で、もう GPU が使っていない資源があれば使い回す
	std::unique_ptr<GpuEmitterState> state;
	for (auto r = retiredGpuStates_.begin(); r != retiredGpuStates_.end(); ++r) {
		if (r->second->capacity == capacity && r->first + kFramesInFlight <= frameCounter_) {
			state = std::move(r->second);
			retiredGpuStates_.erase(r);
			break;
		}
	}
	if (!state) {
		state = std::make_unique<GpuEmitterState>();
		if (!CreateGpuState(*state, capacity)) { return nullptr; }
	}
	state->lastSerial = 0;
	state->needsInit = true;
	state->hasArgs = false;
	state->aliveCount = 0;
	state->particles.state = state->freeList.state = state->counters.state = state->drawList.state =
		state->args.state = D3D12_RESOURCE_STATE_COMMON;
	return gpuStates_.emplace(instanceId, std::move(state)).first->second.get();
}

ParticleRendererDX12::UploadAllocation ParticleRendererDX12::AllocateUpload(size_t sizeInBytes)
{
	GpuFrame& frame = gpuFrames_[frameCounter_ % kFramesInFlight];
	const size_t size = AlignUp(sizeInBytes, kConstantBufferAlignment);
	UploadChunk* chunk = nullptr;
	for (UploadChunk& c : frame.chunks) {
		if (c.used + size <= c.size) {
			chunk = &c;
			break;
		}
	}
	if (!chunk) {
		// 足りなければ置き場を足す（すでに渡したアドレスを壊さないよう、作り直さずに追加する）
		UploadChunk c;
		c.size = (std::max)(kMinUploadChunkSize, size);
		if (!frame.chunks.empty()) { c.size = (std::max)(c.size, frame.chunks.back().size * 2); }
		c.resource = CreateUploadBuffer(c.size);
		if (!c.resource) { return {}; }
		c.resource->Map(0, nullptr, reinterpret_cast<void**>(&c.mapped));
		frame.chunks.push_back(std::move(c));
		chunk = &frame.chunks.back();
	}
	UploadAllocation a;
	a.cpu = chunk->mapped + chunk->used;
	a.gpu = chunk->resource->GetGPUVirtualAddress() + chunk->used;
	chunk->used += size;
	return a;
}

void ParticleRendererDX12::Transition(ID3D12GraphicsCommandList* cmd, GpuBuffer& buffer, D3D12_RESOURCE_STATES state)
{
	if (buffer.state == state) { return; }
	D3D12_RESOURCE_BARRIER barrier{};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Transition.pResource = buffer.resource.Get();
	barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
	barrier.Transition.StateBefore = buffer.state;
	barrier.Transition.StateAfter = state;
	cmd->ResourceBarrier(1, &barrier);
	buffer.state = state;
}

// ===============================================
// 毎フレーム：Prepare
// ===============================================
void ParticleRendererDX12::BeginGpuFrame()
{
	gpuWorks_.clear();
	// 定数・頂点の置き場は帯（トレイル）でも使うので、GPU シミュレーションが使えなくても進める
	++frameCounter_;
	GpuFrame& frame = gpuFrames_[frameCounter_ % kFramesInFlight];

	// kFramesInFlight フレーム前の置き場はもう GPU が使い終わっている
	for (UploadChunk& c : frame.chunks) { c.used = 0; }
	if (!gpuValid_) { return; }

	// 生きている粒の数を受け取る
	if (frame.readback && !frame.readbackIds.empty()) {
		const D3D12_RANGE range{ 0, frame.readbackIds.size() * kCounterBufferSize };
		void* mapped = nullptr;
		if (SUCCEEDED(frame.readback->Map(0, &range, &mapped))) {
			const uint8_t* data = static_cast<const uint8_t*>(mapped);
			for (size_t i = 0; i < frame.readbackIds.size(); ++i) {
				auto it = gpuStates_.find(frame.readbackIds[i]);
				if (it == gpuStates_.end()) { continue; }
				uint32_t drawCount = 0;
				std::memcpy(&drawCount, data + i * kCounterBufferSize + kDrawCountOffset, sizeof(drawCount));
				it->second->aliveCount = (std::min)(drawCount, it->second->capacity);
			}
			const D3D12_RANGE noWrite{ 0, 0 };
			frame.readback->Unmap(0, &noWrite);
		}
	}
	frame.readbackIds.clear();

	// コマンドリストを実行し終えたバッファは COMMON に戻っている
	for (auto& [id, state] : gpuStates_) {
		state->particles.state = state->freeList.state = state->counters.state = state->drawList.state =
			state->args.state = D3D12_RESOURCE_STATE_COMMON;
	}
}

void ParticleRendererDX12::PrepareGpuEmitter(const EmitterInstance& emitter, const CameraParams& camera, const Mat4& billboard)
{
	const EmitterAsset* asset = emitter.GetAsset();
	if (!asset) { return; }
	if (!gpuValid_) {
		if (!gpuUnavailableLogged_) {
			gfx_.Log("[jparticle] GPU emitter '" + asset->name + "' cannot be simulated (GPU simulation unavailable)");
			gpuUnavailableLogged_ = true;
		}
		return;
	}
	const MeshBuffer* mesh = GetMesh(asset->emitterSettings);
	if (!mesh) { return; }

	const uint32_t capacity = std::clamp(asset->emitterSettings.gpuMaxParticles,
		EmitterSettingsModule::kMinGpuMaxParticles, EmitterSettingsModule::kMaxGpuMaxParticles);
	GpuEmitterState* state = AcquireGpuState(emitter.GetInstanceId(), capacity);
	if (!state) { return; }
	state->lastUsedFrame = frameCounter_;

	GpuWork work;
	work.instanceId = emitter.GetInstanceId();
	work.state = state;
	work.visible = emitter.IsVisible();
	work.blendMode = asset->emitterSettings.blendMode;
	work.mesh = mesh;
	work.texture = GetTexture(asset->emitterSettings.textureFilePath.empty()
		? desc_.defaultTexturePath : asset->emitterSettings.textureFilePath);

	// ----- 計算：まだ処理していない更新を順に -----
	const SimConstants base = MakeBaseConstants(*asset, capacity, mesh->vertexCount, emitter.GetGpuSeed());
	D3D12_GPU_VIRTUAL_ADDRESS lastConstants = 0;
	bool needsInit = state->needsInit;
	for (const GpuStep& step : emitter.GetGpuSteps()) {
		if (step.serial <= state->lastSerial) { continue; }
		state->lastSerial = step.serial;

		SimConstants c = base;
		ApplyStep(c, *asset, step);
		const size_t chunkCount = (std::max)(size_t{ 1 }, (step.spawns.size() + kSpawnsPerDispatch - 1) / kSpawnsPerDispatch);
		for (size_t chunk = 0; chunk < chunkCount; ++chunk) {
			SimConstants e = c;
			e.counts.z = MixSeed(emitter.GetGpuSeed(), step.serial, static_cast<uint32_t>(chunk));
			uint32_t spawnTotal = 0;
			uint32_t* counts[kSpawnsPerDispatch] = { &e.spawnCounts.x, &e.spawnCounts.y, &e.spawnCounts.z, &e.spawnCounts.w };
			for (size_t k = 0; k < kSpawnsPerDispatch; ++k) {
				const size_t index = chunk * kSpawnsPerDispatch + k;
				if (index >= step.spawns.size()) { break; }
				const GpuSpawn& spawn = step.spawns[index];
				// 容量を超える数は出せないので、ディスパッチを無駄に大きくしない
				*counts[k] = (std::min)(spawn.count, capacity);
				Vec3 from = spawn.from;
				Vec3 to = spawn.to;
				// 回転にもついていくローカル空間：計算シェーダーは「点 - エミッタ位置」をそのまま使うので、
				// エミッタの回転を含まない座標になるよう先に逆回転しておく（CPU の MakeParticle と同じ）
				if (RotatesInLocalSpace(asset->emitterSpawn)) {
					const Vec3& center = step.transform.translate;
					from = center + InverseRotateEuler(from - center, step.transform.rotate);
					to = center + InverseRotateEuler(to - center, step.transform.rotate);
				}
				e.spawnFrom[k] = ToVec4(from);
				e.spawnTo[k] = ToVec4(to);
				spawnTotal += *counts[k];
			}

			const UploadAllocation a = AllocateUpload(sizeof(SimConstants));
			if (!a.cpu) { return; }
			std::memcpy(a.cpu, &e, sizeof(SimConstants));
			if (needsInit || (step.reset && chunk == 0)) {
				work.dispatches.push_back({ kModeInit, capacity, a.gpu });
				needsInit = false;
			}
			// 発生は 1 スレッドで描く数を 0 に戻すので、0 個でも必ず 1 グループ回す
			work.dispatches.push_back({ kModeEmit, (std::max)(spawnTotal, 1u), a.gpu });
			lastConstants = a.gpu;
		}
		work.dispatches.push_back({ kModeUpdate, capacity, lastConstants });
	}
	if (!work.dispatches.empty()) {
		work.dispatches.push_back({ kModeArgs, 1, lastConstants });
		state->needsInit = false;
	}

	// ----- 描画の定数 -----
	if (work.visible) {
		const UploadAllocation a = AllocateUpload(sizeof(DrawConstants));
		if (!a.cpu) { return; }
		DrawConstants d{};
		d.viewProjection = camera.viewProjection;
		d.billboard = billboard;
		d.emitterOffset = asset->emitterSpawn.useLocalSpace ? ToVec4(emitter.GetTransform().translate) : Vec4{};
		uint32_t flags = 0;
		if (asset->render.useBillboard) { flags |= kDrawBillboard; }
		if (asset->render.flipY) { flags |= kDrawFlipY; }
		if (desc_.applyLifetimeFade) { flags |= kDrawFade; }
		if (AlignsToEmitter(*asset)) { flags |= kDrawAlignToEmitter; }
		if (RotatesInLocalSpace(asset->emitterSpawn)) { flags |= kDrawRotateLocal; }
		d.emitterRotation = MakeAffine({ 1.0f, 1.0f, 1.0f }, emitter.GetTransform().rotate, {});
		d.flags.x = flags;
		std::memcpy(a.cpu, &d, sizeof(DrawConstants));
		work.drawConstants = a.gpu;
	}
	gpuWorks_.push_back(std::move(work));
}

void ParticleRendererDX12::EndGpuFrame()
{
	if (!gpuValid_) { return; }

	// 今フレームに出てこなかったエミッタの資源は退避（GPU が使い終わってから使い回す）
	for (auto it = gpuStates_.begin(); it != gpuStates_.end();) {
		if (it->second->lastUsedFrame != frameCounter_) {
			retiredGpuStates_.emplace_back(frameCounter_, std::move(it->second));
			it = gpuStates_.erase(it);
		}
		else {
			++it;
		}
	}
	// 古いものから捨てる
	std::erase_if(retiredGpuStates_, [this](const auto& r) { return r.first + kRetiredKeepFrames < frameCounter_; });
	while (retiredGpuStates_.size() > kMaxRetiredStates &&
		retiredGpuStates_.front().first + kFramesInFlight <= frameCounter_) {
		retiredGpuStates_.erase(retiredGpuStates_.begin());
	}

	gpuParticleCount_ = 0;
	for (const auto& [id, state] : gpuStates_) { gpuParticleCount_ += state->aliveCount; }
}

// ===============================================
// 毎フレーム：Draw
// ===============================================
void ParticleRendererDX12::DrawGpu(ID3D12GraphicsCommandList* cmd)
{
	if (!gpuValid_ || gpuWorks_.empty()) { return; }
	debugReadbackReady_ = false;

	// ----- 計算 -----
	GpuFrame& frame = gpuFrames_[frameCounter_ % kFramesInFlight];

	// 読み戻し先は、コピーを記録する前に今フレームの数だけ用意しておく。
	// 途中で作り直すと、記録済みのコピーが解放されたバッファを指して GPU が落ちる（デバイス消失）。
	// 作り直す古いバッファは kFramesInFlight フレーム前のもので、GPU は使い終わっている
	const size_t readbackNeeded = static_cast<size_t>(std::count_if(gpuWorks_.begin(), gpuWorks_.end(),
		[](const GpuWork& w) { return !w.dispatches.empty(); }));
	if (readbackNeeded > frame.readbackSlots) {
		const size_t slots = (std::max)(readbackNeeded, frame.readbackSlots * 2);
		frame.readback = CreateReadbackBuffer(slots * kCounterBufferSize);
		frame.readbackSlots = frame.readback ? slots : 0;
	}

	bool computeBound = false;
	for (GpuWork& work : gpuWorks_) {
		if (work.dispatches.empty()) { continue; }
		GpuEmitterState& s = *work.state;
		if (!computeBound) {
			cmd->SetComputeRootSignature(computeRootSignature_.Get());
			cmd->SetPipelineState(computePipeline_.Get());
			computeBound = true;
		}
		Transition(cmd, s.particles, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		Transition(cmd, s.freeList, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		Transition(cmd, s.counters, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		Transition(cmd, s.drawList, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		Transition(cmd, s.args, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		cmd->SetComputeRootUnorderedAccessView(kComputeRootParticles, s.particles.resource->GetGPUVirtualAddress());
		cmd->SetComputeRootUnorderedAccessView(kComputeRootFreeList, s.freeList.resource->GetGPUVirtualAddress());
		cmd->SetComputeRootUnorderedAccessView(kComputeRootCounters, s.counters.resource->GetGPUVirtualAddress());
		cmd->SetComputeRootUnorderedAccessView(kComputeRootDrawList, s.drawList.resource->GetGPUVirtualAddress());
		cmd->SetComputeRootUnorderedAccessView(kComputeRootArgs, s.args.resource->GetGPUVirtualAddress());

		D3D12_RESOURCE_BARRIER uavBarrier{};
		uavBarrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
		uavBarrier.UAV.pResource = nullptr; // 前のディスパッチの書き込みを全部待つ
		for (const GpuDispatch& d : work.dispatches) {
			cmd->SetComputeRootConstantBufferView(kComputeRootSim, d.constants);
			cmd->SetComputeRoot32BitConstant(kComputeRootMode, d.mode, 0);
			cmd->Dispatch(DivideRoundUp(d.threads, kSimThreadGroupSize), 1, 1);
			cmd->ResourceBarrier(1, &uavBarrier);
		}
		s.hasArgs = true;

		// 生きている粒の数を読み戻す（数フレーム後の BeginGpuFrame で受け取る）
		const size_t slot = frame.readbackIds.size();
		if (frame.readback && slot < frame.readbackSlots) {
			Transition(cmd, s.counters, D3D12_RESOURCE_STATE_COPY_SOURCE);
			cmd->CopyBufferRegion(frame.readback.Get(), slot * kCounterBufferSize, s.counters.resource.Get(), 0, kCounterBufferSize);
			frame.readbackIds.push_back(work.instanceId);
		}
	}

	// デバッグ用：粒を丸ごと読み戻す
	if (gpuReadbackRequest_ != 0) {
		auto it = gpuStates_.find(gpuReadbackRequest_);
		if (it != gpuStates_.end() && it->second->hasArgs) {
			GpuEmitterState& s = *it->second;
			if (!debugReadback_ || debugReadbackCapacity_ < s.capacity) {
				debugReadback_ = CreateReadbackBuffer(static_cast<size_t>(s.capacity) * kGpuParticleSize);
				debugReadbackCapacity_ = debugReadback_ ? s.capacity : 0;
			}
			if (debugReadback_) {
				Transition(cmd, s.particles, D3D12_RESOURCE_STATE_COPY_SOURCE);
				cmd->CopyBufferRegion(debugReadback_.Get(), 0, s.particles.resource.Get(), 0,
					static_cast<size_t>(s.capacity) * kGpuParticleSize);
				debugReadbackCapacity_ = s.capacity;
				debugReadbackReady_ = true;
			}
		}
		gpuReadbackRequest_ = 0;
	}

	// ----- 描画 -----
	bool drawBound = false;
	for (GpuWork& work : gpuWorks_) {
		GpuEmitterState& s = *work.state;
		if (!work.visible || !s.hasArgs || work.drawConstants == 0 || work.texture.ptr == 0) { continue; }
		const MeshBuffer* mesh = work.mesh;
		if (!mesh) { continue; }

		Transition(cmd, s.particles, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		Transition(cmd, s.drawList, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		Transition(cmd, s.args, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
		if (!drawBound) {
			cmd->SetGraphicsRootSignature(gpuDrawRootSignature_.Get());
			cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
			cmd->SetGraphicsRootConstantBufferView(kGpuDrawRootMaterial, materialBuffer_->GetGPUVirtualAddress());
			drawBound = true;
		}
		cmd->SetPipelineState(SelectPipeline(gpuDrawPipelines_, work.blendMode));
		cmd->IASetVertexBuffers(0, 1, &mesh->view);
		cmd->SetGraphicsRootConstantBufferView(kGpuDrawRootDraw, work.drawConstants);
		cmd->SetGraphicsRootShaderResourceView(kGpuDrawRootParticles, s.particles.resource->GetGPUVirtualAddress());
		cmd->SetGraphicsRootShaderResourceView(kGpuDrawRootDrawList, s.drawList.resource->GetGPUVirtualAddress());
		cmd->SetGraphicsRootDescriptorTable(kGpuDrawRootTexture, work.texture);
		cmd->ExecuteIndirect(drawCommandSignature_.Get(), 1, s.args.resource.Get(), 0, nullptr, 0);
	}
}

bool ParticleRendererDX12::GetGpuReadback(std::vector<GpuParticleSnapshot>& out)
{
	out.clear();
	if (!debugReadbackReady_ || !debugReadback_) { return false; }
	const size_t bytes = static_cast<size_t>(debugReadbackCapacity_) * kGpuParticleSize;
	const D3D12_RANGE range{ 0, bytes };
	void* mapped = nullptr;
	if (FAILED(debugReadback_->Map(0, &range, &mapped))) {
		return false;
	}
	const GpuParticle* particles = static_cast<const GpuParticle*>(mapped);
	constexpr float kAliveThreshold = 0.5f;
	for (uint32_t i = 0; i < debugReadbackCapacity_; ++i) {
		const GpuParticle& p = particles[i];
		if (p.alive < kAliveThreshold) { continue; }
		GpuParticleSnapshot snapshot;
		snapshot.position = p.position;
		snapshot.velocity = p.velocity;
		snapshot.scale = p.scale;
		snapshot.color = p.color;
		snapshot.life = p.life;
		snapshot.maxLife = p.maxLife;
		out.push_back(snapshot);
	}
	const D3D12_RANGE noWrite{ 0, 0 };
	debugReadback_->Unmap(0, &noWrite);
	return true;
}

} // namespace jparticle::dx12
