// =============================================================================
// ImGuiLayer.cpp —— ImGui 初始化与 HUD 实现
// =============================================================================
#if defined(_WIN32)

#include "ImGuiLayer.h"

#include <cstdio>

#include "imgui.h"
#include "imgui_impl_dx12.h"
#include "imgui_impl_win32.h"

namespace lantern {
namespace gfx {
namespace {

void SrvDescriptorAlloc(ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE* cpuHandle,
                        D3D12_GPU_DESCRIPTOR_HANDLE* gpuHandle) {
    auto* device = static_cast<GfxDevice*>(info->UserData);
    const GfxDevice::SrvAllocation allocation = device->AllocateSrv();
    *cpuHandle = allocation.cpu;
    *gpuHandle = allocation.gpu;
}

void SrvDescriptorFree(ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE,
                       D3D12_GPU_DESCRIPTOR_HANDLE) {
    // 字体描述符数量固定，随堆一起销毁，无需单独回收
}

ImVec4 StateColor(EGameState state) {
    switch (state) {
        case EGameState::Explore: return ImVec4(0.45f, 0.78f, 0.55f, 1.0f);
        case EGameState::Aim: return ImVec4(1.00f, 0.72f, 0.30f, 1.0f);
        case EGameState::Shot: return ImVec4(1.00f, 0.95f, 0.85f, 1.0f);
        case EGameState::Result: return ImVec4(0.45f, 0.75f, 0.95f, 1.0f);
        case EGameState::Pause: return ImVec4(0.65f, 0.65f, 0.70f, 1.0f);
        default: return ImVec4(1, 1, 1, 1);
    }
}

void Bar(const char* label, float value, const ImVec4& color) {
    char overlay[64] = {0};
    std::snprintf(overlay, sizeof(overlay), "%s  %.0f%%", label, Clamp01(value) * 100.0f);
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, color);
    ImGui::ProgressBar(Clamp01(value), ImVec2(-1.0f, 18.0f), overlay);
    ImGui::PopStyleColor();
}

} // namespace

bool ImGuiLayer::Init(HWND hwnd, GfxDevice& gfx) {
    log::Info("ImGui 初始化：创建上下文");
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;  // 不写 imgui.ini，避免工作目录污染

    LoadFonts();
    ApplyStyle();

    if (!ImGui_ImplWin32_Init(hwnd)) {
        log::Error("ImGui Win32 后端初始化失败");
        log::ShowMessageBox("ImGui 初始化失败", "ImGui_ImplWin32_Init 返回失败。\n详细信息见 lantern.log。");
        return false;
    }

    ImGui_ImplDX12_InitInfo info{};
    info.Device = gfx.Device();
    info.CommandQueue = gfx.Queue();
    info.NumFramesInFlight = static_cast<int>(GfxDevice::kFrameCount);
    info.RTVFormat = gfx.BackBufferFormat();
    info.DSVFormat = gfx.DepthFormat();
    info.UserData = &gfx;
    info.SrvDescriptorHeap = gfx.SrvHeap();
    info.SrvDescriptorAllocFn = &SrvDescriptorAlloc;
    info.SrvDescriptorFreeFn = &SrvDescriptorFree;
    if (!ImGui_ImplDX12_Init(&info)) {
        log::Error("ImGui DX12 后端初始化失败");
        log::ShowMessageBox("ImGui 初始化失败", "ImGui_ImplDX12_Init 返回失败。\n详细信息见 lantern.log。");
        return false;
    }

    log::Info("ImGui 初始化完成（中文字体：%s）", fontLoaded_ ? "已加载" : "未找到，使用默认字体");
    return true;
}

void ImGuiLayer::LoadFonts() {
    ImGuiIO& io = ImGui::GetIO();
    const char* candidates[] = {
        "C:\\Windows\\Fonts\\msyh.ttc",     // 微软雅黑
        "C:\\Windows\\Fonts\\msyhbd.ttc",
        "C:\\Windows\\Fonts\\simhei.ttf",   // 黑体
        "C:\\Windows\\Fonts\\simsun.ttc",   // 宋体
    };
    for (const char* path : candidates) {
        if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) continue;
        ImFontConfig config;
        config.OversampleH = 2;
        config.OversampleV = 1;
        if (io.Fonts->AddFontFromFileTTF(path, 18.0f, &config,
                                         io.Fonts->GetGlyphRangesChineseSimplifiedCommon()) !=
            nullptr) {
            fontLoaded_ = true;
            log::Info("中文字体加载成功：%s", path);
            return;
        }
    }
    io.Fonts->AddFontDefault();
    fontLoaded_ = false;
    log::Warn("未找到可用的中文字体，回退默认字体（HUD 中文可能显示为方块）");
}

