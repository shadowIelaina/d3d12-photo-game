// =============================================================================
// Material.cpp —— 材质块分配
// =============================================================================
#if defined(_WIN32)

#include "Material.h"

#include <algorithm>

namespace lantern {
namespace gfx {

void MaterialTable::Init(GfxDevice& gfx, TextureLoader& textures) {
    textures_ = &textures;
    defaultMaterial_ = Material();
    defaultMaterial_.name = "default";
    defaultMaterial_.baseColor = Vec3(1.0f, 1.0f, 1.0f);
    defaultMaterial_.metallic = 0.0f;
    defaultMaterial_.roughness = 0.75f;
    defaultMaterial_.flags = 0;
    defaultMaterial_.blockIndex = kSrvDefaultMaterial;
    allocatedBlocks_ = 0;
    materials_.clear();
    log::Info("材质表初始化：默认块 SRV %u..%u，材质块从 %u 开始（每块 %u 个连续描述符，上限 %u 块）",
              kSrvDefaultMaterial, kSrvDefaultMaterial + 3, kSrvMaterialBase, kSrvMaterialStride,
              kSrvMaterialCount);
}

Material MaterialTable::Create(GfxDevice& gfx, TextureLoader& textures,
                               const MaterialDesc& desc) {
    if (allocatedBlocks_ >= kSrvMaterialCount) {
        log::Warn("材质块用尽（上限 %u），材质 %s 退默认材质", kSrvMaterialCount, desc.name.c_str());
        return defaultMaterial_;
    }

    Material material;
    material.name = desc.name;
    material.baseColor = desc.baseColor;
    material.metallic = std::max(0.0f, desc.metallic);
    material.roughness = std::min(std::max(desc.roughness, 0.02f), 1.0f);
    // ObjectConstants.material.z 只有一个标量：用发光颜色最大分量 × 强度
    const float emissivePeak =
        std::max(desc.emissive.x, std::max(desc.emissive.y, desc.emissive.z));
    material.emissiveScale = emissivePeak > 0.0f ? emissivePeak * desc.emissiveScale
                                                 : desc.emissiveScale;

    const UINT block = kSrvMaterialBase + allocatedBlocks_ * kSrvMaterialStride;
    ++allocatedBlocks_;

    const std::string paths[4] = {desc.baseColorTex, desc.normalTex, desc.ormTex,
                                  desc.emissiveTex};
    UINT flags = desc.flags;
    for (UINT slot = 0; slot < 4; ++slot) {
        const TextureResource* texture = nullptr;
        if (!paths[slot].empty()) {
            texture = textures.LoadDds(gfx, paths[slot]);
        }
        if (texture == nullptr) {
            texture = textures.DefaultTexture(slot);
            flags &= ~(1u << slot);  // 缺图就关掉对应标志位，省采样
        } else {
            textureBytes_ += texture->bytes;
        }
        if (texture != nullptr) {
            gfx.WriteSrvTexture2D(texture->resource.Get(), texture->format, texture->mips,
                                  block + slot);
        }
    }

    // 双面 / 透明两个标志由 PSO 与队列决定，这里保留原值
    material.flags = flags & (kMatTwoSided | kMatTransparent | 0x0Fu);
    material.blockIndex = block;
    materials_.push_back(material);
    log::Info("材质就绪：%s（金属度 %.2f，粗糙度 %.2f，自发光 %.2f，flags=0x%02X，SRV 块 %u）",
              material.name.c_str(), material.metallic, material.roughness,
              material.emissiveScale, material.flags, material.blockIndex);
    return materials_.back();
}

const Material* MaterialTable::Find(const std::string& name) const {
    for (const Material& material : materials_) {
        if (material.name == name) return &material;
    }
    return nullptr;
}

} // namespace gfx
} // namespace lantern

#endif // _WIN32
