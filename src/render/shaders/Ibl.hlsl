// =============================================================================
// Ibl.hlsl —— IBL 预计算（compute）
//   CSEquirectToCube : 等距柱状 HDRI  → envCube mip0（6 面）
//   CSProceduralSky  : 程序化夜空    → envCube mip0（没有 HDRI 时的降级路径）
//   CSPrefilter      : envCube mip0  → prefilterCube 各级 mip（GGX 重要性采样）
//   CSIrrradiance    : envCube mip0  → irradianceCube（余弦加权卷积）
//   CSDownsample     : envCube mipN  → envCube mipN+1（box filter，天空背景用）
// 只用 RS_Ibl：b0 = 8 个 32 位常量，u0 = 目标 cube 数组，t0 = 源纹理。
// 每个 mip 建一个 UAV（MipSlice = mip，ArraySize = 6），Dispatch 的 z = 6 面，
// shader 里用 gOut[uint3(x, y, face)] 写入（render-spec/02 7.3）。
// =============================================================================

#define PI 3.14159265358979323846

cbuffer IblCB : register(b0)
{
    float gRoughness;    // 0  当前 mip 对应的粗糙度（预过滤用）
    float gFaceSize;     // 4  目标面边长
    float gSrcSize;      // 8  源面边长
    float gSamples;      // 12 采样数
    float gMipLevel;     // 16 当前 mip（下采样用）
    float gMipCount;     // 20 总 mip 数
    float2 gUnused;      // 24
};

Texture2D<float4> gEquirect : register(t0);
TextureCube<float4> gEnvCube : register(t0);
RWTexture2DArray<float4> gOut : register(u0);
SamplerState gSamLinear : register(s0);

float3 CubeDir(uint face, float2 uv)
{
    if (face == 0) return normalize(float3(1.0, -uv.y, -uv.x));
    if (face == 1) return normalize(float3(-1.0, -uv.y, uv.x));
    if (face == 2) return normalize(float3(uv.x, 1.0, uv.y));
    if (face == 3) return normalize(float3(uv.x, -1.0, -uv.y));
    if (face == 4) return normalize(float3(uv.x, -uv.y, 1.0));
    return normalize(float3(-uv.x, -uv.y, -1.0));
}

// 方向 -> 等距柱状 UV（v=0 是图像顶行 = 天顶，与 TextureLoader 的行序一致）
float2 DirToEquirectUV(float3 dir)
{
    float u = atan2(dir.z, dir.x) / (2.0 * PI) + 0.5;
    float v = acos(clamp(dir.y, -1.0, 1.0)) / PI;
    return float2(u, v);
}

float RadicalInverse(uint bits)
{
    bits = (bits << 16u) | (bits >> 16u);
    bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
    bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
    bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
    bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
    return float(bits) * 2.3283064365386963e-10;
}

float2 Hammersley(uint i, uint count)
{
    return float2(float(i) / float(max(count, 1u)), RadicalInverse(i));
}

float3 ImportanceSampleGGX(float2 Xi, float3 N, float roughness)
{
    float a = roughness * roughness;
    float phi = 2.0 * PI * Xi.x;
    float cosTheta = sqrt((1.0 - Xi.y) / (1.0 + (a * a - 1.0) * Xi.y));
    float sinTheta = sqrt(saturate(1.0 - cosTheta * cosTheta));
    float3 H = float3(cos(phi) * sinTheta, sin(phi) * sinTheta, cosTheta);
    float3 up = abs(N.z) < 0.999 ? float3(0.0, 0.0, 1.0) : float3(1.0, 0.0, 0.0);
    float3 T = normalize(cross(up, N));
    float3 B = cross(N, T);
    return normalize(T * H.x + B * H.y + N * H.z);
}

// ---- S2：等距柱状 → cube mip0 ----
[numthreads(8, 8, 6)]
void CSEquirectToCube(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= (uint)gFaceSize || id.y >= (uint)gFaceSize) return;
    float2 uv = (id.xy + 0.5) / gFaceSize * 2.0 - 1.0;
    float3 dir = CubeDir(id.z, uv);
    float2 equirectUv = DirToEquirectUV(dir);
    float3 color = gEquirect.SampleLevel(gSamLinear, equirectUv, 0).rgb;
    gOut[uint3(id.xy, id.z)] = float4(color, 1.0);
}

