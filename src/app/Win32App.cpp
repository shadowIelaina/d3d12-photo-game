// =============================================================================
// Win32App.cpp —— 窗口/输入/主循环
// =============================================================================
#if defined(_WIN32)

#include "Win32App.h"

#include <fstream>
#include <sstream>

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

std::string NarrowPath(const std::wstring& wide) {
    if (wide.empty()) return std::string();
    const int size = WideCharToMultiByte(CP_ACP, 0, wide.c_str(), static_cast<int>(wide.size()),
                                         nullptr, 0, nullptr, nullptr);
    if (size <= 0) return std::string();
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_ACP, 0, wide.c_str(), static_cast<int>(wide.size()), out.data(), size,
                        nullptr, nullptr);
    return out;
}

} // namespace

int Win32App::Run(HINSTANCE instance, int showCmd, bool noImgui, bool ibl, bool shadow, bool bloom,
                  bool fxaa, bool debugLayer, bool skipAssets, const std::string& assetsRoot,
                  const std::string& sceneId) {
    noImgui_ = noImgui;
    debugLayer_ = debugLayer;
    renderOptions_.ibl = ibl;
    renderOptions_.shadow = shadow;
    renderOptions_.bloom = bloom;
    renderOptions_.fxaa = fxaa;
    renderOptions_.skipAssets = skipAssets;
    assetsRoot_ = assetsRoot;
    initialSceneId_ = sceneId.empty() ? "greybox_01" : sceneId;
    if (noImgui_) log::Warn("已启用 --no-imgui：跳过全部 ImGui 初始化与渲染（仅窗口 + 场景）");
    if (skipAssets) log::Warn("已启用 --no-assets：不读 assets/，用程序化灰盒跑完整帧");
    if (debugLayer) log::Warn("已启用 --debug-layer：性能会明显下降，仅用于排查");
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
    LoadSettings();
    RECT client{};
    GetClientRect(hwnd_, &client);
    const UINT width = static_cast<UINT>(client.right - client.left);
    const UINT height = static_cast<UINT>(client.bottom - client.top);
    log::Info("窗口客户区尺寸 %ux%u，开始初始化 D3D12", width, height);

    gfx::GfxDevice::InitOptions gfxOptions;
    gfxOptions.debugLayer = debugLayer_;
    gfx_.Init(hwnd_, width, height, gfxOptions);
    if (noImgui_) {
        log::Warn("--no-imgui：跳过 ImGui 初始化（uiReady_ 保持 false，WndProc 不转发消息）");
    } else {
        if (!ui_.Init(hwnd_, gfx_)) {
            log::Error("ImGui 层初始化失败");
            return false;
        }
        uiReady_ = true;
    }

    if (assetsRoot_.empty()) {
        assetsRoot_ = NarrowPath(ExecutableDirectory()) + "\\assets";
    }
    log::Info("着色器目录：%s（exe 同级 shaders\\，含 Common.hlsli / Pbr / Shadow / Post / Ibl）",
              "shaders");
    log::Info("资源目录：%s", assetsRoot_.c_str());
    if (!LoadScene(initialSceneId_)) {
        log::Error("场景加载失败：%s", initialSceneId_.c_str());
        log::ShowMessageBox("启动失败", "场景加载失败。\n详细信息见 lantern.log。");
        return false;
    }

    initialized_ = true;
    log::Info("初始化全部完成，进入主循环");
    return true;
}

bool Win32App::LoadScene(const std::string& sceneId) {
    const SceneDefinition* scene = FindScene(sceneId);
    if (scene == nullptr) {
        log::Warn("找不到场景 %s，回退到 greybox_01", sceneId.c_str());
        scene = FindScene("greybox_01");
    }
    if (scene == nullptr) {
        log::Error("场景注册表为空：连 greybox_01 都找不到");
        return false;
    }

    session_ = std::make_unique<GameSession>(*scene);
    session_->SetAspectRatio(gfx_.Aspect());
    session_->SetArmLength(settings_.armLength);
    sceneId_ = scene->id;

    const std::wstring shaderDir = ExecutableDirectory() + L"\\shaders";
    renderer_.Init(gfx_, *scene, shaderDir, assetsRoot_, renderOptions_);
    log::Info("场景就绪：%s（id=%s，显示名=%s）", scene->id.c_str(), scene->id.c_str(),
              scene->displayName.c_str());
    return true;
}

