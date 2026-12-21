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

int Win32App::Run(HINSTANCE instance, int showCmd) {
    if (!CreateAppWindow(instance, showCmd)) return 1;
    if (!Initialize()) return 2;

    QueryPerformanceFrequency(&frequency_);
    QueryPerformanceCounter(&lastTick_);

    MSG message{};
    while (running_) {
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT) {
                running_ = false;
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

        Tick(dt);
    }

    Shutdown();
    return 0;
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

    gfx_.Init(hwnd_, width, height);
    if (!ui_.Init(hwnd_, gfx_)) return false;

    const SceneDefinition* scene = FindScene("greybox_01");
    if (scene == nullptr) {
        MessageBoxW(hwnd_, L"找不到内置灰盒场景 greybox_01", L"启动失败", MB_OK | MB_ICONERROR);
        return false;
    }
    session_ = std::make_unique<GameSession>(*scene);
    session_->SetAspectRatio(gfx_.Aspect());

    const std::wstring shaderPath = ExecutableDirectory() + L"\\shaders\\Scene.hlsl";
    renderer_.Init(gfx_, *scene, shaderPath);

    initialized_ = true;
    return true;
}

void Win32App::Tick(float dt) {
    session_->SetAspectRatio(gfx_.Aspect());

    ui_.NewFrame();
    UpdateSessionInput(dt);
    HandleActionKeys();

    const SessionSnapshot snapshot = session_->BuildSnapshot();

    gfx_.BeginFrame();
    renderer_.DrawScene(gfx_, snapshot, session_->Scene());
    ui_.Draw(*session_, snapshot, gfx_);
    gfx_.EndFrame(true);

    // 冻结帧已经真正上屏，才允许状态机离开 Shot
    session_->NotifyFrameRendered();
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
    renderer_.Shutdown();
    ui_.Shutdown();
    gfx_.Shutdown();
    session_.reset();
    initialized_ = false;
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
    if (ImGui_ImplWin32_WndProcHandler(hwnd, message, wParam, lParam)) {
        // ImGui 已消费该消息，但我们仍需要处理窗口大小/滚轮/销毁
    }

    switch (message) {
        case WM_SIZE: {
            const UINT width = LOWORD(lParam);
            const UINT height = HIWORD(lParam);
            minimized_ = (wParam == SIZE_MINIMIZED) || width == 0 || height == 0;
            if (!minimized_ && initialized_) {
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
            PostQuitMessage(0);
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
