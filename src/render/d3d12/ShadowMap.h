#pragma once
// =============================================================================
// ShadowMap.h —— 单级联方向光阴影（render-spec/02 第 8 节）
// 2048² D32_FLOAT，正交投影覆盖 36×36 m，光源矩阵 = view * proj * 偏置。
// 阴影 pass 只画不透明物体、双面、带深度偏置；3×3 PCF 在 Pbr.hlsl 里做。
// =============================================================================
#if defined(_WIN32)

#include "D3D12Common.h"
#include "GfxDevice.h"

#include "../../core/SceneTypes.h"

namespace lantern {
namespace gfx {

class ShadowMap {
public:
    void Init(GfxDevice& gfx, const SceneDefinition& scene);
    void Shutdown();

    void UpdateMatrices(const SceneDefinition& scene);
    const Mat4& ViewProj() const { return viewProj_; }

    void BeginPass(ID3D12GraphicsCommandList* list, GfxDevice& gfx);
    void EndPass(ID3D12GraphicsCommandList* list, GfxDevice& gfx);

    bool Enabled() const { return enabled_; }
    void SetEnabled(bool enabled) { enabled_ = enabled; }

private:
    Mat4 viewProj_ = Mat4::Identity();
    bool enabled_ = true;
    D3D12_RESOURCE_STATES state_ = D3D12_RESOURCE_STATE_DEPTH_WRITE;
};

} // namespace gfx
} // namespace lantern

#endif // _WIN32
