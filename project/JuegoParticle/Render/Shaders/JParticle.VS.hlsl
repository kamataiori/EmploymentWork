// ===============================================
// JuegoParticle 頂点シェーダー（インスタンシング）
// 旧 Resources/shaders/Particle.VS.hlsl と同じ処理。#include を使わない単体ファイル
// ===============================================

// 行列は C++ 側で行優先（行ベクトル規約）のまま詰めている。
// ホストのコンパイルオプション（-Zpr の有無）に依存しないよう row_major を明示する
struct ParticleForGPU
{
    row_major float4x4 WVP;
    row_major float4x4 World;
    float4 color;
    float flipY;     // 0.5 より大きければ UV の V を反転
    float3 padding;
};

StructuredBuffer<ParticleForGPU> gParticle : register(t0);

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

VertexShaderOutput main(VertexShaderInput input, uint instanceId : SV_InstanceID)
{
    ParticleForGPU particle = gParticle[instanceId];

    VertexShaderOutput output;
    output.position = mul(input.position, particle.WVP);
    output.texcoord = input.texcoord;
    if (particle.flipY > 0.5f)
    {
        output.texcoord.y = 1.0f - output.texcoord.y;
    }
    output.normal = normalize(mul(input.normal, (float3x3) particle.World));
    output.color = particle.color;
    return output;
}
