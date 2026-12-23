#pragma once
// =============================================================================
// D3D12Common.h —— D3D12 公共定义与工具
// 只被 Windows 渲染层包含；纯逻辑层不依赖这里。
//
// v0.3.0 关键变更（严格按 render-spec/02-render-spec.md 第 3 节）：
//   · FrameConstants 从 36 个 float 涨到 76 个 float（304 B），改成 CBV b0；
//     D3D12 规定一个根签名里所有根常量合计 ≤ 64 DWORD，36+24=60 已到上限，
//     所以 b0 必须让位给常量缓冲。
//   · ObjectConstants 保持 24 个 DWORD（96 B）根常量 b1，老绘制路径可平滑迁移。
//   · 新增 PostConstants（12 DWORD，根常量 b0，仅 RS_Post 用）。
// 所有偏移都是约定值，改这里必须同步 src/render/shaders/Common.hlsli。
// =============================================================================
#if defined(_WIN32)

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <wrl/client.h>

#include <d3d12.h>
#include <dxgi1_6.h>
#include <d3dcompiler.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>

#include "Log.h"

namespace lantern {
namespace gfx {

using Microsoft::WRL::ComPtr;

// 所有 HRESULT 失败点统一走这里：写 lantern.log + 弹窗 + 抛出，
// 不会再有"静默 return / 窗口直接消失"的路径。
inline void ThrowIfFailed(HRESULT hr, const char* what) {
    if (FAILED(hr)) {
        lantern::log::HresultFailure(what, hr);
        char buffer[512] = {0};
        std::snprintf(buffer, sizeof(buffer), "%s 失败（HRESULT = 0x%08X）", what,
                      static_cast<unsigned int>(hr));
        throw std::runtime_error(buffer);
    }
}

// ---------------- 资源描述辅助（避免依赖 d3dx12.h） ----------------
inline D3D12_HEAP_PROPERTIES HeapProps(D3D12_HEAP_TYPE type) {
    D3D12_HEAP_PROPERTIES props{};
    props.Type = type;
    props.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
    props.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
    props.CreationNodeMask = 1;
    props.VisibleNodeMask = 1;
    return props;
}

inline D3D12_RESOURCE_DESC BufferDesc(UINT64 sizeInBytes) {
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Alignment = 0;
    desc.Width = sizeInBytes;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_UNKNOWN;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = D3D12_RESOURCE_FLAG_NONE;
    return desc;
}

// 兼容老调用：单 mip、单层
inline D3D12_RESOURCE_DESC Texture2DDesc(UINT width, UINT height, DXGI_FORMAT format,
                                         D3D12_RESOURCE_FLAGS flags) {
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Alignment = 0;
    desc.Width = width;
    desc.Height = height;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    desc.Flags = flags;
    return desc;
}

// v0.3.0：多 mip / 多层（cubemap 用 arraySize=6）
inline D3D12_RESOURCE_DESC Texture2DDesc(UINT width, UINT height, DXGI_FORMAT format, UINT mipLevels,
                                         UINT arraySize, D3D12_RESOURCE_FLAGS flags) {
    D3D12_RESOURCE_DESC desc = Texture2DDesc(width, height, format, flags);
    desc.MipLevels = static_cast<WORD>(mipLevels == 0 ? 1 : mipLevels);
    desc.DepthOrArraySize = static_cast<WORD>(arraySize == 0 ? 1 : arraySize);
    return desc;
}

inline D3D12_RESOURCE_BARRIER TransitionBarrier(ID3D12Resource* resource,
                                                D3D12_RESOURCE_STATES before,
                                                D3D12_RESOURCE_STATES after,
                                                UINT subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    barrier.Transition.pResource = resource;
    barrier.Transition.Subresource = subresource;
    barrier.Transition.StateBefore = before;
    barrier.Transition.StateAfter = after;
    return barrier;
}

// UAV 之间没有状态变化，但仍需要 UAV 屏障让驱动知道写完了
// 注意：真实 SDK 里这个联合体成员是全大写 UAV（D3D12_RESOURCE_UAV_BARRIER），
// 写成 .Uav 在 Linux 的模拟头下能过、在 Windows 上必然 C2039，v0.3.1 已修。
inline D3D12_RESOURCE_BARRIER UavBarrier(ID3D12Resource* resource) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    barrier.UAV.pResource = resource;
    return barrier;
}

// ---------------- 材质标志位（与 HLSL 的 #define 一一对应） ----------------
constexpr UINT kMatBaseColorTex = 1u << 0;  // 有 baseColor 贴图
constexpr UINT kMatNormalTex = 1u << 1;     // 有法线贴图
constexpr UINT kMatOrmTex = 1u << 2;        // 有 ORM 贴图（R=AO G=Roughness B=Metallic）
constexpr UINT kMatEmissiveTex = 1u << 3;   // 有自发光贴图
constexpr UINT kMatTwoSided = 1u << 4;      // 双面（调试用，剔除模式由 PSO 决定）
constexpr UINT kMatTransparent = 1u << 5;   // 透明（alpha 取 baseColor.w）
constexpr UINT kMatNoShadow = 1u << 6;      // v0.4.0：不参与阴影 pass（海面等大范围表面）

// ---------------- GPU 常量布局 ----------------
// 与 src/render/shaders/Common.hlsli 的 cbuffer 一一对应（float 个数必须一致）
struct FrameConstants {
    float viewProj[16];       //   0  view * proj（行主序，行向量）
    float shadowViewProj[16]; //  64  光源 view * proj（含 XY 偏置到 [0,1]）
    float cameraPos[4];       // 128  xyz + w=1
    float cameraRight[4];     // 144  xyz
    float cameraUp[4];        // 160  xyz
    float cameraForward[4];   // 176  xyz + w=tan(fovY/2)
    float lightDir[4];        // 192  xyz=光线传播方向 + w=强度
    float lightColor[4];      // 208  rgb=线性颜色 + w=阴影强度
    float skyColor[4];        // 224  rgb=雾/天空基色 + w=雾密度
    float iblParams[4];       // 240  x=环境光 y=高光 z=曝光EV w=时间
    float screenParams[4];    // 256  x=1/宽 y=1/高 z=near w=far
    float shadowParams[4];    // 272  x=1/边长 y=法线偏移 z=启用 w=保留
    float fogParams[4];       // 288  x=雾起点 y=雾终点 z=高度衰减 w=保留
};
static_assert(sizeof(FrameConstants) == 304, "FrameConstants 必须 304 字节（76 个 float）");
static_assert(sizeof(FrameConstants) % 16 == 0, "FrameConstants 必须 16 字节对齐");

struct ObjectConstants {
    float world[16];   //  0  世界矩阵（行主序）
    float baseColor[4];  // 64  rgb 线性 + w=alpha
    float material[4];   // 80  x=metallic y=roughness z=emissive w=标志位
};
static_assert(sizeof(ObjectConstants) == 96, "ObjectConstants 必须 24 个 DWORD");
static_assert(offsetof(ObjectConstants, baseColor) == 64, "baseColor 偏移必须是 64");
static_assert(offsetof(ObjectConstants, material) == 80, "material 偏移必须是 80");

struct PostConstants {
    float texel[2];       //  0 输入 RT 的 1/宽、1/高
    float threshold;      //  8 Bloom 阈值（线性 HDR）
    float knee;           // 12 阈值软过渡
    float exposure;       // 16 曝光倍数（= 2^EV，CPU 算好）
    float bloomStrength;  // 20 Bloom 叠加强度
    float bloomMipCount;  // 24 实际使用的 mip 数
    float fxaaSubpix;     // 28 FXAA 0.75
    float fxaaEdge;       // 32 FXAA 0.166
    float unused[3];      // 36 补齐到 12 个 DWORD
};
static_assert(sizeof(PostConstants) == 48, "PostConstants 必须 12 个 DWORD");

// IBL 计算着色器常量：8 个 DWORD（与 Ibl.hlsl 的 IblCB 一致）
struct IblConstants {
    float params[8];
};
static_assert(sizeof(IblConstants) == 32, "IblConstants 必须 8 个 DWORD");

// 每帧 / 每物体根常量个数（b1 / 后处理 b0）
constexpr UINT kObjectConstantCount = 24;
constexpr UINT kPostConstantCount = 12;
constexpr UINT kIblConstantCount = 8;
constexpr UINT kFrameConstantBytes = 304;

// ---------------- 描述符堆规划（render-spec/02 第 5 节） ----------------
constexpr UINT kFrameCount = 3;             // 3 帧飞行（GfxDevice 也用这个值）
constexpr UINT kRtvHeapSize = 16;           // 3 后台缓冲 + HDR + LDR + Bloom×5，留余量
constexpr UINT kDsvHeapSize = 2;            // 场景深度 + 阴影深度
constexpr UINT kSrvHeapSize = 512;          // 材质贴图 + IBL + RT + ImGui 预留
constexpr UINT kSrvImGuiReserved = 16;      // 0..15 给 ImGui 字体（先分配先占用）
constexpr UINT kSrvDefaultMaterial = 16;    // 16..19 默认材质块（白/平法线/默认 ORM/黑自发光）
constexpr UINT kSrvMaterialBase = 20;       // 材质块起点
constexpr UINT kSrvMaterialStride = 4;      // 每材质 4 个连续描述符（t0..t3）
constexpr UINT kSrvMaterialCount = 63;      // 20..271
constexpr UINT kSrvGlobalBase = 272;        // 全局块：t4 阴影 / t5 irradiance / t6 prefilter / t7 env
constexpr UINT kSrvTargetBase = 280;        // HDR / LDR / Bloom0..4 / equirect
constexpr UINT kSrvUavBase = 296;           // IBL 的 UAV：envCube 7 mip + prefilter 7 mip + irradiance
constexpr UINT kSrvPostBlockBase = 320;     // 后处理输入块：每个源一张 4 连描述符（t0..t3）
constexpr UINT kSrvUavEnvCube = kSrvUavBase;          // 296..302
constexpr UINT kSrvUavPrefilter = kSrvUavBase + 7;    // 303..309
constexpr UINT kSrvUavIrradiance = kSrvUavBase + 14;  // 310

// 全局块内的具体索引（对应 HLSL 的 t4..t7）
constexpr UINT kSrvShadowMap = kSrvGlobalBase + 0;
constexpr UINT kSrvIrradiance = kSrvGlobalBase + 1;
constexpr UINT kSrvPrefilter = kSrvGlobalBase + 2;
constexpr UINT kSrvEnvCube = kSrvGlobalBase + 3;

// 目标 SRV 索引
constexpr UINT kSrvHdrTarget = kSrvTargetBase + 0;
constexpr UINT kSrvLdrTarget = kSrvTargetBase + 1;
constexpr UINT kSrvBloomBase = kSrvTargetBase + 2;   // 282..286
constexpr UINT kSrvEquirect = kSrvTargetBase + 7;    // 287

// RTV 索引
constexpr UINT kRtvHdr = kFrameCount + 0;        // 3
constexpr UINT kRtvLdr = kFrameCount + 1;        // 4
constexpr UINT kRtvBloomBase = kFrameCount + 2;  // 5..9

// DSV 索引
constexpr UINT kDsvScene = 0;
constexpr UINT kDsvShadow = 1;

// 其他固定常量
constexpr UINT kShadowMapSize = 2048;
constexpr UINT kBloomMipCount = 5;
constexpr UINT kMaxObjectsPerFrame = 256;
constexpr UINT kConstantRingBytes = 64 * 1024;  // 每帧一块 64 KB 的常量环

inline UINT AlignTo(UINT value, UINT alignment) {
    return (value + alignment - 1u) / alignment * alignment;
}

// 图片格式块尺寸（BC 压缩格式用块，未压缩用像素）
inline void FormatBlockSize(DXGI_FORMAT format, UINT& blockWidth, UINT& blockHeight,
                            UINT& blockBytes) {
    switch (format) {
        case DXGI_FORMAT_BC1_UNORM:
        case DXGI_FORMAT_BC1_UNORM_SRGB:
        case DXGI_FORMAT_BC4_UNORM:
            blockWidth = 4;
            blockHeight = 4;
            blockBytes = 8;
            return;
        case DXGI_FORMAT_BC5_UNORM:
        case DXGI_FORMAT_BC7_UNORM:
        case DXGI_FORMAT_BC7_UNORM_SRGB:
            blockWidth = 4;
            blockHeight = 4;
            blockBytes = 16;
            return;
        case DXGI_FORMAT_R16G16B16A16_FLOAT:
            blockWidth = 1;
            blockHeight = 1;
            blockBytes = 8;
            return;
        default:
            blockWidth = 1;
            blockHeight = 1;
            blockBytes = 4;
            return;
    }
}

} // namespace gfx
} // namespace lantern

#endif // _WIN32
