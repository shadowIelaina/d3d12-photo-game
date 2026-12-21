#pragma once
// =============================================================================
// Win32App.h —— Windows 入口、消息循环、输入采集、帧驱动
// =============================================================================
#if defined(_WIN32)

#include <memory>

#include "GfxDevice.h"
#include "ImGuiLayer.h"
#include "Renderer.h"

namespace lantern {
namespace app {

class Win32App {
public:
    int Run(HINSTANCE instance, int showCmd);

private:
    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

    bool CreateAppWindow(HINSTANCE instance, int showCmd);
    bool Initialize();
    void Tick(float dt);
    void UpdateSessionInput(float dt);
    void HandleActionKeys();
    void UpdateMouseCapture();
    void Shutdown();

    bool IsKeyDown(int virtualKey) const;
    bool WasKeyPressed(int virtualKey);
    POINT ClientCenter() const;

    HWND hwnd_ = nullptr;
    gfx::GfxDevice gfx_;
    gfx::Renderer renderer_;
    gfx::ImGuiLayer ui_;
    std::unique_ptr<GameSession> session_;

    bool running_ = true;
    bool minimized_ = false;
    bool initialized_ = false;
    bool capturingMouse_ = false;

    LARGE_INTEGER frequency_{};
    LARGE_INTEGER lastTick_{};
    float pendingZoom_ = 0.0f;
    bool keyDown_[256] = {false};
};

} // namespace app
} // namespace lantern

#endif // _WIN32
