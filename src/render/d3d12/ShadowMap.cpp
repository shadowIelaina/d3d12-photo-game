// =============================================================================
// ShadowMap.cpp —— 光源矩阵与 pass 前后状态切换
// =============================================================================
#if defined(_WIN32)

#include "ShadowMap.h"

#include "LanternRenderMath.h"

namespace lantern {
namespace gfx {
namespace {

constexpr float kShadowHalfExtent = 18.0f;  // 覆盖 30×30 地台 + 角色活动半径
constexpr float kShadowNear = 1.0f;
constexpr float kShadowFar = 60.0f;
constexpr float kLightDistance = 30.0f;

} // namespace

void ShadowMap::Init(GfxDevice& gfx, const SceneDefinition& scene) {
    state_ = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    enabled_ = true;
    UpdateMatrices(scene);
    log::Info("阴影：%u² 正交投影，半宽 %.1f m，near %.1f / far %.1f，光源方向 (%.2f, %.2f, %.2f)",
              kShadowMapSize, kShadowHalfExtent, kShadowNear, kShadowFar,
              scene.lightDirection.x, scene.lightDirection.y, scene.lightDirection.z);
    (void)gfx;
}

void ShadowMap::UpdateMatrices(const SceneDefinition& scene) {
    // 场景中心固定为原点（灰盒地台中心），覆盖范围足够
    const Vec3 center(0.0f, 0.0f, 0.0f);
    const Vec3 lightDir = Normalize(scene.lightDirection);
    const Vec3 lightPos = center - lightDir * kLightDistance;
    const Mat4 view = LookToLH(lightPos, lightDir, Vec3(0.0f, 1.0f, 0.0f));
    const Mat4 proj = OrthoLH(-kShadowHalfExtent, kShadowHalfExtent, -kShadowHalfExtent,
                              kShadowHalfExtent, kShadowNear, kShadowFar);
    viewProj_ = view * proj * ShadowBiasMatrix();
}

void ShadowMap::BeginPass(ID3D12GraphicsCommandList* list, GfxDevice& gfx) {
    if (!enabled_) return;
    // 同态转换（DEPTH_WRITE → DEPTH_WRITE）是非法屏障，第一帧就会踩到：
    // 阴影图创建时本来就是 DEPTH_WRITE，这里必须跳过
    if (state_ != D3D12_RESOURCE_STATE_DEPTH_WRITE) {
        D3D12_RESOURCE_BARRIER barrier = TransitionBarrier(
            gfx.ShadowMap(), state_, D3D12_RESOURCE_STATE_DEPTH_WRITE);
        list->ResourceBarrier(1, &barrier);
        state_ = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE dsv = gfx.ShadowDsv();
    list->OMSetRenderTargets(0, nullptr, FALSE, &dsv);
    D3D12_VIEWPORT viewport{0.0f, 0.0f, static_cast<float>(kShadowMapSize),
                            static_cast<float>(kShadowMapSize), 0.0f, 1.0f};
    D3D12_RECT scissor{0, 0, static_cast<LONG>(kShadowMapSize), static_cast<LONG>(kShadowMapSize)};
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &scissor);
    list->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
}

void ShadowMap::EndPass(ID3D12GraphicsCommandList* list, GfxDevice& gfx) {
    if (!enabled_) return;
    if (state_ == D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE) return;
    D3D12_RESOURCE_BARRIER barrier =
        TransitionBarrier(gfx.ShadowMap(), D3D12_RESOURCE_STATE_DEPTH_WRITE,
                          D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    list->ResourceBarrier(1, &barrier);
    state_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
}

void ShadowMap::Shutdown() {
    state_ = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    enabled_ = true;
}

} // namespace gfx
} // namespace lantern

#endif // _WIN32
