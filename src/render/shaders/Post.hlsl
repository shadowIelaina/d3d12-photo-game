// =============================================================================
// Post.hlsl —— Bloom / ACES 色调映射 / FXAA
// 只用 RS_Post：b0 = 12 个 32 位常量（与 D3D12Common.h 的 PostConstants 一致），
// t0..t3 = 输入（src / bloomA / bloomB / 保留）。
// 每个 pass 都是全屏三角形（3 个顶点，SV_VertexID），不需要顶点缓冲。
// =============================================================================

#define PI 3.14159265358979323846

cbuffer PostCB : register(b0)
{
    float2 gTexel;          //  0 输入 RT 的 1/宽 1/高
    float gThreshold;       //  8 Bloom 阈值（<=0 表示这一级不做阈值）
    float gKnee;            // 12 软膝
    float gExposure;        // 16 = 2^EV
    float gBloomStrength;   // 20
    float gBloomMipCount;   // 24
    float gFxaaSubpix;      // 28
    float gFxaaEdge;        // 32
    float3 gPostUnused;     // 36 补齐 12 个 DWORD
};

Texture2D<float4> gSrc : register(t0);
Texture2D<float4> gBloomA : register(t1);
Texture2D<float4> gBloomB : register(t2);
Texture2D<float4> gReserved : register(t3);
SamplerState gSamLinear : register(s0);

struct VSOutput
{
    float4 clip : SV_POSITION;
    float2 uv : TEXCOORD0;
};

VSOutput VSFullscreen(uint vertexId : SV_VertexID)
{
    float2 uv = float2((vertexId << 1) & 2, vertexId & 2);
    VSOutput output;
    output.clip = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    output.uv = uv;
    return output;
}

// ---------------- Bloom 下采样（13-tap，COD:AW 权重） ----------------
float3 Prefilter(float3 color)
{
    float brightness = max(color.r, max(color.g, color.b));
    float soft = clamp(brightness - gThreshold + gKnee, 0.0, 2.0 * gKnee);
    soft = soft * soft / (4.0 * gKnee + 1e-4);
    float contribution = max(soft, brightness - gThreshold) / max(brightness, 1e-4);
    return color * contribution;
}

float4 PSBloomDown(VSOutput input) : SV_TARGET
{
    float2 t = gTexel;
    float2 uv = input.uv;

    float3 a = gSrc.SampleLevel(gSamLinear, uv + float2(-2.0, 2.0) * t, 0).rgb;
    float3 b = gSrc.SampleLevel(gSamLinear, uv + float2(0.0, 2.0) * t, 0).rgb;
    float3 c = gSrc.SampleLevel(gSamLinear, uv + float2(2.0, 2.0) * t, 0).rgb;
    float3 d = gSrc.SampleLevel(gSamLinear, uv + float2(-2.0, 0.0) * t, 0).rgb;
    float3 e = gSrc.SampleLevel(gSamLinear, uv, 0).rgb;
    float3 f = gSrc.SampleLevel(gSamLinear, uv + float2(2.0, 0.0) * t, 0).rgb;
    float3 g = gSrc.SampleLevel(gSamLinear, uv + float2(-2.0, -2.0) * t, 0).rgb;
    float3 h = gSrc.SampleLevel(gSamLinear, uv + float2(0.0, -2.0) * t, 0).rgb;
    float3 i = gSrc.SampleLevel(gSamLinear, uv + float2(2.0, -2.0) * t, 0).rgb;
    float3 j = gSrc.SampleLevel(gSamLinear, uv + float2(-1.0, 1.0) * t, 0).rgb;
    float3 k = gSrc.SampleLevel(gSamLinear, uv + float2(1.0, 1.0) * t, 0).rgb;
    float3 l = gSrc.SampleLevel(gSamLinear, uv + float2(-1.0, -1.0) * t, 0).rgb;
    float3 m = gSrc.SampleLevel(gSamLinear, uv + float2(1.0, -1.0) * t, 0).rgb;

    float3 color = e * 0.125;
    color += (a + c + g + i) * 0.03125;
    color += (b + d + f + h) * 0.0625;
    color += (j + k + l + m) * 0.125;

    if (gThreshold > 0.0)
    {
        color = Prefilter(max(color, 0.0));
    }
    return float4(color, 1.0);
}

// ---------------- Bloom 上采样（9-tap 帐篷滤波，加法混合） ----------------
float4 PSBloomUp(VSOutput input) : SV_TARGET
{
    float2 t = gTexel;
    float2 uv = input.uv;

    float3 color = gSrc.SampleLevel(gSamLinear, uv + float2(-1.0, 1.0) * t, 0).rgb * 0.0625;
    color += gSrc.SampleLevel(gSamLinear, uv + float2(0.0, 1.0) * t, 0).rgb * 0.125;
    color += gSrc.SampleLevel(gSamLinear, uv + float2(1.0, 1.0) * t, 0).rgb * 0.0625;
    color += gSrc.SampleLevel(gSamLinear, uv + float2(-1.0, 0.0) * t, 0).rgb * 0.125;
    color += gSrc.SampleLevel(gSamLinear, uv, 0).rgb * 0.25;
    color += gSrc.SampleLevel(gSamLinear, uv + float2(1.0, 0.0) * t, 0).rgb * 0.125;
    color += gSrc.SampleLevel(gSamLinear, uv + float2(-1.0, -1.0) * t, 0).rgb * 0.0625;
    color += gSrc.SampleLevel(gSamLinear, uv + float2(0.0, -1.0) * t, 0).rgb * 0.125;
    color += gSrc.SampleLevel(gSamLinear, uv + float2(1.0, -1.0) * t, 0).rgb * 0.0625;

    return float4(color, 1.0);
}

