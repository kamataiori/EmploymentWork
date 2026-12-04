// ===============================================
// JuegoParticle ピクセルシェーダー
// 旧 Resources/shaders/Particle.PS.hlsl と同じ処理（未使用のライト定義は削除）
// ===============================================

struct VertexShaderOutput
{
    float4 position : SV_POSITION;
    float2 texcoord : TEXCOORD0;
    float3 normal : NORMAL0;
    float4 color : COLOR0;
};

struct Material
{
    float4 color;
    int enableLighting; // 未使用（レイアウト互換のため残す）
    row_major float4x4 uvTransform; // -Zpr の有無に依存しないよう明示
};

ConstantBuffer<Material> gMaterial : register(b0);
Texture2D<float4> gTexture : register(t0);
SamplerState gSampler : register(s0);

struct PixelShaderOutput
{
    float4 color : SV_TARGET0;
};

PixelShaderOutput main(VertexShaderOutput input)
{
    PixelShaderOutput output;
    float4 transformedUV = mul(float4(input.texcoord, 0.0f, 1.0f), gMaterial.uvTransform);
    float4 textureColor = gTexture.Sample(gSampler, transformedUV.xy);
    output.color = gMaterial.color * textureColor * input.color;

    // 完全に透明なピクセルは捨てる
    if (output.color.a == 0.0f)
    {
        discard;
    }
    return output;
}
