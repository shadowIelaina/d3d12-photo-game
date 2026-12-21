#pragma once
// =============================================================================
// Pipeline.h —— 根签名 + 输入布局 + 图形 PSO
// 灰盒与角色共用一套根签名和 PSO：
//   b0：每帧 36 个 32 位常量（矩阵/相机/光照/时间/天色）
//   b1：每物体 24 个 32 位常量（世界矩阵/基础色/参数）
// 使用根常量而不是常量缓冲，省掉 CBV 与 256 字节对齐的心智负担。
// =============================================================================
#if defined(_WIN32)

#include <string>

#include "D3D12Common.h"

namespace lantern {
namespace gfx {

class Pipeline {
public:
    void Init(ID3D12Device* device, const std::wstring& shaderPath);
    void Shutdown();

    void Bind(ID3D12GraphicsCommandList* commandList) const;

    ID3D12RootSignature* RootSignature() const { return rootSignature_.Get(); }
    ID3D12PipelineState* PipelineState() const { return pipelineState_.Get(); }

private:
    void CreateRootSignature(ID3D12Device* device);
    void CreatePipeline(ID3D12Device* device, const std::wstring& shaderPath);

    ComPtr<ID3D12RootSignature> rootSignature_;
    ComPtr<ID3D12PipelineState> pipelineState_;
};

// 顶点布局：与 core/MeshBuilder.h 的 MeshVertex 对应
const D3D12_INPUT_LAYOUT_DESC& SceneInputLayout();

} // namespace gfx
} // namespace lantern

#endif // _WIN32
