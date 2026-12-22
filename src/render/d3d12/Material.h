#pragma once
// =============================================================================
// Material.h —— 材质块与描述符块分配（render-spec/02 第 5.2 节）
// 关键约定：每个材质在 SRV 堆里占 4 个**连续**描述符（t0 baseColor / t1 normal /
// t2 ORM / t3 emissive），draw 时只改一个 offset，绝不每帧 CopyDescriptors。
// 缺贴图的槽位直接指向 kSrvDefaultMaterial 的默认块，HLSL 不用分支也能采样。
// =============================================================================
#if defined(_WIN32)

#include <string>
#include <vector>

#include "D3D12Common.h"
#include "GfxDevice.h"
#include "TextureLoader.h"

#include "../../core/LanternMath.h"

namespace lantern {
namespace gfx {

// 材质参数（与 ObjectConstants.material 对应）
struct Material {
    std::string name;
    Vec3 baseColor{1.0f, 1.0f, 1.0f};
    float metallic = 0.0f;
    float roughness = 0.8f;
    Vec3 emissive{0.0f, 0.0f, 0.0f};
    float emissiveScale = 1.0f;
    UINT flags = 0;
    UINT blockIndex = kSrvDefaultMaterial;
};

// 来自 .lmat 的材质描述（含贴图相对路径）
struct MaterialDesc {
    std::string name;
    Vec3 baseColor{1.0f, 1.0f, 1.0f};
    float metallic = 0.0f;
    float roughness = 0.8f;
    Vec3 emissive{0.0f, 0.0f, 0.0f};
    float emissiveScale = 1.0f;
    UINT flags = 0;
    std::string baseColorTex;
    std::string normalTex;
    std::string ormTex;
    std::string emissiveTex;
};

class MaterialTable {
public:
    void Init(GfxDevice& gfx, TextureLoader& textures);

    // 分配一个 4 连描述符块并绑定贴图；块用尽时返回默认材质（不抛异常）
    Material Create(GfxDevice& gfx, TextureLoader& textures, const MaterialDesc& desc);

    const Material* Find(const std::string& name) const;
    const Material& Default() const { return defaultMaterial_; }
    UINT AllocatedBlocks() const { return allocatedBlocks_; }
    UINT64 TextureBytes() const { return textureBytes_; }

private:
    std::vector<Material> materials_;
    Material defaultMaterial_;
    TextureLoader* textures_ = nullptr;
    UINT allocatedBlocks_ = 0;
    UINT64 textureBytes_ = 0;
};

} // namespace gfx
} // namespace lantern

#endif // _WIN32
