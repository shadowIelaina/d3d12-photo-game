// =============================================================================
// Win32App.cpp —— 窗口/输入/主循环
// =============================================================================
#if defined(_WIN32)

#include "Win32App.h"

#include <string>

#include "imgui.h"
#include "imgui_impl_win32.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hwnd, UINT message, WPARAM wParam,
                                                             LPARAM lParam);

namespace lantern {
namespace app {
namespace {

constexpr wchar_t kWindowClass[] = L"LanternPhotographerWindow";
constexpr int kDefaultWidth = 1600;
constexpr int kDefaultHeight = 900;
constexpr float kMouseSensitivity = 0.0022f;  // 弧度/像素

std::wstring ExecutableDirectory() {
    wchar_t buffer[MAX_PATH] = {0};
    const DWORD length = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    std::wstring path(buffer, length);
    const size_t pos = path.find_last_of(L"\\/");
    return pos == std::wstring::npos ? std::wstring() : path.substr(0, pos);
}

} // namespace

int Win32App::Run(HINSTANCE instance, int showCmd, bool noImgui) {
    noImgui_ = noImgui;
    if (noImgui_) log::Warn("已启用 --no-imgui：跳过全部 ImGui 初始化与渲染（仅窗口 + 场景）");
    log::Info("应用启动：开始创建窗口");
    if (!CreateAppWindow(instance, showCmd)) {
        exitCode_ = 1;
        exitReason_ = "窗口创建失败";
        log::Error("窗口创建失败（RegisterClassExW 或 CreateWindowExW 返回失败）");
        log::ShowMessageBox("启动失败", "无法创建游戏窗口。\n详细信息见 exe 同目录的 lantern.log。");
        log::Info("主循环未进入：原因=%s，退出码=%d", exitReason_.c_str(), exitCode_);
        return exitCode_;
    }

    if (!Initialize()) {
        exitCode_ = 2;
        exitReason_ = "初始化失败（具体步骤见日志中最后一条 ERROR）";
        log::Error("初始化失败，退出码 %d", exitCode_);
        log::Info("主循环未进入：原因=%s，退出码=%d", exitReason_.c_str(), exitCode_);
        return exitCode_;
    }

    QueryPerformanceFrequency(&frequency_);
    QueryPerformanceCounter(&lastTick_);

    MSG message{};
    while (running_) {
        if (frameCount_ < 3) log::Info("帧 %llu 阶段：消息泵（PeekMessage/DispatchMessage）",
                                       frameCount_ + 1);
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT) {
                running_ = false;
                exitReason_ = "WM_QUIT（窗口关闭）";
                exitCode_ = static_cast<int>(message.wParam);
                log::Info("收到 WM_QUIT，退出码 %d", exitCode_);
                break;
            }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        if (!running_) break;
        if (minimized_) {
            Sleep(16);
            continue;
        }

        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        float dt = static_cast<float>(now.QuadPart - lastTick_.QuadPart) /
                   static_cast<float>(frequency_.QuadPart);
        lastTick_ = now;
        dt = Clamp(dt, 0.0f, 0.1f);

        try {
            Tick(dt);
        } catch (const std::exception& error) {
            // 渲染/玩法层抛出的异常不再让窗口默默消失：先落日志、再弹窗、再按退出码结束
            exitReason_ = "渲染循环异常";
            exitCode_ = 6;
            log::Error("渲染循环异常：%s", error.what());
            log::ShowMessageBox("运行中断", std::string("渲染循环出错：\n") + error.what() +
                                                  "\n\n详细信息见 lantern.log。");
            running_ = false;
            break;
        }
    }

    log::Info("主循环退出：原因=%s，退出码=%d，累计帧数 %llu", exitReason_.c_str(), exitCode_,
              frameCount_);
    Shutdown();
    return exitCode_;
}

bool Win32App::CreateAppWindow(HINSTANCE instance, int showCmd) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &Win32App::StaticWndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kWindowClass;
    if (!RegisterClassExW(&wc)) return false;

    RECT rect{0, 0, kDefaultWidth, kDefaultHeight};
    AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);

    hwnd_ = CreateWindowExW(0, kWindowClass, L"提灯者 · 摄影灰盒切片", WS_OVERLAPPEDWINDOW,
                            CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left,
                            rect.bottom - rect.top, nullptr, nullptr, instance, this);
    if (hwnd_ == nullptr) return false;

    ShowWindow(hwnd_, showCmd);
    UpdateWindow(hwnd_);
    return true;
}