// ---- 程序化夜空（render-spec/02 7.5，无 HDRI 时的降级路径） ----
float Hash13(float3 p)
{
    p = frac(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return frac((p.x + p.y) * p.z);
}

float3 ProceduralNightSky(float3 dir)
{
    float3 zenith = float3(0.006, 0.010, 0.026);
    float3 horizon = float3(0.030, 0.040, 0.070);
    float3 ground = float3(0.010, 0.010, 0.012);
    float3 sky = lerp(horizon, zenith, pow(saturate(dir.y), 0.65));
    sky = lerp(ground, sky, smoothstep(-0.04, 0.05, dir.y));

    float star = step(0.9975, Hash13(floor(dir * 420.0))) * saturate(dir.y * 3.0);
    float3 moonDir = normalize(float3(0.35, 0.40, -0.85));
    float md = saturate(dot(dir, moonDir));
    float moon = pow(md, 2200.0) * 12.0 + pow(md, 40.0) * 0.05;
    return sky + star * 0.8 + moon;
}

[numthreads(8, 8, 6)]
void CSProceduralSky(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= (uint)gFaceSize || id.y >= (uint)gFaceSize) return;
    float2 uv = (id.xy + 0.5) / gFaceSize * 2.0 - 1.0;
    gOut[uint3(id.xy, id.z)] = float4(ProceduralNightSky(CubeDir(id.z, uv)), 1.0);
}

// ---- S3：GGX 预过滤（每个 mip 一次 Dispatch） ----
[numthreads(8, 8, 6)]
void CSPrefilter(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= (uint)gFaceSize || id.y >= (uint)gFaceSize) return;
    float2 uv = (id.xy + 0.5) / gFaceSize * 2.0 - 1.0;
    float3 N = CubeDir(id.z, uv);
    float3 sum = float3(0.0, 0.0, 0.0);
    float weightSum = 0.0;
    uint sampleCount = (uint)gSamples;
    for (uint i = 0; i < sampleCount; ++i)
    {
        float2 Xi = Hammersley(i, sampleCount);
        float3 H = ImportanceSampleGGX(Xi, N, gRoughness);
        float3 L = normalize(2.0 * dot(N, H) * H - N);
        float ndl = saturate(dot(N, L));
        if (ndl > 0.0)
        {
            sum += gEnvCube.SampleLevel(gSamLinear, L, 0).rgb * ndl;
            weightSum += ndl;
        }
    }
    gOut[uint3(id.xy, id.z)] = float4(sum / max(weightSum, 1e-4), 1.0);
}

// ---- S4：漫反射 irradiance（余弦加权） ----
[numthreads(8, 8, 6)]
void CSIrrradiance(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= (uint)gFaceSize || id.y >= (uint)gFaceSize) return;
    float2 uv = (id.xy + 0.5) / gFaceSize * 2.0 - 1.0;
    float3 N = CubeDir(id.z, uv);

    float3 up = abs(N.y) < 0.999 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
    float3 right = normalize(cross(up, N));
    up = cross(N, right);

    float3 sum = float3(0.0, 0.0, 0.0);
    uint sampleCount = (uint)gSamples;
    for (uint i = 0; i < sampleCount; ++i)
    {
        float2 Xi = Hammersley(i, sampleCount);
        // 余弦加权半球采样
        float phi = 2.0 * PI * Xi.x;
        float cosTheta = sqrt(saturate(1.0 - Xi.y));
        float sinTheta = sqrt(saturate(Xi.y));
        float3 localDir = float3(cos(phi) * sinTheta, sin(phi) * sinTheta, cosTheta);
        float3 L = normalize(right * localDir.x + up * localDir.y + N * localDir.z);
        sum += gEnvCube.SampleLevel(gSamLinear, L, 0).rgb;
    }
    gOut[uint3(id.xy, id.z)] = float4(sum / float(max(sampleCount, 1u)), 1.0);
}

// ---- S5：cube mip 链（box filter，给天空背景的 SampleLevel 用） ----
[numthreads(8, 8, 6)]
void CSDownsample(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= (uint)gFaceSize || id.y >= (uint)gFaceSize) return;
    float2 uv = (id.xy + 0.5) / gFaceSize * 2.0 - 1.0;
    float3 dir = CubeDir(id.z, uv);
    // 用上一级 mip 的 4 个偏移取平均，近似 box filter
    float srcTexel = 1.0 / max(gSrcSize, 1.0);
    float srcMip = max(gMipLevel - 1.0, 0.0);
    float3 color = gEnvCube.SampleLevel(gSamLinear, dir, srcMip).rgb;
    color += gEnvCube.SampleLevel(gSamLinear, dir + float3(srcTexel, 0.0, 0.0), srcMip).rgb;
    color += gEnvCube.SampleLevel(gSamLinear, dir + float3(0.0, srcTexel, 0.0), srcMip).rgb;
    color += gEnvCube.SampleLevel(gSamLinear, dir + float3(srcTexel, srcTexel, 0.0), srcMip).rgb;
    gOut[uint3(id.xy, id.z)] = float4(color * 0.25, 1.0);
}
