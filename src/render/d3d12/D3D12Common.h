#pragma once
// =============================================================================
// D3D12Common.h —— D3D12 公共定义与工具
// 只被 Windows 渲染层包含；纯逻辑层不依赖这里。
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

inline D3D12_RESOURCE_BARRIER TransitionBarrier(ID3D12Resource* resource,
                                                D3D12_RESOURCE_STATES before,
                                                D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    barrier.Transition.pResource = resource;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = before;
    barrier.Transition.StateAfter = after;
    return barrier;
}

// ---------------- GPU 常量布局 ----------------
// 与 src/render/shaders/Scene.hlsl 的 cbuffer 一一对应（float 个数必须一致）
struct FrameConstants {
    float viewProj[16];   // 观察 * 投影
    float cameraPos[4];   // xyz = 相机世界坐标
    float lightDir[4];    // xyz = 方向光传播方向
    float time[4];        // x = 时间（冻结时不变）
    float skyColor[4];    // rgb = 天空/雾颜色
    float lightColor[4];  // rgb = 方向光颜色
};
static_assert(sizeof(FrameConstants) == 36 * sizeof(float), "FrameConstants 必须为 36 个 float");

struct ObjectConstants {
    float world[16];      // 世界矩阵（行主序）
    float baseColor[4];   // 基础色
    float params[4];      // x = 自发光强度
};
static_assert(sizeof(ObjectConstants) == 24 * sizeof(float), "ObjectConstants 必须为 24 个 float");

// 每帧根常量个数（b0 / b1）
constexpr UINT kFrameConstantCount = 36;
constexpr UINT kObjectConstantCount = 24;

} // namespace gfx
} // namespace lantern

#endif // _WIN32
