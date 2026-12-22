#pragma once
// =============================================================================
// PostProcess.h —— Bloom / ACES 色调映射 / FXAA（render-spec/02 第 9、10 节）
// pass 顺序：HDR → BloomDown×5 → BloomUp×4 → Tonemap(LDR) → FXAA(后台缓冲)
// 输入描述符表用 6 个**预建**的 4 连块（每个源一张），运行时不 CopyDescriptors。
// =============================================================================
#if defined(_WIN32)

#include "D3D12Common.h"
#include "GfxDevice.h"
#include "Pipeline.h"

namespace lantern {
namespace gfx {

class PostProcess {
public:
    struct Settings {
        float exposureEV = 0.0f;      // 场景曝光（EV），内部换算 2^EV
        float bloomThreshold = 1.0f;  // 线性 HDR 阈值
        float bloomStrength = 0.08f;  // 夜景别开太大，否则糊
        float knee = 0.5f;
        float fxaaSubpix = 0.75f;
        float fxaaEdge = 0.166f;
        bool bloomEnabled = true;
        bool fxaaEnabled = true;
    };

    void Init(GfxDevice& gfx, Pipeline& pipeline);
    void Shutdown();

    // 从 HDR 目标跑完整条链，最后写入后台缓冲（供 ImGui 继续叠加）
    void Draw(GfxDevice& gfx, Pipeline& pipeline, const Settings& settings);

    // 离屏目标（HDR/LDR/Bloom）被重建后必须调用：输入块里存的是它们的描述符副本，
    // 资源换了而描述符不重写，就会采样到已释放资源（表现为整屏纯黑、HUD 正常）。
    void RebuildInputBlocks(GfxDevice& gfx) { CreateInputBlocks(gfx); }

private:
    void CreateInputBlocks(GfxDevice& gfx);
    void SetViewport(ID3D12GraphicsCommandList* list, UINT width, UINT height) const;
    void DrawFullscreen(ID3D12GraphicsCommandList* list) const;

    UINT blockHdr_ = 0;
    UINT blockLdr_ = 0;
    UINT blockBloom_[kBloomMipCount] = {0, 0, 0, 0, 0};
};

} // namespace gfx
} // namespace lantern

#endif // _WIN32