void Win32App::SwitchScene(const std::string& sceneId) {
    if (!initialized_) return;
    if (sceneId == sceneId_) return;
    if (FindScene(sceneId) == nullptr) {
        log::Warn("场景切换失败：找不到 %s", sceneId.c_str());
        return;
    }
    const std::string previous = sceneId_;
    const gfx::RenderToggles toggles = renderer_.Toggles();
    log::Info("切换场景：%s → %s", previous.c_str(), sceneId.c_str());
    // 先等上一帧 GPU 工作完成，再释放旧场景的网格/材质/IBL，避免释放正在使用的资源。
    gfx_.WaitForGpu();
    renderer_.Shutdown();
    if (!LoadScene(sceneId)) {
        log::Error("新场景加载失败，回退到 %s", previous.c_str());
        LoadScene(previous);
    } else {
        renderer_.Toggles() = toggles;  // 保留答辩时逐层开关的状态
    }
}

void Win32App::CycleScene(int delta) {
    const std::vector<SceneDefinition>& scenes = BuiltinScenes();
    if (scenes.empty()) return;
    size_t index = 0;
    for (size_t i = 0; i < scenes.size(); ++i) {
        if (scenes[i].id == sceneId_) {
            index = i;
            break;
        }
    }
    const int count = static_cast<int>(scenes.size());
    const int next = ((static_cast<int>(index) + delta) % count + count) % count;
    SwitchScene(scenes[static_cast<size_t>(next)].id);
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

    // 设置面板请求重绑定后，下一条 WM_KEYDOWN 就是新键
    if (!noImgui_) {
        const int rebindAction = ui_.PendingRebindAction();
        if (rebindAction >= 0 && lastKeyDownVk_ > 0) {
            const int vkCode = lastKeyDownVk_;
            lastKeyDownVk_ = -1;
            ui_.CancelRebind();
            if (vkCode == vk::kEscape) {
                log::Info("按键重绑定已取消");
            } else {
                const EAction action = static_cast<EAction>(rebindAction);
                if (settings_.SetKey(action, vkCode)) {
                    SaveSettings();
                    log::Info("按键重绑定：%s → %s", ActionName(action), VirtualKeyName(vkCode));
                }
            }
        }
    }

    const SessionSnapshot snapshot = session_->BuildSnapshot();

    if (trace) log::Info("帧 %llu 阶段 3/6：GfxDevice::BeginFrame（WaitFence/Reset/清屏）", frame);
    gfx_.BeginFrame();

    if (trace) log::Info("帧 %llu 阶段 4/6：场景渲染（根常量 + draw）", frame);
    renderer_.DrawScene(gfx_, snapshot, session_->Scene());

    if (!noImgui_) {
        if (trace) log::Info("帧 %llu 阶段 5/6：ImGui Render（HUD + 取景框）", frame);
        ui_.Draw(*session_, snapshot, gfx_, settings_, renderer_.Toggles(), renderer_.Stats());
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
        // 全部走 settings_ 里的可重绑定键位
        if (IsKeyDown(settings_.Key(EAction::Forward))) input.moveForward += 1.0f;
        if (IsKeyDown(settings_.Key(EAction::Back))) input.moveForward -= 1.0f;
        if (IsKeyDown(settings_.Key(EAction::Right))) input.moveRight += 1.0f;
        if (IsKeyDown(settings_.Key(EAction::Left))) input.moveRight -= 1.0f;
        if (IsKeyDown(settings_.Key(EAction::Rise))) input.moveUp += 1.0f;
        if (IsKeyDown(settings_.Key(EAction::Lower))) input.moveUp -= 1.0f;
        input.sprint = IsKeyDown(settings_.Key(EAction::Sprint));
        input.walk = IsKeyDown(settings_.Key(EAction::Walk));
        // 边沿触发：跳跃 / 飞行开关（只在探索态生效，拍照态的 F 与空格快门不受影响）
        input.jump = WasKeyPressed(settings_.Key(EAction::Jump));
        input.toggleFly = WasKeyPressed(settings_.Key(EAction::ToggleFly));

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
            const float sign = settings_.invertLookY ? 1.0f : -1.0f;
            input.lookYaw = dx * settings_.lookSensitivity;
            input.lookPitch = dy * settings_.lookSensitivity * sign;
        }
    }

    // 滚轮：探索模式缩放弹簧臂（0.8..5 米），拍照模式调 FOV
    if (session_->State() == EGameState::Explore) {
        input.armZoom = pendingZoom_;
    } else {
        input.zoomDelta = -pendingZoom_ * session_->Config().fovStepPerNotch;
    }
    pendingZoom_ = 0.0f;

    session_->Update(dt, input);
}