bool Win32App::Initialize() {
    RECT client{};
    GetClientRect(hwnd_, &client);
    const UINT width = static_cast<UINT>(client.right - client.left);
    const UINT height = static_cast<UINT>(client.bottom - client.top);
    log::Info("窗口客户区尺寸 %ux%u，开始初始化 D3D12", width, height);

    gfx_.Init(hwnd_, width, height);
    if (noImgui_) {
        log::Warn("--no-imgui：跳过 ImGui 初始化（uiReady_ 保持 false，WndProc 不转发消息）");
    } else {
        if (!ui_.Init(hwnd_, gfx_)) {
            log::Error("ImGui 层初始化失败");
            return false;
        }
        uiReady_ = true;
    }

    const SceneDefinition* scene = FindScene("greybox_01");
    if (scene == nullptr) {
        log::Error("找不到内置灰盒场景 greybox_01");
        log::ShowMessageBox("启动失败", "找不到内置灰盒场景 greybox_01。\n详细信息见 lantern.log。");
        return false;
    }
    session_ = std::make_unique<GameSession>(*scene);
    session_->SetAspectRatio(gfx_.Aspect());

    const std::wstring shaderPath = ExecutableDirectory() + L"\\shaders\\Scene.hlsl";
    log::Info("着色器文件：shaders\\Scene.hlsl（exe 同级目录）");
    renderer_.Init(gfx_, *scene, shaderPath);

    initialized_ = true;
    log::Info("初始化全部完成，进入主循环");
    return true;
}

void Win32App::Tick(float dt) {
    // 前 3 帧把每个阶段都写进日志：崩溃时最后一条阶段就是元凶
    const unsigned long long frame = frameCount_ + 1;
    const bool trace = frame <= 3;

    if (trace) log::Info("帧 %llu 阶段 1/6：游戏更新（输入 + 状态机）", frame);
    session_->SetAspectRatio(gfx_.Aspect());
    if (!noImgui_) {
        if (trace) log::Info("帧 %llu 阶段 2/6：ImGui NewFrame", frame);
        ui_.NewFrame();
    }
    UpdateSessionInput(dt);
    HandleActionKeys();

    const SessionSnapshot snapshot = session_->BuildSnapshot();

    if (trace) log::Info("帧 %llu 阶段 3/6：GfxDevice::BeginFrame（WaitFence/Reset/清屏）", frame);
    gfx_.BeginFrame();

    if (trace) log::Info("帧 %llu 阶段 4/6：场景渲染（根常量 + draw）", frame);
    renderer_.DrawScene(gfx_, snapshot, session_->Scene());

    if (!noImgui_) {
        if (trace) log::Info("帧 %llu 阶段 5/6：ImGui Render（HUD + 取景框）", frame);
        ui_.Draw(*session_, snapshot, gfx_);
    }

    if (trace) log::Info("帧 %llu 阶段 6/6：GfxDevice::EndFrame（提交/Present/Signal）", frame);
    gfx_.EndFrame(true);

    // 冻结帧已经真正上屏，才允许状态机离开 Shot
    session_->NotifyFrameRendered();

    ++frameCount_;
    if (!firstFrameLogged_) {
        firstFrameLogged_ = true;
        log::Info("首帧已上屏（窗口应该已经出画）");
    } else if (frameCount_ % 60 == 0) {
        const CameraState& camera = snapshot.camera;
        log::Heartbeat("心跳：第 %llu 帧，状态 %s，dt=%.2f ms，FPS≈%.1f，相机(%.2f, %.2f, %.2f)",
                       frameCount_, StateLabel(snapshot.state), dt * 1000.0f,
                       dt > 0.0f ? 1.0f / dt : 0.0f, camera.position.x, camera.position.y,
                       camera.position.z);
    }
}

void Win32App::UpdateSessionInput(float dt) {
    InputState input;
    const bool focused = GetForegroundWindow() == hwnd_;

    if (focused) {
        if (IsKeyDown('W')) input.moveForward += 1.0f;
        if (IsKeyDown('S')) input.moveForward -= 1.0f;
        if (IsKeyDown('D')) input.moveRight += 1.0f;
        if (IsKeyDown('A')) input.moveRight -= 1.0f;
        if (IsKeyDown('E')) input.moveUp += 1.0f;
        if (IsKeyDown('Q')) input.moveUp -= 1.0f;
    }

    UpdateMouseCapture();
    if (capturingMouse_) {
        POINT cursor{};
        GetCursorPos(&cursor);
        const POINT center = ClientCenter();
        const float dx = static_cast<float>(cursor.x - center.x);
        const float dy = static_cast<float>(cursor.y - center.y);
        if (dx != 0.0f || dy != 0.0f) {
            SetCursorPos(center.x, center.y);
            input.lookYaw = dx * kMouseSensitivity;
            input.lookPitch = -dy * kMouseSensitivity;
        }
    }

    input.zoomDelta = pendingZoom_;
    pendingZoom_ = 0.0f;

    session_->Update(dt, input);
}

