// =============================================================================
// Scene.hlsl —— 灰盒 / 提灯者共用着色器
// 顶点着色器根据顶点属性 sway 做轻微摆动（零骨骼程序化动画），
// 片元着色器做方向光 + 自发光 + 边缘光 + 距离雾。
// 常量布局必须与 src/render/d3d12/D3D12Common.h 保持一致。
// =============================================================================

cbuffer FrameCB : register(b0)
{
    row_major float4x4 gViewProj;   // 观察 * 投影
    float4 gCameraPos;              // xyz = 相机世界坐标
    float4 gLightDir;               // xyz = 方向光传播方向
    float4 gTime;                   // x = 时间（冻结时不变），y = 是否冻结
    float4 gSkyColor;               // rgb = 天空/雾颜色
    float4 gLightColor;             // rgb = 方向光颜色
};

cbuffer ObjectCB : register(b1)
{
    row_major float4x4 gWorld;      // 世界矩阵
    float4 gBaseColor;              // 基础色（与顶点色相乘）
    float4 gParams;                 // x = 自发光强度
};

struct VSInput
{
    float3 position : POSITION;
    float3 normal   : NORMAL;
    float3 color    : COLOR;
    float2 sway     : TEXCOORD0;    // x = 摆动权重，y = 相位
};

struct VSOutput
{
    float4 clip     : SV_POSITION;
    float3 worldPos : TEXCOORD0;
    float3 normal   : TEXCOORD1;
    float3 color    : TEXCOORD2;
};

VSOutput VSMain(VSInput input)
{
    VSOutput output;

    // 轻微摆动：权重来自建模阶段，飘带尖最大、身体几乎不动
    float3 position = input.position;
    float sway = input.sway.x;
    float phase = input.sway.y;
    float t = gTime.x;
    position.x += sin(t * 1.7 + phase * 6.283 + input.position.y * 2.0) * sway * 0.11;
    position.z += cos(t * 1.3 + phase * 5.1 + input.position.y * 1.7) * sway * 0.08;

    float4 world = mul(float4(position, 1.0), gWorld);
    output.worldPos = world.xyz;
    output.clip = mul(world, gViewProj);
    output.normal = mul(input.normal, (float3x3)gWorld);
    output.color = input.color * gBaseColor.rgb;
    return output;
}

float4 PSMain(VSOutput input) : SV_TARGET
{
    float3 normal = normalize(input.normal);
    float3 lightDir = normalize(-gLightDir.xyz);
    float3 viewDir = normalize(gCameraPos.xyz - input.worldPos);

    float ndl = saturate(dot(normal, lightDir));
    float3 ambient = gSkyColor.rgb * 1.35 + 0.08;
    float3 color = input.color * (ambient + gLightColor.rgb * ndl * 1.15);

    // 边缘光让灰盒轮廓在暗背景里也能看清
    float rim = pow(1.0 - saturate(dot(normal, viewDir)), 3.0);
    color += gBaseColor.rgb * rim * 0.22;

    // 自发光（提灯核心、光圈）
    color += gBaseColor.rgb * gParams.x;

    // 距离雾，给灰盒一点纵深
    float distanceToCamera = distance(gCameraPos.xyz, input.worldPos);
    float fog = saturate((distanceToCamera - 12.0) / 55.0);
    color = lerp(color, gSkyColor.rgb, fog * fog * 0.85);

    return float4(color, 1.0);
}
