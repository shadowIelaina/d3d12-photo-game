#pragma once
// =============================================================================
// Renderer.h —— 场景渲染编排（v0.3.0：PBR + IBL + 阴影 + Bloom/ACES/FXAA）
// 只读取 SessionSnapshot 与 SceneDefinition，不反向修改玩法状态。
// pass 顺序严格按 render-spec/02 第 9 节：
//   Shadow → Sky → Opaque → Transparent → Bloom Down×5 → Bloom Up×4 →
//   Tonemap → FXAA → ImGui（由 ImGuiLayer 在最后画）
// =============================================================================
#if defined(_WIN32)

#include <string>
#include <vector>

#include "GfxDevice.h"
#include "GpuMesh.h"
#include "Ibl.h"
#include "Material.h"
#include "Pipeline.h"
#include "PostProcess.h"
#include "SceneAssets.h"
#include "ShadowMap.h"
#include "TextureLoader.h"

#include "../../core/GameSession.h"
#include "../../core/MeshBuilder.h"
#include "../../core/SceneTypes.h"

namespace lantern {
namespace gfx {

// HUD 用的渲染统计与调试开关（答辩时可以现场逐层打开管线）
struct RenderStats {
    UINT drawCalls = 0;
    UINT triangles = 0;
    UINT models = 0;
    UINT materials = 0;
    UINT64 textureBytes = 0;
    UINT64 meshBytes = 0;
    UINT64 estimatedVramBytes = 0;
    bool iblProcedural = false;
    bool greyboxFallback = false;
};

struct RenderToggles {
    bool ibl = true;
    bool shadow = true;
    bool bloom = true;
    bool fxaa = true;
};

class Renderer {
public:
    struct Options {
        bool ibl = true;
        bool shadow = true;
        bool bloom = true;
        bool fxaa = true;
        // --no-assets：完全不读 assets/（材质库、道具、HDRI），
        // 用程序化灰盒跑完整帧，用来确认渲染管线其余部分是否正常
        bool skipAssets = false;
    };

    void Init(GfxDevice& gfx, const SceneDefinition& scene, const std::wstring& shaderDir,
              const std::string& assetsRoot, const Options& options);
    void Shutdown();

    // 在 GfxDevice::BeginFrame 之后、EndFrame 之前调用
    void DrawScene(GfxDevice& gfx, const SessionSnapshot& snapshot, const SceneDefinition& scene);

    // GfxDevice::Resize 之后必须调用：HDR/LDR/Bloom 会被重建，
    // 后处理输入块（SRV 320..347）里存的是旧资源的描述符副本，不重写就会采样到悬空描述符。
    void OnResize(GfxDevice& gfx);

    RenderToggles& Toggles() { return toggles_; }
    const RenderToggles& Toggles() const { return toggles_; }
    const RenderStats& Stats() const { return stats_; }

private:
    struct RenderItem {
        const GpuMesh* mesh = nullptr;
        UINT firstIndex = 0;
        UINT indexCount = 0;
        Mat4 world = Mat4::Identity();
        UINT materialBlock = kSrvDefaultMaterial;
        Vec3 baseColor{1.0f, 1.0f, 1.0f};
        float metallic = 0.0f;
        float roughness = 0.8f;
        float emissive = 0.0f;
        UINT flags = 0;
        float distance = 0.0f;
        // v0.3.10 遮挡淡出：fadeIndex 指向场景遮挡物（BuildOccluders 顺序），
        // -1 = 永不淡出（角色/地面/天空都不是道具）。fade 是当前不透明度。
        int fadeIndex = -1;
        float fade = 1.0f;
        // v0.4.0 环境表面：海面/泡泡需要切换独立 PSO；waterFoam 复用 baseColor.w
        bool isWater = false;
        bool isBubble = false;
        float waterFoam = 0.0f;
    };

    void BuildStaticMeshes(GfxDevice& gfx, const SceneDefinition& scene);
    // v0.4.0：海面 / 圆岛地板 / 泡泡网格与实例（由 SceneEnvironment 驱动）
    void BuildEnvironmentMeshes(GfxDevice& gfx, const SceneDefinition& scene);
    void RefreshBubbles(const SceneDefinition& scene, float time);
    void BuildCharacter(GfxDevice& gfx);
    void BuildPropDrawItems(GfxDevice& gfx, const SceneDefinition& scene);
    void BuildFrameConstants(GfxDevice& gfx, const SessionSnapshot& snapshot,
                             const SceneDefinition& scene, const Vec3& cameraForward);
    void RefreshCharacterItems(const SessionSnapshot& snapshot);
    void DrawShadowPass(GfxDevice& gfx);
    void DrawMainPass(GfxDevice& gfx, const SceneDefinition& scene);
    void DrawItem(GfxDevice& gfx, ID3D12GraphicsCommandList* list, const RenderItem& item);
    void SortDrawItems(const Vec3& cameraPosition);

    Pipeline pipeline_;
    TextureLoader textures_;
    MaterialTable materials_;
    SceneAssets assets_;
    Ibl ibl_;
    ShadowMap shadow_;
    PostProcess post_;

    std::vector<RenderItem> opaqueItems_;
    std::vector<RenderItem> transparentItems_;
    std::vector<RenderItem> characterItems_;
    std::vector<RenderItem> frameOpaque_;
    std::vector<RenderItem> frameTransparent_;
    std::vector<GpuMesh> landmarkMeshes_;
    GpuMesh ringMesh_;
    // v0.4.0 海洋世界
    struct BubbleSpec {
        Vec3 anchor{0.0f, 0.0f, 0.0f};  // x/z 位置锚点
        float radius = 0.5f;
        float phase = 0.0f;             // 0..1 循环相位
        float rise = 0.4f;              // 上升速度 m/s
    };
    GpuMesh oceanMesh_;
    GpuMesh islandMesh_;
    GpuMesh bubbleMesh_;
    std::vector<BubbleSpec> bubbles_;
    std::vector<RenderItem> bubbleItems_;
    static constexpr int kMaxCharacterParts = 8;
    GpuMesh characterMeshes_[kMaxCharacterParts];
    CharacterModel characterModel_;

    RenderToggles toggles_;
    RenderStats stats_;
    D3D12_GPU_VIRTUAL_ADDRESS frameCb_ = 0;
    bool initialized_ = false;
};

} // namespace gfx
} // namespace lantern

#endif // _WIN32
