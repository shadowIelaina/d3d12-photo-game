// =============================================================================
// Pbr.hlsl —— 主 pass（不透明 / 透明）与天空盒
// 入口：
//   VSMain / PSSky       天空（全屏三角形，按 NDC 反算方向采样 envCube）
//   VSFullscreen         只为天空/后处理复用：这里给天空用 VSSky
//   VSMain / PSOpaque    不透明 PBR（PSTransparent 为预乘 alpha 版本）
//   VSTransparent 与 VSMain 相同，用 #define 区分不合适，直接复用 VSMain
// 双面材质通过 PSO 的剔除模式区分，并由编译器宏 TWO_SIDED 打开背面法线翻转。
// =============================================================================

#include "Common.hlsli"

Texture2D<float4> gBaseColorTex : register(t0);
Texture2D<float4> gNormalTex : register(t1);
Texture2D<float4> gOrmTex : register(t2);
Texture2D<float4> gEmissiveTex : register(t3);
Texture2D<float> gShadowMap : register(t4);
TextureCube<float4> gIrradiance : register(t5);
TextureCube<float4> gPrefilter : register(t6);
TextureCube<float4> gEnvCube : register(t7);

SamplerState gSamWrap : register(s0);
SamplerState gSamClamp : register(s1);
SamplerComparisonState gSamShadow : register(s2);

struct VSInput
{
    float3 position : POSITION;
    float3 normal : NORMAL;
    float4 tangent : TANGENT;    // xyz + w 手性
    float2 uv : TEXCOORD0;
    float3 color : COLOR;
    float2 sway : TEXCOORD1;     // x 权重, y 相位（程序化角色的零骨骼摆动）
};

struct VSOutput
{
    float4 clip : SV_POSITION;
    float3 worldPos : POSITION0;
    float3 normal : NORMAL;
    float4 tangent : TANGENT;
    float2 uv : TEXCOORD0;
    float3 color : COLOR;
    float sway : TEXCOORD1;
};

// ---------------- 顶点摆动（P2：双频 + 振幅随权重衰减，实现见 Common.hlsli） ----------------
VSOutput VSMain(VSInput input)
{
    VSOutput output;

    float3 localPos = input.position;
    float3 worldPos = mul(float4(localPos, 1.0), gWorld).xyz;
    worldPos = ApplySway(worldPos, input.sway, gIblParams.w);

    output.worldPos = worldPos;
    output.clip = mul(float4(worldPos, 1.0), gViewProj);
    // 只支持旋转 + 平移 + 等比缩放（场景与角色都满足）
    output.normal = SafeNormalize(mul(float4(input.normal, 0.0), gWorld).xyz,
                                  float3(0.0, 1.0, 0.0));
    output.tangent = float4(SafeNormalize(mul(float4(input.tangent.xyz, 0.0), gWorld).xyz,
                                           float3(1.0, 0.0, 0.0)),
                            input.tangent.w);
    output.uv = input.uv;
    output.color = input.color;
    output.sway = input.sway.x;
    return output;
}

// ---------------- 天空：全屏三角形 ----------------
struct SkyOutput
{
    float4 clip : SV_POSITION;
    float2 uv : TEXCOORD0;
};

SkyOutput VSSky(uint vertexId : SV_VertexID)
{
    // 一个覆盖全屏的大三角形：(-1,-1) (3,-1) (-1,3)
    float2 uv = float2((vertexId << 1) & 2, vertexId & 2);
    SkyOutput output;
    output.clip = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 1.0, 1.0);
    output.uv = uv;
    return output;
}