void ImGuiLayer::ApplyStyle() {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 6.0f;
    style.FrameRounding = 4.0f;
    style.GrabRounding = 4.0f;
    style.WindowBorderSize = 1.0f;
    style.FrameBorderSize = 0.0f;
    style.ItemSpacing = ImVec2(8.0f, 6.0f);
    style.WindowPadding = ImVec2(12.0f, 10.0f);

    ImVec4* colors = style.Colors;
    colors[ImGuiCol_WindowBg] = ImVec4(0.07f, 0.08f, 0.10f, 0.92f);
    colors[ImGuiCol_Border] = ImVec4(0.95f, 0.72f, 0.32f, 0.35f);
    colors[ImGuiCol_TitleBg] = ImVec4(0.10f, 0.11f, 0.14f, 1.00f);
    colors[ImGuiCol_TitleBgActive] = ImVec4(0.14f, 0.14f, 0.17f, 1.00f);
    colors[ImGuiCol_Button] = ImVec4(0.90f, 0.62f, 0.24f, 0.85f);
    colors[ImGuiCol_ButtonHovered] = ImVec4(1.00f, 0.74f, 0.34f, 0.95f);
    colors[ImGuiCol_ButtonActive] = ImVec4(0.80f, 0.52f, 0.18f, 1.00f);
    colors[ImGuiCol_SliderGrab] = ImVec4(1.00f, 0.74f, 0.34f, 1.00f);
}

void ImGuiLayer::Shutdown() {
    ImGui_ImplDX12_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
}

void ImGuiLayer::NewFrame() {
    ImGui_ImplWin32_NewFrame();
    ImGui_ImplDX12_NewFrame();
    ImGui::NewFrame();
}

void ImGuiLayer::Draw(GameSession& session, const SessionSnapshot& snapshot, GfxDevice& gfx) {
    DrawHud(session, snapshot);
    DrawOverlay(snapshot);

    ImGui::Render();

    // 关键：这一版 ImGui 的 DX12 后端（1.91.x）不再替调用方绑定描述符堆，
    // 必须由应用自己 SetDescriptorHeaps，否则 SetGraphicsRootDescriptorTable(1, 字体 SRV)
    // 指向一个没有绑定的堆：字体采样取不到数据 → HUD 整块不显示，
    // 驱动在后续提交时也可能因为非法描述符而崩在 UMD 里。
    ID3D12DescriptorHeap* heaps[] = {gfx.SrvHeap()};
    gfx.CommandList()->SetDescriptorHeaps(1, heaps);
    if (!heapBindLogged_) {
        heapBindLogged_ = true;
        log::Info("ImGui 渲染：已绑定 SRV 描述符堆 %p（1 个堆，含字体 SRV）",
                  static_cast<void*>(gfx.SrvHeap()));
    }

    ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), gfx.CommandList());
}

