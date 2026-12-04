// 単体エディタのグリッド（線分）ピクセルシェーダー
struct VSOutput
{
    float4 position : SV_POSITION;
    float4 color : COLOR0;
};

float4 main(VSOutput input) : SV_TARGET0
{
    return input.color;
}
