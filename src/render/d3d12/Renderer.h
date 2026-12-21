#pragma once
// =============================================================================
// Renderer.h —— 场景渲染（灰盒 + 提灯者 + 定点光圈）
// 只读取 SessionSnapshot，不反向修改玩法状态，保证渲染与逻辑解耦。
// =============================================================================
#if defined(_WIN32)

#include <string>

#include "GfxDevice.h"
#include "GpuMesh.h"
#include "Pipeline.h"

#include "../../core/GameSession.h"
#include "../../core/MeshBuilder.h"
#include "../../core/SceneTypes.h"

namespace lantern {
namespace gfx {

class Renderer {
public:
    void Init(GfxDevice& gfx, const SceneDefinition& scene, const std::wstring& shaderPath);
    void Shutdown();

    // 在 GfxDevice::BeginFrame 之后、EndFrame 之前调用
    void DrawScene(GfxDevice& gfx, const SessionSnapshot& snapshot, const SceneDefinition& scene);

private:
    void BuildStaticMeshes(ID3D12Device* device, const SceneDefinition& scene);
    void DrawObject(ID3D12GraphicsCommandList* commandList, const GpuMesh& mesh,
                    const Mat4& world, const Vec3& color, float emissive) const;

    Pipeline pipeline_;
    GpuMesh landmarkMesh_;
    GpuMesh ringMesh_;
    static constexpr int kMaxCharacterParts = 8;
    GpuMesh characterMeshes_[kMaxCharacterParts];
    CharacterModel characterModel_;
};

} // namespace gfx
} // namespace lantern

#endif // _WIN32
