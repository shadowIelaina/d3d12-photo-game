// =============================================================================
// Common.hlsli —— 所有 3D 着色器共用的常量与工具函数
// 与 src/render/d3d12/D3D12Common.h 严格一一对应：改一边必须改另一边。
// 偏移（float）：
//   b0 FrameCB   : viewProj 0 | shadowViewProj 16 | cameraPos 32 | cameraRight 36
//                  cameraUp 40 | cameraForward 44 | lightDir 48 | lightColor 52
//                  skyColor 56 | iblParams 60 | screenParams 64 | shadowParams 68
//                  fogParams 72（共 76 个 float = 304 字节）
//   b1 ObjectCB  : world 0 | baseColor 16 | material 20（共 24 个 DWORD）
// 注意：本文件不声明任何 Texture，避免和 Post.hlsl / Ibl.hlsl 的 t0..t3 冲突。
// =============================================================================

#define PI 3.14159265358979323846

cbuffer FrameCB : register(b0)
{
    row_major float4x4 gViewProj;       //  0
    row_major float4x4 gShadowViewProj; // 16
    float4 gCameraPos;                  // 32
    float4 gCameraRight;                // 36
    float4 gCameraUp;                   // 40
    float4 gCameraForward;              // 44  w = tan(fovY/2)
    float4 gLightDir;                   // 48  xyz 传播方向, w 强度
    float4 gLightColor;                 // 52  rgb, w 阴影强度
    float4 gSkyColor;                   // 56  rgb, w 雾密度
    float4 gIblParams;                  // 60  x 环境 y 高光 z 曝光EV w 时间
    float4 gScreenParams;               // 64  1/宽 1/高 near far
    float4 gShadowParams;               // 68  1/边长, 法线偏移, 启用, 保留
    float4 gFogParams;                  // 72  起点, 终点, 高度衰减, 保留
};

cbuffer ObjectCB : register(b1)
{
    row_major float4x4 gWorld;          //  0
    float4 gBaseColor;                  // 16  rgb 线性 + w alpha
    float4 gMaterial;                   // 20  x metallic y roughness z emissive w flags
};

// 与 D3D12Common.h 的 kMat* 位标志一致
#define MAT_BASECOLOR_TEX 1
#define MAT_NORMAL_TEX    2
#define MAT_ORM_TEX       4
#define MAT_EMISSIVE_TEX  8
#define MAT_TWO_SIDED     16
#define MAT_TRANSPARENT   32
#define MAT_NO_SHADOW     64

// ---------------- 工具函数 ----------------
float Pow5(float x) { return x * x * x * x * x; }
float Luma(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }

float3 SafeNormalize(float3 v, float3 fallback)
{
    float len = length(v);
    return len > 1e-6 ? v / len : fallback;
}

// Karis 解析近似的环境 BRDF（省掉一张 BRDF LUT，render-spec/02 7.4）
float3 EnvBRDFApprox(float3 f0, float rough, float NoV)
{
    const float4 c0 = float4(-1.0, -0.0275, -0.572, 0.022);
    const float4 c1 = float4(1.0, 0.0425, 1.04, -0.04);
    float4 r = rough * c0 + c1;
    float a004 = min(r.x * r.x, exp2(-9.28 * NoV)) * r.x + r.y;
    float2 AB = float2(-1.04, 1.04) * a004 + r.zw;
    return f0 * AB.x + AB.y;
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

// 面索引 + 面内 uv(-1..1) -> 方向（D3D cubemap 面序 +X,-X,+Y,-Y,+Z,-Z）
float3 CubeDir(uint face, float2 uv)
{
    if (face == 0) return normalize(float3(1.0, -uv.y, -uv.x));
    if (face == 1) return normalize(float3(-1.0, -uv.y, uv.x));
    if (face == 2) return normalize(float3(uv.x, 1.0, uv.y));
    if (face == 3) return normalize(float3(uv.x, -1.0, -uv.y));
    if (face == 4) return normalize(float3(uv.x, -uv.y, 1.0));
    return normalize(float3(-uv.x, -uv.y, -1.0));
}

// GGX 重要性采样（UE4 / Filament 同款）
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

// 程序化角色的零骨骼摆动（P2）：双频 + 振幅随权重衰减，主 pass 与阴影 pass 共用，
// 保证"影子跟着飘带一起动"。sway.x = 权重，sway.y = 相位。
float3 ApplySway(float3 worldPos, float2 sway, float time)
{
    if (sway.x <= 0.001)
    {
        return worldPos;
    }
    float phase = sway.y;
    float swing = sin(time * 1.7 + phase) + 0.35 * sin(time * 4.3 + phase * 1.7);
    float amplitude = 0.055 * sway.x;
    return worldPos + float3(swing * amplitude, -abs(swing) * amplitude * 0.12,
                             swing * amplitude * 0.45);
}
