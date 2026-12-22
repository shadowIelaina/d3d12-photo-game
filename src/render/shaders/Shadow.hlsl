// =============================================================================
// Shadow.hlsl —— 阴影 pass（只写深度，无像素着色器）
// 与主 pass 共用 gWorld / gShadowViewProj / ApplySway，
// 保证飘带的摆动在深度图里和主画面完全一致（否则影子会"脱节"）。
// =============================================================================

#include "Common.hlsli"

struct VSInput
{
    float3 position : POSITION;
    float3 normal : NORMAL;
    float4 tangent : TANGENT;
    float2 uv : TEXCOORD0;
    float3 color : COLOR;
    float2 sway : TEXCOORD1;
};

float4 VSMain(VSInput input) : SV_POSITION
{
    float3 worldPos = mul(float4(input.position, 1.0), gWorld).xyz;
    worldPos = ApplySway(worldPos, input.sway, gIblParams.w);
    return mul(float4(worldPos, 1.0), gShadowViewProj);
}
