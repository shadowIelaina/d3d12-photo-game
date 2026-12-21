#pragma once
// =============================================================================
// GpuMesh.h —— 网格上传
// 灰盒阶段直接使用 UPLOAD 堆作为常驻顶点/索引缓冲：
// 无需中间堆、屏障和围栏，代码量最小；后续场景资源变大再换成 DEFAULT 堆。
// =============================================================================
#if defined(_WIN32)

#include "D3D12Common.h"

#include "../../core/MeshBuilder.h"

namespace lantern {
namespace gfx {

struct GpuMesh {
    ComPtr<ID3D12Resource> vertexBuffer;
    ComPtr<ID3D12Resource> indexBuffer;
    D3D12_VERTEX_BUFFER_VIEW vertexView{};
    D3D12_INDEX_BUFFER_VIEW indexView{};
    UINT indexCount = 0;

    bool Valid() const { return indexCount > 0 && vertexBuffer && indexBuffer; }
    void Reset();

    // 直接从 UPLOAD 堆创建（同步拷贝，适合启动期加载）
    void Create(ID3D12Device* device, const ProceduralMesh& mesh);
};

} // namespace gfx
} // namespace lantern

#endif // _WIN32
