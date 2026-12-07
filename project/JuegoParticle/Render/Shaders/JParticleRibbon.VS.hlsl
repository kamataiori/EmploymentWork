// ===============================================
// JuegoParticle 頂点シェーダー（帯でつなぐ・トレイル）
// 頂点は CPU（ParticleRendererDX12Ribbon.cpp）がワールド座標で作る。
// ピクセルシェーダーは JParticle.PS.hlsl をそのまま使う。#include を使わない単体ファイル
// ===============================================

struct RibbonConstants
{
    row_major float4x4 viewProjection;
};

ConstantBuffer<RibbonConstants> gRibbon : register(b1);

struct VertexShaderInput
{
    float4 position : POSITION0;
    float2 texcoord : TEXCOORD0;
    float4 color : COLOR0;
};

struct VertexShaderOutput
{
    float4 position : SV_POSITION;
    float2 texcoord : TEXCOORD0;
    float3 normal : NORMAL0;
    float4 color : COLOR0;
};

VertexShaderOutput main(VertexShaderInput input)
{
    VertexShaderOutput output;
    output.position = mul(float4(input.position.xyz, 1.0f), gRibbon.viewProjection);
    output.texcoord = input.texcoord;
    output.normal = float3(0.0f, 0.0f, 1.0f);
    output.color = input.color;
    return output;
}
