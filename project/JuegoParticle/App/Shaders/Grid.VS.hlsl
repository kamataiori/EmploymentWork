// 単体エディタのグリッド（線分）頂点シェーダー
cbuffer Camera : register(b0)
{
    row_major float4x4 gViewProjection;
};

struct VSInput
{
    float3 position : POSITION0;
    float4 color : COLOR0;
};

struct VSOutput
{
    float4 position : SV_POSITION;
    float4 color : COLOR0;
};

VSOutput main(VSInput input)
{
    VSOutput output;
    output.position = mul(float4(input.position, 1.0f), gViewProjection);
    output.color = input.color;
    return output;
}
