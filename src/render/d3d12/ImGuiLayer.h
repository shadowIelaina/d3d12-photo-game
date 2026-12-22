#pragma once
// =============================================================================
// ImGuiLayer.h —— ImGui 初始化 + HUD
// HUD 只消费 SessionSnapshot，并通过 GameSession 的语义化接口触发操作。
// =============================================================================
#if defined(_WIN32)

#include "AppSettings.h"
#include "GfxDevice.h"
#include "Renderer.h"

#include "../../core/GameSession.h"

namespace lantern {
namespace gfx {

class ImGuiLayer {
public:
    bool Init(HWND hwnd, GfxDevice& gfx);
    void Shutdown();

    void NewFrame();
    void Draw(GameSession& session, const SessionSnapshot& snapshot, GfxDevice& gfx,
              AppSettings& settings, RenderToggles& toggles, const RenderStats& stats);

    // 设置面板里点了"重绑定"后，由 Win32 层读走并等待下一个按键
    int PendingRebindAction() const { return pendingRebind_; }
    void CancelRebind() { pendingRebind_ = -1; }

private:
    void LoadFonts();
    void ApplyStyle();
    void DrawHud(GameSession& session, const SessionSnapshot& snapshot);
    void DrawOverlay(const SessionSnapshot& snapshot);
    void DrawSettingsWindow(GameSession& session, AppSettings& settings, RenderToggles& toggles,
                            const RenderStats& stats);

    bool fontLoaded_ = false;
    bool heapBindLogged_ = false;
    bool showSettings_ = false;
    int pendingRebind_ = -1;
};

} // namespace gfx
} // namespace lantern

#endif // _WIN32