void ImGuiLayer::DrawHud(GameSession& session, const SessionSnapshot& snapshot) {
    ImGui::SetNextWindowPos(ImVec2(16.0f, 16.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(420.0f, 0.0f), ImGuiCond_FirstUseEver);
    ImGui::Begin(u8"提灯者 · 灰盒垂直切片", nullptr, ImGuiWindowFlags_NoCollapse);

    const SceneDefinition& scene = session.Scene();
    ImGui::TextDisabled(u8"场景：%s　作者：%s", scene.displayName.c_str(), scene.author.c_str());
    ImGui::Text(u8"状态：");
    ImGui::SameLine();
    ImGui::TextColored(StateColor(snapshot.state), u8"%s", StateLabel(snapshot.state));
    ImGui::SameLine();
    ImGui::TextDisabled(u8"｜FOV %.1f°", snapshot.fov);

    // ---- 四条实时进度条 ----
    ImGui::Separator();
    ImGui::TextDisabled(u8"实时判定进度");
    if (snapshot.hasResult) {
        // 出分后展示快门瞬间冻结的进度条，避免玩家看到"分数与条不一致"
        const auto& bars = snapshot.result.bars;
        Bar(u8"距离", bars[0], ImVec4(0.95f, 0.72f, 0.32f, 1.0f));
        Bar(u8"朝向", bars[1], ImVec4(0.42f, 0.78f, 0.95f, 1.0f));
        Bar(u8"入框", bars[2], ImVec4(0.48f, 0.85f, 0.55f, 1.0f));
        Bar(u8"时机", bars[3], ImVec4(0.85f, 0.55f, 0.95f, 1.0f));
    } else {
        Bar(u8"距离", snapshot.bars.distance, ImVec4(0.95f, 0.72f, 0.32f, 1.0f));
        Bar(u8"朝向", snapshot.bars.azimuth, ImVec4(0.42f, 0.78f, 0.95f, 1.0f));
        Bar(u8"入框", snapshot.bars.framing, ImVec4(0.48f, 0.85f, 0.55f, 1.0f));
        Bar(u8"时机", snapshot.bars.timing, ImVec4(0.85f, 0.55f, 0.95f, 1.0f));
    }

    if (snapshot.state == EGameState::Aim || snapshot.state == EGameState::Shot) {
        ImGui::TextDisabled(u8"距进入点 %.2f / %.1f 米", snapshot.aimAnchorDistance,
                            session.Config().adjustRadius);
    }

    ImGui::Separator();

    // ---- 状态相关操作 ----
    switch (snapshot.state) {
        case EGameState::Explore: {
            if (snapshot.canEnterPhoto) {
                ImGui::TextColored(ImVec4(0.48f, 0.90f, 0.60f, 1.0f), u8"已站上定点机位");
                if (ImGui::Button(u8"进入拍照模式（F）", ImVec2(-1.0f, 32.0f))) {
                    session.EnterAim();
                }
            } else {
                ImGui::TextWrapped(u8"走到地面光圈中央——灰盒里的固定拍摄点，站定后按 F。");
            }
            break;
        }
        case EGameState::Aim: {
            float fov = snapshot.fov;
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::SliderFloat(u8"视场角 FOV", &fov, session.Config().photoFovMin,
                                   session.Config().photoFovMax, u8"%.0f°")) {
                session.AdjustFov(fov - snapshot.fov);
            }
            if (ImGui::Button(u8"快门（空格）", ImVec2(-1.0f, 32.0f))) {
                session.Shutter();
            }
            if (ImGui::Button(u8"返回探索（Esc）", ImVec2(-1.0f, 26.0f))) {
                session.ReturnToExplore();
            }
            break;
        }
        case EGameState::Shot: {
            ImGui::TextColored(ImVec4(1.0f, 0.95f, 0.85f, 1.0f), u8"快门已按下：冻结这一帧……");
            break;
        }
        case EGameState::Result: {
            const JudgeResult& result = snapshot.result;
            if (result.success) {
                ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.35f, 1.0f), u8"评分 %.1f", result.score);
                ImGui::SameLine();
                char stars[32] = {0};
                for (int i = 0; i < 3; ++i) {
                    stars[i * 3] = static_cast<char>(0xE2);
                    stars[i * 3 + 1] = static_cast<char>(0x98);
                    stars[i * 3 + 2] = static_cast<char>(i < result.stars ? 0x85 : 0x86);
                }
                stars[9] = '\0';
                ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.35f, 1.0f), u8"%s", stars);
            } else {
                ImGui::TextColored(ImVec4(0.95f, 0.45f, 0.40f, 1.0f), u8"未通过：第 %d 步（%s）",
                                   result.failedStep + 1,
                                   result.failedStep >= 0 ? result.steps[result.failedStep].name
                                                          : u8"未知");
            }
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.92f, 0.92f, 0.95f, 1.0f));
            ImGui::TextWrapped(u8"%s", result.summary.c_str());
            ImGui::PopStyleColor();

            if (ImGui::CollapsingHeader(u8"判定明细（八步早退）")) {
                for (int i = 0; i < 8; ++i) {
                    const JudgeStepResult& step = result.steps[i];
                    const char* mark = !step.evaluated ? u8"未执行"
                                       : step.passed   ? u8"通过"
                                                       : u8"失败";
                    const ImVec4 color = !step.evaluated ? ImVec4(0.6f, 0.6f, 0.6f, 1.0f)
                                         : step.passed   ? ImVec4(0.5f, 0.85f, 0.6f, 1.0f)
                                                         : ImVec4(0.95f, 0.5f, 0.45f, 1.0f);
                    ImGui::TextColored(color, u8"%d. %s：%s", i + 1, step.name, mark);
                    if (step.evaluated && step.value != 0.0f) {
                        ImGui::SameLine();
                        ImGui::TextDisabled(u8"（%.2f %s）", step.value, step.unit);
                    }
                }
            }

            if (ImGui::Button(u8"重拍（R）", ImVec2(180.0f, 32.0f))) {
                session.Retake();
            }
            ImGui::SameLine();
            if (ImGui::Button(u8"返回探索（Esc）", ImVec2(180.0f, 32.0f))) {
                session.ReturnToExplore();
            }
            break;
        }
        case EGameState::Pause: {
            ImGui::TextColored(ImVec4(0.8f, 0.8f, 0.85f, 1.0f), u8"已暂停");
            if (ImGui::Button(u8"继续（P）", ImVec2(-1.0f, 32.0f))) {
                session.TogglePause();
            }
            break;
        }
    }

    ImGui::Separator();
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.75f, 0.75f, 0.80f, 1.0f));
    ImGui::TextWrapped(u8"%s", snapshot.hint.c_str());
    ImGui::PopStyleColor();

    if (!fontLoaded_) {
        ImGui::TextColored(ImVec4(0.95f, 0.6f, 0.4f, 1.0f),
                           u8"提示：未找到中文字体，HUD 中文可能显示为方块。");
    }

    ImGui::Separator();
    ImGui::TextDisabled(u8"WASD 移动/微调　Q/E 升降　按住右键转视角");
    ImGui::TextDisabled(u8"F 进拍照　空格 快门　R 重拍　Esc 返回　P 暂停");
    ImGui::TextDisabled(u8"%.1f FPS", ImGui::GetIO().Framerate);

    ImGui::End();
}