float4 PSSky(SkyOutput input) : SV_TARGET
{
    float2 ndc = float2(input.uv.x * 2.0 - 1.0, 1.0 - input.uv.y * 2.0);
    float tanHalfY = gCameraForward.w;
    // aspect = 宽/高 = (1/屏幕宽 的倒数)/(1/屏幕高 的倒数) = gScreenParams.y / gScreenParams.x
    float aspect = gScreenParams.y / max(gScreenParams.x, 1e-6);
    float3 dir = SafeNormalize(gCameraForward.xyz + gCameraRight.xyz * ndc.x * tanHalfY * aspect +
                                   gCameraUp.xyz * ndc.y * tanHalfY,
                               gCameraForward.xyz);
    float3 color = gEnvCube.SampleLevel(gSamClamp, dir, 0.0).rgb;
    // 朝下的方向压暗一点，避免天空盒在地平线以下过于抢眼
    color *= lerp(0.55, 1.0, saturate(dir.y * 2.0 + 0.5));
    return float4(color, 1.0);
}

// ---------------- 阴影（3×3 PCF） ----------------
float SampleShadow(float3 worldPos, float3 N, float NoL)
{
    if (gShadowParams.z < 0.5)
    {
        return 1.0;
    }
    float3 offsetPos = worldPos + N * gShadowParams.y * (2.0 - NoL);
    float4 sp = mul(float4(offsetPos, 1.0), gShadowViewProj);
    if (sp.w <= 0.0)
    {
        return 1.0;
    }
    float2 uv = sp.xy / sp.w;
    if (any(uv < 0.0) || any(uv > 1.0))
    {
        return 1.0;
    }
    float z = sp.z / sp.w - 0.0015;
    float2 texel = gShadowParams.xx;
    float sum = 0.0;
    [unroll] for (int y = -1; y <= 1; ++y)
    {
        [unroll] for (int x = -1; x <= 1; ++x)
        {
            sum += gShadowMap.SampleCmpLevelZero(gSamShadow, uv + float2(x, y) * texel, z);
        }
    }
    return sum / 9.0;
}

// ---------------- PBR 主函数 ----------------
struct Surface
{
    float3 albedo;
    float3 normal;
    float3 emissive;
    float metallic;
    float roughness;
    float alpha;
};

Surface BuildSurface(VSOutput input, bool isFrontFace)
{
    Surface s;
    const uint flags = (uint)gMaterial.w;

    float4 baseSample = float4(1.0, 1.0, 1.0, 1.0);
    if ((flags & MAT_BASECOLOR_TEX) != 0)
    {
        baseSample = gBaseColorTex.Sample(gSamWrap, input.uv);
    }
    // 顶点色 × gBaseColor（都是线性值）
    s.albedo = baseSample.rgb * gBaseColor.rgb * input.color;
    s.alpha = baseSample.a * gBaseColor.a;

    s.metallic = saturate(gMaterial.x);
    s.roughness = saturate(gMaterial.y);
    if ((flags & MAT_ORM_TEX) != 0)
    {
        float3 orm = gOrmTex.Sample(gSamWrap, input.uv).rgb;
        s.roughness = saturate(s.roughness * orm.g);
        s.metallic = saturate(s.metallic * orm.b);
    }
    s.roughness = clamp(s.roughness, 0.04, 1.0);

    s.emissive = float3(0.0, 0.0, 0.0);
    if ((flags & MAT_EMISSIVE_TEX) != 0)
    {
        s.emissive = gEmissiveTex.Sample(gSamWrap, input.uv).rgb * gMaterial.z;
    }
    else
    {
        s.emissive = s.albedo * gMaterial.z;
    }

    // 几何法线 + 切线空间法线贴图（GL → D3D：先翻 y 再重建 z）
    float3 N = normalize(input.normal);
    if ((flags & MAT_NORMAL_TEX) != 0)
    {
        float2 xy = gNormalTex.Sample(gSamWrap, input.uv).xy * 2.0 - 1.0;
        xy.y = -xy.y;
        float z = sqrt(saturate(1.0 - dot(xy, xy)));
        float3 tn = float3(xy, z);
        float3 T = SafeNormalize(input.tangent.xyz - N * dot(N, input.tangent.xyz),
                                 float3(1.0, 0.0, 0.0));
        float3 B = cross(N, T) * (input.tangent.w < 0.0 ? -1.0 : 1.0);
        N = normalize(T * tn.x + B * tn.y + N * tn.z);
    }
#ifdef TWO_SIDED
    if (!isFrontFace)
    {
        N = -N;
    }
#endif
    s.normal = N;
    return s;
}