void Win32App::HandleActionKeys() {
    if (GetForegroundWindow() != hwnd_) return;

    if (WasKeyPressed('F')) session_->EnterAim();
    if (WasKeyPressed(VK_SPACE)) session_->Shutter();
    if (WasKeyPressed('R')) session_->Retake();
    if (WasKeyPressed('P')) session_->TogglePause();
    if (WasKeyPressed(VK_ESCAPE)) {
        if (session_->State() == EGameState::Aim || session_->State() == EGameState::Result) {
            session_->ReturnToExplore();
        }
    }
}

void Win32App::UpdateMouseCapture() {
    const bool wantCapture = (GetForegroundWindow() == hwnd_) && IsKeyDown(VK_RBUTTON);
    if (wantCapture && !capturingMouse_) {
        const POINT center = ClientCenter();
        SetCursorPos(center.x, center.y);
        ShowCursor(FALSE);
        capturingMouse_ = true;
    } else if (!wantCapture && capturingMouse_) {
        ShowCursor(TRUE);
        capturingMouse_ = false;
    }
}

POINT Win32App::ClientCenter() const {
    RECT client{};
    GetClientRect(hwnd_, &client);
    POINT center{};
    center.x = (client.right - client.left) / 2;
    center.y = (client.bottom - client.top) / 2;
    ClientToScreen(hwnd_, &center);
    return center;
}

bool Win32App::IsKeyDown(int virtualKey) const {
    return (GetAsyncKeyState(virtualKey) & 0x8000) != 0;
}

bool Win32App::WasKeyPressed(int virtualKey) {
    if (virtualKey < 0 || virtualKey >= 256) return false;
    const bool down = IsKeyDown(virtualKey);
    const bool pressed = down && !keyDown_[virtualKey];
    keyDown_[virtualKey] = down;
    return pressed;
}

void Win32App::Shutdown() {
    if (!initialized_) {
        return;
    }
    log::Info("开始清理渲染/UI 资源");
    try {
        renderer_.Shutdown();
        if (!noImgui_) ui_.Shutdown();
        gfx_.Shutdown();
        session_.reset();
    } catch (const std::exception& error) {
        // 清理阶段出错不应该掩盖真正的退出原因，只记录
        log::Error("清理阶段异常（已忽略）：%s", error.what());
    }
    uiReady_ = false;
    initialized_ = false;
    log::Info("资源清理完成");
}

LRESULT CALLBACK Win32App::StaticWndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    Win32App* app = nullptr;
    if (message == WM_NCCREATE) {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
        app = static_cast<Win32App*>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
        app->hwnd_ = hwnd;
    } else {
        app = reinterpret_cast<Win32App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (app != nullptr) {
        return app->WndProc(hwnd, message, wParam, lParam);
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

LRESULT Win32App::WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    // ImGui 上下文还没建好时不能把窗口消息转发给后端：后端会访问空的 io 上下文而崩溃
    if (uiReady_ && ImGui::GetCurrentContext() != nullptr) {
        ImGui_ImplWin32_WndProcHandler(hwnd, message, wParam, lParam);
    }

    switch (message) {
        case WM_SIZE: {
            const UINT width = LOWORD(lParam);
            const UINT height = HIWORD(lParam);
            minimized_ = (wParam == SIZE_MINIMIZED) || width == 0 || height == 0;
            if (!minimized_ && initialized_) {
                log::Info("窗口尺寸变化：%ux%u", width, height);
                gfx_.Resize(width, height);
                if (session_) session_->SetAspectRatio(gfx_.Aspect());
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            const float notches =
                static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) / static_cast<float>(WHEEL_DELTA);
            pendingZoom_ -= notches * 2.0f;
            return 0;
        }
        case WM_SETCURSOR: {
            if (capturingMouse_ && LOWORD(lParam) == HTCLIENT) {
                SetCursor(nullptr);
                return TRUE;
            }
            break;
        }
        case WM_ACTIVATE: {
            if (LOWORD(wParam) == WA_INACTIVE) {
                ShowCursor(TRUE);
                capturingMouse_ = false;
            }
            break;
        }
        case WM_DESTROY: {
            running_ = false;
            if (exitReason_ == "未设置") exitReason_ = "WM_DESTROY（窗口被销毁）";
            log::Info("窗口销毁消息 WM_DESTROY");
            PostQuitMessage(exitCode_);
            return 0;
        }
        default:
            break;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

} // namespace app
} // namespace lantern

#endif // _WIN32
