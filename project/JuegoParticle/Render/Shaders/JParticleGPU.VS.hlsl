// ===============================================
// JuegoParticle 頂点シェーダー（GPU で計算した粒を描く）
// JParticleSim.CS.hlsl が書いた粒のバッファと「生きている粒の番号リスト」を読み、
// CPU 版（ParticleRendererDX12::Prepare）と同じ式で行列を作る：world = S * Billboard * R * T
// ピクセルシェーダーは JParticle.PS.hlsl をそのまま使う。#include を使わない単体ファイル
// ===============================================

struct Particle
{
    float3 position;
    float life;
    float3 velocity;
    float maxLife;
    float3 rotation;
    float alive;
    float3 rotationSpeed;
    float padding0;
    float3 scale;
    float padding1;
    float3 scaleSpeed;
    float padding2;
    float3 initialScale;
    float padding3;
    float4 initialColor;
    float4 color;
};

// flags のビット（C++ 側 GpuDrawFlag と同じ）
#define D_BILLBOARD (1u << 0)
#define D_FLIP_Y    (1u << 1)
#define D_FADE      (1u << 2)
#define D_ALIGN     (1u << 3) // エミッタの向きに合わせる（粒の回転のあとにエミッタの回転）
#define D_ROTATE_LOCAL (1u << 4) // ローカル空間の粒の位置をエミッタの回転で回す

struct DrawConstants
{
    row_major float4x4 viewProjection;
    row_major float4x4 billboard; // カメラの回転（平行移動なし）
    row_major float4x4 emitterRotation;
    float4 emitterOffset;         // ローカル空間のときのエミッタ位置
    uint4 flags;
};

ConstantBuffer<DrawConstants> gDraw : register(b1);
StructuredBuffer<Particle> gParticles : register(t0);
StructuredBuffer<uint> gDrawList : register(t1);

struct VertexShaderInput
{
    float4 position : POSITION0;
    float2 texcoord : TEXCOORD0;
    float3 normal : NORMAL0;
};

struct VertexShaderOutput
{
    float4 position : SV_POSITION;
    float2 texcoord : TEXCOORD0;
    float3 normal : NORMAL0;
    float4 color : COLOR0;
};

// RenderMath.h の MakeRotateX/Y/Z と同じ符号（行ベクトル規約）
float3x3 RotateX(float a)
{
    float c = cos(a);
    float s = sin(a);
    return float3x3(1, 0, 0, 0, c, s, 0, -s, c);
}

float3x3 RotateY(float a)
{
    float c = cos(a);
    float s = sin(a);
    return float3x3(c, 0, -s, 0, 1, 0, s, 0, c);
}

float3x3 RotateZ(float a)
{
    float c = cos(a);
    float s = sin(a);
    return float3x3(c, s, 0, -s, c, 0, 0, 0, 1);
}

VertexShaderOutput main(VertexShaderInput input, uint instanceId : SV_InstanceID)
{
    Particle p = gParticles[gDrawList[instanceId]];
    uint flags = gDraw.flags.x;

    // S * Billboard * R（ビルボード時は Z 回転のみ）
    float3 local = input.position.xyz * p.scale;
    float3 normal = input.normal;
    if ((flags & D_BILLBOARD) != 0)
    {
        float3x3 billboard = (float3x3) gDraw.billboard;
        float3x3 r = mul(billboard, RotateZ(p.rotation.z));
        local = mul(local, r);
        normal = mul(normal, r);
    }
    else
    {
        float3x3 r = mul(RotateZ(p.rotation.z), mul(RotateY(p.rotation.y), RotateX(p.rotation.x)));
        if ((flags & D_ALIGN) != 0)
        {
            r = mul(r, (float3x3) gDraw.emitterRotation);
        }
        local = mul(local, r);
        normal = mul(normal, r);
    }
    float3 position = p.position;
    if ((flags & D_ROTATE_LOCAL) != 0)
    {
        position = mul(position, (float3x3) gDraw.emitterRotation);
    }
    float3 worldPosition = local + position + gDraw.emitterOffset.xyz;

    VertexShaderOutput output;
    output.position = mul(float4(worldPosition, 1.0f), gDraw.viewProjection);
    output.texcoord = input.texcoord;
    if ((flags & D_FLIP_Y) != 0)
    {
        output.texcoord.y = 1.0f - output.texcoord.y;
    }
    output.normal = normalize(normal);

    float4 color = p.color;
    if ((flags & D_FADE) != 0)
    {
        float age = p.maxLife > 0.0f ? saturate(p.life / p.maxLife) : 1.0f;
        color.w = max(0.0f, color.w * (1.0f - age));
    }
    output.color = color;
    return output;
}
