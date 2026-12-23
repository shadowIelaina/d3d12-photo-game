#pragma once
// =============================================================================
// Pipeline.h —— 3 套根签名 + 11 个图形 PSO + 5 个计算 PSO
// 严格按 render-spec/02-render-spec.md 第 2、5.3 节：
//   RS_Scene：p0 = CBV b0（帧常量 304 B）
//             p1 = 根常量 b1（物体常量 24 DWORD）
//             p2 = 描述符表 t0..t3（材质贴图，每 draw 切换）
//             p3 = 描述符表 t4..t7（阴影 / irradiance / prefilter / envCube，每帧一次）
//             静态采样器 s0 各向异性 wrap、s1 线性 clamp、s2 比较采样（PCF）
//   RS_Post ：p0 = 根常量 b0（12 DWORD），p1 = 描述符表 t0..t3，静态采样器 s0 线性 clamp
//   RS_Ibl  ：p0 = 根常量 b0（8 DWORD），p1 = UAV 表 u0，p2 = SRV 表 t0，静态采样器 s0
// 所有 PSO 在 Init 期一次性创建，运行时不编译（避免第一次进拍照模式掉帧）。
// =============================================================================
#if defined(_WIN32)

#include <string>

#include "D3D12Common.h"

namespace lantern {
namespace gfx {

// 图形 PSO 种类（与 render-spec/02 第 2 节的清单一一对应）
enum class EPso {
    Opaque = 0,          // 不透明（CULL_BACK）
    OpaqueTwoSided,      // 双面材质（CULL_NONE）
    Transparent,         // 预乘 alpha、深度只读
    Shadow,              // 阴影深度（无 PS）
    Sky,                 // 全屏天空
    BloomDown,           // Bloom 下采样（首级带阈值）
    BloomUp,             // Bloom 上采样（加法混合）
    Tonemap,             // ACES + gamma
    Fxaa,                // FXAA → 后台缓冲
    Water,               // v0.4.0 海水（不透明，不投影）
    Bubble,              // v0.4.0 漂浮泡泡（预乘 alpha，深度只读）
    Count
};

// 计算 PSO 种类
enum class ECompute {
    EquirectToCube = 0,  // 等距柱状 → cube
    ProceduralSky,       // 程序化夜空 → cube
    Prefilter,           // GGX 预过滤
    Irradiance,          // 漫反射 irradiance
    Downsample,          // cube mip 链
    Count
};

class Pipeline {
public:
    void Init(ID3D12Device* device, const std::wstring& shaderDir);
    void Shutdown();

    ID3D12RootSignature* SceneRootSignature() const { return sceneRootSignature_.Get(); }
    ID3D12RootSignature* PostRootSignature() const { return postRootSignature_.Get(); }
    ID3D12RootSignature* IblRootSignature() const { return iblRootSignature_.Get(); }

    ID3D12PipelineState* Pso(EPso kind) const {
        const int index = static_cast<int>(kind);
        return index >= 0 && index < static_cast<int>(EPso::Count) ? pso_[index].Get() : nullptr;
    }
    ID3D12PipelineState* ComputePso(ECompute kernel) const {
        const int index = static_cast<int>(kernel);
        return index >= 0 && index < static_cast<int>(ECompute::Count) ? computePso_[index].Get()
                                                                       : nullptr;
    }

    // 绑定根签名（PSO 由调用方按 pass 选择）
    void BindScene(ID3D12GraphicsCommandList* list) const;
    void BindPost(ID3D12GraphicsCommandList* list) const;
    void BindIbl(ID3D12GraphicsCommandList* list) const;

private:
    void CreateRootSignatures(ID3D12Device* device);
    void CreateGraphicsPipelines(ID3D12Device* device, const std::wstring& shaderDir);
    void CreateComputePipelines(ID3D12Device* device, const std::wstring& shaderDir);

    ComPtr<ID3D12RootSignature> sceneRootSignature_;
    ComPtr<ID3D12RootSignature> postRootSignature_;
    ComPtr<ID3D12RootSignature> iblRootSignature_;
    ComPtr<ID3D12PipelineState> pso_[static_cast<int>(EPso::Count)];
    ComPtr<ID3D12PipelineState> computePso_[static_cast<int>(ECompute::Count)];
};

// 顶点布局：与 PbrVertex（GpuMesh.h）对应
const D3D12_INPUT_LAYOUT_DESC& PbrInputLayout();

} // namespace gfx
} // namespace lantern

#endif // _WIN32
