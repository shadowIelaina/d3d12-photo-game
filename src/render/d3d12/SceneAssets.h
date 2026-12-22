#pragma once
// =============================================================================
// SceneAssets.h —— 读取离线烘焙产物（.lmesh / .lmat）
// 布局严格按 render-spec/03-asset-pipeline.md 第 3.2 节（小端、4 字节对齐）：
//   0  char[4] "LMSH"
//   4  uint32 version = 1
//   8  uint32 partCount
//   12 uint32 vertexCount
//   16 uint32 indexCount
//   20 float[6] 整体 AABB
//   44 uint32 materialCount
//   48 PartDesc[partCount]（104 字节/个）
//   …  PbrVertex[vertexCount]（68 字节/个）
//   …  uint32[indexCount]
// 材质表用键值对纯文本（规格允许"纯文本或 JSON"，这里选更省事、更好手改的纯文本）。
// =============================================================================
#if defined(_WIN32)

#include <memory>
#include <string>
#include <vector>

#include "D3D12Common.h"
#include "GpuMesh.h"
#include "Material.h"
#include "TextureLoader.h"

namespace lantern {
namespace gfx {

struct MeshPart {
    std::string name;
    UINT firstIndex = 0;
    UINT indexCount = 0;
    UINT vertexOffset = 0;
    Aabb bounds;
    int materialIndex = 0;
};

struct ModelAsset {
    std::string name;
    GpuMesh mesh;  // 顶点/索引合并成一块大 buffer（不要每个 part 一块）
    std::vector<MeshPart> parts;
    std::vector<Material> materials;
    Aabb bounds;
    UINT64 vertexBytes = 0;
    UINT64 indexBytes = 0;
};

class SceneAssets {
public:
    void Init(GfxDevice& gfx, TextureLoader& textures, MaterialTable& materials,
              const std::string& assetsRoot);
    void Shutdown();

    // 懒加载 + 缓存：返回 nullptr 表示该模型不可用（调用方回退灰盒方块）
    const ModelAsset* Load(GfxDevice& gfx, const std::string& modelName);
    const ModelAsset* Find(const std::string& modelName) const;

    // 材质库（assets/materials/materials.lmat，路径相对 assets 根）：地台/方柱用
    UINT LoadMaterialLibrary(GfxDevice& gfx, const std::string& relativePath);

    UINT LoadedModelCount() const { return static_cast<UINT>(models_.size()); }
    UINT64 MeshBytes() const { return meshBytes_; }
    UINT TotalTriangles() const { return totalTriangles_; }
    const std::string& Root() const { return root_; }

private:
    bool LoadLmesh(GfxDevice& gfx, const std::string& path, ModelAsset& out);
    bool LoadLmat(const std::string& path, std::vector<MaterialDesc>& out);

    std::string root_;
    GfxDevice* gfx_ = nullptr;
    TextureLoader* textures_ = nullptr;
    MaterialTable* materials_ = nullptr;
    std::vector<std::unique_ptr<ModelAsset>> models_;
    UINT64 meshBytes_ = 0;
    UINT totalTriangles_ = 0;
};

} // namespace gfx
} // namespace lantern

#endif // _WIN32
