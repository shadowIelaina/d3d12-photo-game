#pragma once
// =============================================================================
// Win32App.h —— Windows 入口、消息循环、输入采集、帧驱动
// =============================================================================
#if defined(_WIN32)

#include <memory>
#include <string>

#include "AppSettings.h"
#include "GfxDevice.h"
#include "ImGuiLayer.h"
#include "Renderer.h"

namespace lantern {
namespace app {

class Win32App {
public:
    // noImgui = true 时跳过全部 ImGui 初始化与渲染，只保留窗口与场景
    // ibl/shadow/bloom/fxaa 用于答辩时逐层拆管线；assetsRoot 为空则用 exe 同级 assets
    // debugLayer = true 会在设备创建前启用 D3D12 调试层并把 InfoQueue 消息写进日志
    // skipAssets = true 完全不读 assets/，用程序化灰盒跑完整帧
    // sceneId = 启动场景 id（默认 greybox_01；香波地群岛 = sabaody_01）
    int Run(HINSTANCE instance, int showCmd, bool noImgui, bool ibl, bool shadow, bool bloom,
            bool fxaa, bool debugLayer, bool skipAssets, const std::string& assetsRoot,
            const std::string& sceneId);

private:
    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

    bool CreateAppWindow(HINSTANCE instance, int showCmd);
    bool Initialize();
    bool LoadScene(const std::string& sceneId);
    void SwitchScene(const std::string& sceneId);
    void CycleScene(int delta);
    void Tick(float dt);
    void LoadSettings();
    void SaveSettings();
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
    bool uiReady_ = false;          // ImGui 上下文就绪后才允许转发窗口消息
    bool noImgui_ = false;          // --no-imgui：完全跳过 ImGui
    bool debugLayer_ = false;       // --debug-layer：设备创建前启用 D3D12 调试层
    gfx::Renderer::Options renderOptions_;  // --no-ibl / --no-shadow / --no-bloom / --no-fxaa / --no-assets
    std::string assetsRoot_;        // --assets，默认 exe 同级 assets
    std::string sceneId_ = "greybox_01";  // 当前场景 id
    std::string initialSceneId_ = "greybox_01";  // --scene
    AppSettings settings_;          // 键位 / 灵敏度 / 肩偏移 / 臂长（lantern.ini）
    int lastKeyDownVk_ = -1;        // 最近一次按键，用于重绑定
    bool firstFrameLogged_ = false; // 首帧只记一次日志

    // 退出诊断：原因与退出码最终会写进 lantern.log
    int exitCode_ = 0;
    std::string exitReason_ = "未设置";
    unsigned long long frameCount_ = 0;

    LARGE_INTEGER frequency_{};
    LARGE_INTEGER lastTick_{};
    float pendingZoom_ = 0.0f;
    bool keyDown_[256] = {false};
};

} // namespace app
} // namespace lantern

#endif // _WIN32