// ---------------- ACES（Hill 拟合，必须在 gamma 之前） ----------------
static const float3x3 ACESInput = float3x3(
    0.59719, 0.35458, 0.04823,
    0.07600, 0.90834, 0.01566,
    0.02840, 0.13383, 0.83777);

static const float3x3 ACESOutput = float3x3(
    1.60475, -0.53108, -0.07367,
    -0.10208, 1.10813, -0.00605,
    -0.00327, -0.07276, 1.07602);

float3 RRTAndODTFit(float3 v)
{
    float3 a = v * (v + 0.0245786) - 0.000090537;
    float3 b = v * (0.983729 * v + 0.4329510) + 0.238081;
    return a / b;
}

float3 ACESFitted(float3 color)
{
    color = mul(ACESInput, color);
    color = RRTAndODTFit(color);
    color = mul(ACESOutput, color);
    return saturate(color);
}

float Hash(float2 p)
{
    return frac(sin(dot(p, float2(12.9898, 78.233))) * 43758.5453);
}

float4 PSTonemap(VSOutput input) : SV_TARGET
{
    float3 hdr = gSrc.SampleLevel(gSamLinear, input.uv, 0).rgb;
    float3 bloom = gBloomA.SampleLevel(gSamLinear, input.uv, 0).rgb;
    hdr += bloom * gBloomStrength;

    hdr *= gExposure;
    float3 mapped = ACESFitted(hdr);
    // 后台缓冲是 UNORM（不是 _SRGB），所以这里必须自己写 gamma（render-spec/02 6.2）
    float3 gamma = pow(max(mapped, 0.0), 1.0 / 2.2);
    // 轻微抖动，消除暗部色带
    float dither = (Hash(input.uv * 1024.0) - 0.5) / 255.0;
    return float4(saturate(gamma + dither), 1.0);
}

// ---------------- FXAA 3.11（console 版简化实现） ----------------
float FxaaLuma(float3 color)
{
    return dot(color, float3(0.299, 0.587, 0.114));
}

float4 PSFxaa(VSOutput input) : SV_TARGET
{
    float2 uv = input.uv;
    float2 texel = gTexel;

    float3 rgbM = gSrc.SampleLevel(gSamLinear, uv, 0).rgb;
    float lumaM = FxaaLuma(rgbM);
    float lumaN = FxaaLuma(gSrc.SampleLevel(gSamLinear, uv + float2(0.0, -texel.y), 0).rgb);
    float lumaS = FxaaLuma(gSrc.SampleLevel(gSamLinear, uv + float2(0.0, texel.y), 0).rgb);
    float lumaE = FxaaLuma(gSrc.SampleLevel(gSamLinear, uv + float2(texel.x, 0.0), 0).rgb);
    float lumaW = FxaaLuma(gSrc.SampleLevel(gSamLinear, uv + float2(-texel.x, 0.0), 0).rgb);

    float lumaMin = min(lumaM, min(min(lumaN, lumaS), min(lumaE, lumaW)));
    float lumaMax = max(lumaM, max(max(lumaN, lumaS), max(lumaE, lumaW)));
    float contrast = lumaMax - lumaMin;
    if (contrast < max(0.0831, lumaMax * gFxaaEdge))
    {
        return float4(rgbM, 1.0);
    }

    float lumaNW = FxaaLuma(gSrc.SampleLevel(gSamLinear, uv + float2(-texel.x, -texel.y), 0).rgb);
    float lumaNE = FxaaLuma(gSrc.SampleLevel(gSamLinear, uv + float2(texel.x, -texel.y), 0).rgb);
    float lumaSW = FxaaLuma(gSrc.SampleLevel(gSamLinear, uv + float2(-texel.x, texel.y), 0).rgb);
    float lumaSE = FxaaLuma(gSrc.SampleLevel(gSamLinear, uv + float2(texel.x, texel.y), 0).rgb);

    float edgeH = abs(lumaNW + lumaNE - 2.0 * lumaN) + 2.0 * abs(lumaW + lumaE - 2.0 * lumaM) +
                  abs(lumaSW + lumaSE - 2.0 * lumaS);
    float edgeV = abs(lumaNW + lumaSW - 2.0 * lumaW) + 2.0 * abs(lumaN + lumaS - 2.0 * lumaM) +
                  abs(lumaNE + lumaSE - 2.0 * lumaE);

    bool horizontal = edgeH >= edgeV;
    float luma1 = horizontal ? lumaN : lumaW;
    float luma2 = horizontal ? lumaS : lumaE;
    float gradient1 = abs(luma1 - lumaM);
    float gradient2 = abs(luma2 - lumaM);
    float gradient = max(gradient1, gradient2);
    float stepScale = gradient > 0.0 ? 0.5 / gradient : 0.0;

    float2 offset;
    if (horizontal)
    {
        offset = float2(0.0, (luma1 >= luma2 ? -texel.y : texel.y) * stepScale);
    }
    else
    {
        offset = float2((luma1 >= luma2 ? -texel.x : texel.x) * stepScale, 0.0);
    }

    float3 rgbA = 0.5 * (gSrc.SampleLevel(gSamLinear, uv + offset * (1.0 - gFxaaSubpix), 0).rgb +
                         gSrc.SampleLevel(gSamLinear, uv + offset * (1.0 + gFxaaSubpix), 0).rgb);
    float3 rgbB = rgbA * 0.5 +
                  0.25 * (gSrc.SampleLevel(gSamLinear, uv + offset * 2.0, 0).rgb +
                          gSrc.SampleLevel(gSamLinear, uv - offset * 2.0, 0).rgb);
    float lumaB = FxaaLuma(rgbB);
    if (lumaB < lumaMin || lumaB > lumaMax)
    {
        return float4(rgbA, 1.0);
    }
    return float4(rgbB, 1.0);
}