void ImGuiLayer::DrawOverlay(const SessionSnapshot& snapshot) {
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    const ImVec2 display = ImGui::GetIO().DisplaySize;

    if (IsPhotoState(snapshot.state)) {
        // 取景框：内缩边距 + 四角刻线 + 中心十字
        const float margin = 28.0f;
        const ImVec2 min(margin, margin);
        const ImVec2 max(display.x - margin, display.y - margin);
        const ImU32 frameColor = IM_COL32(235, 190, 95, 110);
        draw->AddRect(min, max, frameColor, 0.0f, 0, 2.0f);

        const float tick = 42.0f;
        const ImU32 tickColor = IM_COL32(245, 205, 120, 200);
        draw->AddLine(ImVec2(min.x, min.y), ImVec2(min.x + tick, min.y), tickColor, 3.0f);
        draw->AddLine(ImVec2(min.x, min.y), ImVec2(min.x, min.y + tick), tickColor, 3.0f);
        draw->AddLine(ImVec2(max.x, min.y), ImVec2(max.x - tick, min.y), tickColor, 3.0f);
        draw->AddLine(ImVec2(max.x, min.y), ImVec2(max.x, min.y + tick), tickColor, 3.0f);
        draw->AddLine(ImVec2(min.x, max.y), ImVec2(min.x + tick, max.y), tickColor, 3.0f);
        draw->AddLine(ImVec2(min.x, max.y), ImVec2(min.x, max.y - tick), tickColor, 3.0f);
        draw->AddLine(ImVec2(max.x, max.y), ImVec2(max.x - tick, max.y), tickColor, 3.0f);
        draw->AddLine(ImVec2(max.x, max.y), ImVec2(max.x, max.y - tick), tickColor, 3.0f);

        const ImVec2 center(display.x * 0.5f, display.y * 0.5f);
        draw->AddCircle(center, 6.0f, IM_COL32(245, 205, 120, 190), 16, 1.5f);
        draw->AddLine(ImVec2(center.x - 14.0f, center.y), ImVec2(center.x - 7.0f, center.y),
                      tickColor, 1.5f);
        draw->AddLine(ImVec2(center.x + 7.0f, center.y), ImVec2(center.x + 14.0f, center.y),
                      tickColor, 1.5f);
        draw->AddLine(ImVec2(center.x, center.y - 14.0f), ImVec2(center.x, center.y - 7.0f),
                      tickColor, 1.5f);
        draw->AddLine(ImVec2(center.x, center.y + 7.0f), ImVec2(center.x, center.y + 14.0f),
                      tickColor, 1.5f);
    }

    if (snapshot.state == EGameState::Shot) {
        draw->AddRectFilled(ImVec2(0, 0), display, IM_COL32(255, 250, 235, 28));
        const char* text = u8"咔嚓";
        const ImVec2 size = ImGui::CalcTextSize(text);
        draw->AddText(ImVec2((display.x - size.x) * 0.5f, display.y * 0.22f),
                      IM_COL32(255, 245, 220, 230), text);
    }
}

} // namespace gfx
} // namespace lantern

#endif // _WIN32