float3 ShadePbr(Surface s, float3 worldPos, out float outAlpha)
{
    float3 V = SafeNormalize(gCameraPos.xyz - worldPos, float3(0.0, 0.0, 1.0));
    float3 N = s.normal;
    float NoV = saturate(dot(N, V)) + 1e-4;
    float3 L = normalize(-gLightDir.xyz);
    float NoL = saturate(dot(N, L));
    float3 H = normalize(L + V);
    float NoH = saturate(dot(N, H));
    float VoH = saturate(dot(V, H));

    float3 F0 = lerp(float3(0.04, 0.04, 0.04), s.albedo, s.metallic);

    float a = s.roughness * s.roughness;
    float a2 = a * a;
    float denom = NoH * NoH * (a2 - 1.0) + 1.0;
    float D = a2 / (PI * denom * denom);
    float k = (s.roughness + 1.0) * (s.roughness + 1.0) / 8.0;
    float G = (NoL / (NoL * (1.0 - k) + k)) * (NoV / (NoV * (1.0 - k) + k));
    float3 F = F0 + (1.0 - F0) * Pow5(1.0 - VoH);

    float3 specular = (D * G * F) / max(4.0 * NoL * NoV, 1e-4);
    float3 kd = (1.0 - F) * (1.0 - s.metallic);

    float shadow = SampleShadow(worldPos, N, NoL);
    float lightIntensity = gLightDir.w;
    float3 direct = (kd * s.albedo / PI + specular) * gLightColor.rgb * lightIntensity * NoL *
                    lerp(1.0, shadow, saturate(gLightColor.w));

    // IBL：漫反射（irradiance）+ 高光（预过滤 cube + 解析 BRDF）
    float3 irradiance = gIrradiance.SampleLevel(gSamClamp, N, 0.0).rgb;
    float3 diffuseIbl = irradiance * s.albedo * gIblParams.x;
    float3 R = reflect(-V, N);
    float3 prefiltered = gPrefilter.SampleLevel(gSamClamp, R, s.roughness * 6.0).rgb;
    float3 specularIbl = prefiltered * EnvBRDFApprox(F0, s.roughness, NoV) * gIblParams.y;

    float3 color = direct + diffuseIbl * (1.0 - s.metallic) + specularIbl + s.emissive;
    outAlpha = s.alpha;
    return color;
}

// 距离雾 + 高度衰减（夜景用很轻的雾把远处压下去）
float3 ApplyFog(float3 color, float3 worldPos)
{
    float density = gSkyColor.w;
    if (density <= 0.0)
    {
        return color;
    }
    float distanceToCamera = length(worldPos - gCameraPos.xyz);
    float start = gFogParams.x;
    float end = max(gFogParams.y, start + 0.001);
    float fogFactor = saturate((distanceToCamera - start) / (end - start));
    float heightAtten = exp(-max(worldPos.y, 0.0) * max(gFogParams.z, 0.0));
    fogFactor *= density * heightAtten;
    return lerp(color, gSkyColor.rgb, saturate(fogFactor));
}

// 4x4 Bayer 有序抖动阈值（screen-door 淡出用）
static const float kBayer4x4[16] = {
     0.0 / 16.0,  8.0 / 16.0,  2.0 / 16.0, 10.0 / 16.0,
    12.0 / 16.0,  4.0 / 16.0, 14.0 / 16.0,  6.0 / 16.0,
     3.0 / 16.0, 11.0 / 16.0,  1.0 / 16.0,  9.0 / 16.0,
    15.0 / 16.0,  7.0 / 16.0, 13.0 / 16.0,  5.0 / 16.0,
};

