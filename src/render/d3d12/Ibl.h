#pragma once
// =============================================================================
// Ibl.h —— 环境光照预计算（render-spec/02 第 7 节）
//   S1 解码 .hdr（CPU）→ equirect 纹理（TextureLoader 负责）
//   S2 compute：equirect → envCube mip0（6 面一次 Dispatch，z = 6）
//   S3 compute：envCube → prefilterCube（GGX 重要性采样，128→2 共 7 级）
//   S4 compute：envCube → irradianceCube（32²，余弦加权）
//   S5 跳过 envCube 的 mip 链：天空背景与预过滤都只采样 mip0，
//      少一整类 UAV/SRV 子资源屏障风险，显存也更省（详见 README「与规格的差异」）。
// 没有 HDRI 时退到程序化夜空（规格 7.5），后续 S3/S4 完全复用。
// =============================================================================
#if defined(_WIN32)

#include <string>

#include "D3D12Common.h"
#include "GfxDevice.h"
#include "Pipeline.h"
#include "TextureLoader.h"

#include "../../core/SceneTypes.h"

namespace lantern {
namespace gfx {

class Ibl {
public:
    void Init(GfxDevice& gfx, Pipeline& pipeline, TextureLoader& textures,
              const SceneDefinition& scene);
    void Shutdown();

    ID3D12Resource* EnvCube() const { return envCube_.Get(); }
    ID3D12Resource* Prefilter() const { return prefilterCube_.Get(); }
    ID3D12Resource* Irradiance() const { return irradianceCube_.Get(); }
    bool Procedural() const { return procedural_; }
    bool Ready() const { return envCube_ != nullptr; }

private:
    void Bake(GfxDevice& gfx, Pipeline& pipeline, TextureLoader& textures,
              const TextureResource* equirect, bool procedural);

    ComPtr<ID3D12Resource> envCube_;
    ComPtr<ID3D12Resource> prefilterCube_;
    ComPtr<ID3D12Resource> irradianceCube_;
    bool procedural_ = false;
};

} // namespace gfx
} // namespace lantern

#endif // _WIN32