void Win32App::HandleActionKeys() {
    if (GetForegroundWindow() != hwnd_) return;

    // v0.4.0：F5 / F6 在已注册场景之间循环切换（灰盒 ↔ 香波地群岛）
    if (WasKeyPressed(VK_F5)) CycleScene(-1);
    if (WasKeyPressed(VK_F6)) CycleScene(1);

    if (WasKeyPressed(settings_.Key(EAction::EnterAim))) session_->EnterAim();
    if (WasKeyPressed(settings_.Key(EAction::Shutter))) session_->Shutter();
    if (WasKeyPressed(settings_.Key(EAction::Retake))) session_->Retake();
    if (WasKeyPressed(settings_.Key(EAction::Pause))) session_->TogglePause();
    // 居中调试（规格验收用）：F3 在 HUD 上输出枢轴点的 NDC 坐标
    if (WasKeyPressed(VK_F3)) {
        const bool on = session_->ToggleCenterDebug();
        log::Info("居中调试：%s（枢轴 NDC = %.5f, %.5f）", on ? "开" : "关",
                  session_->PivotNdc().x, session_->PivotNdc().y);
    }
    if (WasKeyPressed(VK_ESCAPE)) {
        if (session_->State() == EGameState::Aim || session_->State() == EGameState::Result) {
            session_->ReturnToExplore();
        }
    }
}

void Win32App::UpdateMouseCapture() {
    // 轨道相机 / 拍照都用右键环绕，按住时抓鼠标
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

void Win32App::LoadSettings() {
    const std::wstring path = ExecutableDirectory() + L"\\lantern.ini";
    std::ifstream file(path.c_str(), std::ios::binary);
    if (!file) {
        log::Info("未找到 lantern.ini，使用默认键位与视图参数（退出时会自动生成）");
        return;
    }
    std::stringstream buffer;
    buffer << file.rdbuf();
    if (settings_.FromIni(buffer.str())) {
        log::Info("已从 lantern.ini 读取设置");
    } else {
        log::Warn("lantern.ini 存在但没有可识别项，使用默认值");
    }
}

void Win32App::SaveSettings() {
    const std::wstring path = ExecutableDirectory() + L"\\lantern.ini";
    std::ofstream file(path.c_str(), std::ios::binary | std::ios::trunc);
    if (!file) {
        log::Warn("无法写入 lantern.ini（目录只读？）");
        return;
    }
    file << settings_.ToIni();
    log::Info("设置已保存到 lantern.ini");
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
    SaveSettings();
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
                // Resize 会重建 HDR/LDR/Bloom，后处理输入块必须跟着重写，否则拉伸窗口后整屏变黑
                renderer_.OnResize(gfx_);
                if (session_) session_->SetAspectRatio(gfx_.Aspect());
            }
            return 0;
        }
        case WM_KEYDOWN: {
            // 只记录，不拦截（ImGui 已经在上面转发过了）
            lastKeyDownVk_ = static_cast<int>(wParam);
            return 0;
        }
        case WM_KILLFOCUS: {
            log::Info("窗口失去焦点：清空按键状态，避免恢复时视角跳变");
            if (capturingMouse_) {
                ShowCursor(TRUE);
                capturingMouse_ = false;
            }
            for (int i = 0; i < 256; ++i) keyDown_[i] = false;
            lastKeyDownVk_ = -1;
            return 0;
        }
        case WM_MOUSEWHEEL: {
            const float notches =
                static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) / static_cast<float>(WHEEL_DELTA);
            pendingZoom_ += notches;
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
