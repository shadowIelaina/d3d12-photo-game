#pragma once
// =============================================================================
// ImGuiLayer.h —— ImGui 初始化 + HUD
// HUD 只消费 SessionSnapshot，并通过 GameSession 的语义化接口触发操作。
// =============================================================================
#if defined(_WIN32)

#include "GfxDevice.h"

#include "../../core/GameSession.h"

namespace lantern {
namespace gfx {

class ImGuiLayer {
public:
    bool Init(HWND hwnd, GfxDevice& gfx);
    void Shutdown();

    void NewFrame();
    void Draw(GameSession& session, const SessionSnapshot& snapshot, GfxDevice& gfx);

private:
    void LoadFonts();
    void ApplyStyle();
    void DrawHud(GameSession& session, const SessionSnapshot& snapshot);
    void DrawOverlay(const SessionSnapshot& snapshot);

    bool fontLoaded_ = false;
    bool heapBindLogged_ = false;
};

} // namespace gfx
} // namespace lantern

#endif // _WIN32