float4 PSOpaque(VSOutput input, bool isFrontFace : SV_IsFrontFace) : SV_TARGET
{
    Surface s = BuildSurface(input, isFrontFace);
    float alpha = 1.0;
    float3 color = ShadePbr(s, input.worldPos, alpha);
    color = ApplyFog(color, input.worldPos);
    // v0.3.10 遮挡淡出：alpha = 道具淡出系数（gBaseColor.a）。
    // 走 screen-door 而不是透明混合——不进透明队列、不需要按深度排序，
    // 遮挡物仍然写深度，和普通不透明物件共存，代价只是一个 discard。
    float fadeAlpha = saturate(alpha);
    if (fadeAlpha < 0.999) {
        uint2 pixel = uint2(input.clip.xy);
        uint idx = (pixel.x & 3u) + ((pixel.y & 3u) << 2u);
        if (fadeAlpha <= kBayer4x4[idx]) discard;
    }
    return float4(color, 1.0);
}

// 透明：预乘 alpha（灯笼玻璃），深度只读，进透明队列按距离从远到近
float4 PSTransparent(VSOutput input, bool isFrontFace : SV_IsFrontFace) : SV_TARGET
{
    Surface s = BuildSurface(input, isFrontFace);
    float alpha = 1.0;
    float3 color = ShadePbr(s, input.worldPos, alpha);
    color = ApplyFog(color, input.worldPos);
    float clampedAlpha = saturate(alpha);
    return float4(color * clampedAlpha, clampedAlpha);
}

// =============================================================================
// v0.4.0 香波地群岛：海水与漂浮泡泡
// 两者都复用 RS_Scene（b0 帧常量 + b1 物体常量 + 材质/全局描述符表），
// 只是换一个像素着色器入口，因此不增加根签名与常量布局的复杂度。
// =============================================================================

// 多方向正弦波叠加：返回逐像素法线，crest 输出浪尖高度（0..1）
float3 WaterNormal(float2 p, float t, out float crest)
{
    const float heightScale = max(gMaterial.x, 0.001);
    const float freqScale = max(gMaterial.y, 0.05);
    const float speedScale = max(gMaterial.z, 0.0);

    float2 grad = float2(0.0, 0.0);
    float h = 0.0;
    [unroll] for (int i = 0; i < 5; ++i)
    {
        const float fi = (float)i;
        const float angle = 0.9 + fi * 1.31;
        const float2 dir = float2(cos(angle), sin(angle));
        const float freq = freqScale * (0.55 + 0.42 * fi);
        const float amp = heightScale * (0.50 / (1.0 + 0.9 * fi));
        const float phase = dot(p, dir) * freq + t * speedScale * (1.0 + 0.55 * fi) * sqrt(freq);
        h += amp * sin(phase);
        grad += dir * (amp * freq * cos(phase));
    }
    // 一组交叉细浪，给近处增加"碎光"
    const float2 dir2 = normalize(float2(0.66, -0.75));
    const float freq2 = freqScale * 3.1;
    const float phase2 = dot(p, dir2) * freq2 + t * speedScale * 2.1;
    h += heightScale * 0.09 * sin(phase2);
    grad += dir2 * (heightScale * 0.09 * freq2 * cos(phase2));

    crest = saturate(h / (heightScale + 1e-4) * 0.5 + 0.5);
    return normalize(float3(-grad.x, 1.0, -grad.y));
}

