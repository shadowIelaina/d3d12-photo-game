#pragma once
// =============================================================================
// GpuMesh.h —— 网格上传（v0.3.0：PbrVertex + DEFAULT 堆）
//   · 顶点格式改为 PbrVertex（68 字节，含切线/UV），与 render-spec/02 第 4 节一致；
//   · 静态网格走 DEFAULT 堆 + 一次性 staging 上传（30 万三角形常驻 UPLOAD 会白占带宽）；
//   · MeshBuilder（core 层，被测试覆盖）保持不变，这里做 ProceduralMesh → PbrVertex 转换。
// =============================================================================
#if defined(_WIN32)

#include "D3D12Common.h"
#include "GfxDevice.h"

#include "../../core/MeshBuilder.h"

namespace lantern {
namespace gfx {

// 与 render-spec/02 第 4 节逐字节一致：68 字节
struct PbrVertex {
    Vec3 position;    //  0
    Vec3 normal;      // 12
    float tangent[4]; // 24  xyz + w = 手性(±1)
    Vec2 uv;          // 40
    Vec3 color;       // 48  程序化几何的顶点色（道具为 1,1,1）
    Vec2 sway;        // 60  x = 权重，y = 相位（程序化角色用）
};
static_assert(sizeof(PbrVertex) == 68, "PbrVertex 必须是 68 字节");
static_assert(offsetof(PbrVertex, tangent) == 24, "tangent 偏移必须是 24");
static_assert(offsetof(PbrVertex, uv) == 40, "uv 偏移必须是 40");
static_assert(offsetof(PbrVertex, color) == 48, "color 偏移必须是 48");
static_assert(offsetof(PbrVertex, sway) == 60, "sway 偏移必须是 60");

struct GpuMesh {
    ComPtr<ID3D12Resource> vertexBuffer;
    ComPtr<ID3D12Resource> indexBuffer;
    D3D12_VERTEX_BUFFER_VIEW vertexView{};
    D3D12_INDEX_BUFFER_VIEW indexView{};
    UINT indexCount = 0;
    UINT vertexCount = 0;

    bool Valid() const { return indexCount > 0 && vertexBuffer && indexBuffer; }
    void Reset();

    // 程序化网格（灰盒 / 提灯者）：转换后上传
    void Create(GfxDevice& gfx, const ProceduralMesh& mesh, float uvScale = 1.0f);
    // 离线烘焙产物（.lmesh）：直接上传 PbrVertex 数组
    void Create(GfxDevice& gfx, const PbrVertex* vertices, UINT vertexCount,
                const uint32_t* indices, UINT indexCount);

private:
    void Upload(GfxDevice& gfx, const void* vertexData, UINT64 vertexBytes, UINT stride,
                const uint32_t* indexData, UINT indexTotal);
};

// ProceduralMesh → PbrVertex（uv 用世界坐标做 box 映射，切线默认 +X）
void ConvertProceduralMesh(const ProceduralMesh& mesh, float uvScale,
                           std::vector<PbrVertex>& outVertices,
                           std::vector<uint32_t>& outIndices);

} // namespace gfx
} // namespace lantern

#endif // _WIN32