// 海水：菲涅尔天空反射 + 太阳镜面高光 + 岸边泡沫
// 物体常量约定（由 Renderer 填写）：
//   gBaseColor.rgb = 深水色，gBaseColor.w = 泡沫强度
//   gMaterial.x   = 浪高，gMaterial.y = 波数，gMaterial.z = 波速
//   顶点色        = 浅滩色（海面网格整体刷成浅色）
//   gFogParams.w  = 岛半径（0 = 无岛，不画泡沫）
float4 PSWater(VSOutput input) : SV_TARGET
{
    const float t = gIblParams.w;
    const float2 p = input.worldPos.xz;

    float crest = 0.0;
    float3 N = WaterNormal(p, t, crest);
    const float3 toEye = gCameraPos.xyz - input.worldPos;
    const float eyeDistance = length(toEye);
    // 远处把法线收向"平静水面"，避免高频波纹在远景闪烁/摩尔纹
    N = normalize(lerp(float3(0.0, 1.0, 0.0), N, 1.0 - smoothstep(60.0, 320.0, eyeDistance)));
    const float3 V = SafeNormalize(toEye, float3(0.0, 1.0, 0.0));
    const float NoV = saturate(dot(N, V));
    const float fresnel = 0.02 + 0.98 * Pow5(1.0 - NoV);

    // 天空反射（envCube 只有 1 级 mip，浪面粗糙度靠法线扰动体现）
    const float3 R = reflect(-V, N);
    const float3 skyRef = gEnvCube.SampleLevel(gSamClamp, R, 0.0).rgb;

    // 水体本色：浪尖更接近浅滩色，波谷更深
    const float3 water = lerp(gBaseColor.rgb, input.color, saturate(crest * 0.70 + 0.18));

    // 太阳镜面：一个很尖的高光 + 一圈较宽的波光
    const float3 L = normalize(-gLightDir.xyz);
    const float3 H = normalize(L + V);
    const float NoH = saturate(dot(N, H));
    const float sunSpec = pow(NoH, 900.0) * 24.0 + pow(NoH, 90.0) * 0.85;
    const float glint = pow(saturate(dot(R, L)), 6.0) * 0.55 * fresnel;

    // 岸边泡沫：以岛半径为中心的环带，随距离与时间起伏
    float foam = 0.0;
    const float radius = gFogParams.w;
    if (radius > 0.5)
    {
        const float dist = length(p);
        const float band = 1.0 - smoothstep(radius * 1.0, radius * 1.10, dist);
        const float ripple = 0.58 + 0.42 * sin(dist * 3.6 - t * 2.2 + sin(p.x * 0.55) * 1.4);
        foam = band * saturate(ripple) * saturate(gBaseColor.w) * saturate(0.35 + crest * 0.85);
    }

    float3 color = lerp(water, skyRef, saturate(fresnel * 0.86));
    color += gLightColor.rgb * (sunSpec + glint);
    color = lerp(color, float3(0.90, 0.96, 1.0), saturate(foam));
    color = ApplyFog(color, input.worldPos);
    return float4(color, 1.0);
}

// 泡泡：薄壁介电质近似 —— 边缘菲涅尔 + 彩虹干涉 + 环境反射，预乘 alpha。
float4 PSBubble(VSOutput input) : SV_TARGET
{
    const float3 N = normalize(input.normal);
    const float3 V = SafeNormalize(gCameraPos.xyz - input.worldPos, float3(0.0, 0.0, 1.0));
    const float NoV = saturate(dot(N, V));
    const float rim = pow(1.0 - NoV, 2.2);

    const float3 R = reflect(-V, N);
    const float3 env = gEnvCube.SampleLevel(gSamClamp, R, 0.0).rgb;
    // 薄膜干涉：随视角/时间缓慢流动的淡彩虹
    const float3 phase = 0.5 + 0.5 * cos(6.28318 * (float3(0.0, 0.33, 0.67) +
                                                   rim * 1.6 + gIblParams.w * 0.07));
    const float3 tint = gBaseColor.rgb;
    float3 color = env * (0.16 + 0.60 * rim) + tint * phase * (0.14 + 0.55 * rim);

    // 一点点太阳高光，让泡泡在阳光下"亮一下"
    const float3 L = normalize(-gLightDir.xyz);
    const float3 H = normalize(L + V);
    color += gLightColor.rgb * pow(saturate(dot(N, H)), 520.0) * 6.0;

    color = ApplyFog(color, input.worldPos);
    const float alpha = saturate(0.055 + 0.50 * rim) * saturate(gBaseColor.a);
    return float4(color * alpha, alpha);
}
