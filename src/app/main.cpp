// =============================================================================
// main.cpp —— 程序入口（Windows）
// 诊断约定：任何异常/崩溃都先写 lantern.log，再弹窗，最后带退出码结束。
// v0.3.0 新增命令行开关（答辩时用来逐层拆管线）：
//   --no-imgui      跳过全部 ImGui（保留窗口 + 场景）
//   --no-ibl        关 IBL（只留方向光，看环境光贡献）
//   --no-shadow     关阴影
//   --no-bloom      关 Bloom
//   --no-fxaa       关 FXAA
//   --assets <dir>  指定资源目录（默认 exe 同级 assets）
// v0.3.2 新增（排查 Close 返回 E_INVALIDARG 用）：
//   --debug-layer   设备创建前启用 D3D12 调试层，InfoQueue 消息逐条写日志（默认关）
//   --no-assets     完全不读 assets/，用程序化灰盒跑完整帧
//   --scene <id>    启动时选择场景（默认 greybox_01；香波地群岛 = sabaody_01）
// =============================================================================
#if defined(_WIN32)

#include <windows.h>

#include <cstdio>
#include <exception>
#include <string>
#include <vector>

#include "CrashDump.h"
#include "Log.h"
#include "Win32App.h"

namespace {

// 未处理的 SEH 异常（访问冲突、除零、栈溢出等）会绕过 C++ catch，
// 这里统一兜底：写 minidump + 符号化调用栈 + 弹窗，然后让系统终止进程。
LONG WINAPI CrashFilter(EXCEPTION_POINTERS* info) {
    DWORD code = 0;
    void* address = nullptr;
    if (info != nullptr && info->ExceptionRecord != nullptr) {
        code = info->ExceptionRecord->ExceptionCode;
        address = info->ExceptionRecord->ExceptionAddress;
    }

    // 1. 转储 + 符号化（内部会写好日志的 ERROR / 栈帧）
    lantern::log::WriteCrashDump(info, "未处理的 SEH 异常");

    // 2. 弹窗（放在转储之后，防止用户点确定前磁盘上什么都没写）
    char buffer[512] = {0};
    std::snprintf(buffer, sizeof(buffer),
                  "未处理的结构化异常：异常码 0x%08X，地址 %p\n\n"
                  "崩溃转储已写入 exe 同目录 lantern.dmp\n"
                  "符号化调用栈已写入 lantern.log（最后一段「崩溃调用栈」）。",
                  static_cast<unsigned int>(code), address);
    lantern::log::ShowMessageBox("程序崩溃", buffer);
    lantern::log::Shutdown();
    return EXCEPTION_EXECUTE_HANDLER;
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

std::vector<std::wstring> TokenizeCommandLine() {
    std::vector<std::wstring> tokens;
    const std::wstring line = GetCommandLineW();
    std::wstring current;
    bool inQuotes = false;
    for (size_t i = 0; i < line.size(); ++i) {
        const wchar_t c = line[i];
        if (c == L'"') {
            inQuotes = !inQuotes;
            continue;
        }
        if (!inQuotes && (c == L' ' || c == L'\t')) {
            if (!current.empty()) {
                tokens.push_back(current);
                current.clear();
            }
            continue;
        }
        current.push_back(c);
    }
    if (!current.empty()) tokens.push_back(current);
    return tokens;
}

struct LaunchOptions {
    bool noImgui = false;
    bool ibl = true;
    bool shadow = true;
    bool bloom = true;
    bool fxaa = true;
    bool debugLayer = false;  // --debug-layer
    bool skipAssets = false;  // --no-assets
    std::string assetsRoot;   // 空 = exe 同级 assets
    std::string sceneId = "greybox_01";  // --scene
};

LaunchOptions ParseCommandLine() {
    LaunchOptions options;
    const std::vector<std::wstring> tokens = TokenizeCommandLine();
    for (size_t i = 0; i < tokens.size(); ++i) {
        const std::wstring& token = tokens[i];
        if (token == L"--no-imgui") {
            options.noImgui = true;
        } else if (token == L"--no-ibl") {
            options.ibl = false;
        } else if (token == L"--no-shadow") {
            options.shadow = false;
        } else if (token == L"--no-bloom") {
            options.bloom = false;
        } else if (token == L"--no-fxaa") {
            options.fxaa = false;
        } else if (token == L"--debug-layer") {
            options.debugLayer = true;
        } else if (token == L"--no-assets") {
            options.skipAssets = true;
        } else if (token == L"--assets" && i + 1 < tokens.size()) {
            options.assetsRoot = NarrowPath(tokens[++i]);
        } else if (token == L"--scene" && i + 1 < tokens.size()) {
            options.sceneId = NarrowPath(tokens[++i]);
        }
    }
    return options;
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCmd) {
    lantern::log::Init();
    SetUnhandledExceptionFilter(&CrashFilter);
    const LaunchOptions options = ParseCommandLine();
    lantern::log::Info("wWinMain 进入（--no-imgui：%s，--no-ibl：%s，--no-shadow：%s，"
                       "--no-bloom：%s，--no-fxaa：%s，--debug-layer：%s，--no-assets：%s，"
                       "--scene：%s）",
                       options.noImgui ? "开" : "关", options.ibl ? "关" : "开",
                       options.shadow ? "关" : "开", options.bloom ? "关" : "开",
                       options.fxaa ? "关" : "开", options.debugLayer ? "开" : "关",
                       options.skipAssets ? "开" : "关", options.sceneId.c_str());

    int exitCode = 0;
    try {
        lantern::app::Win32App app;
        exitCode = app.Run(instance, showCmd, options.noImgui, options.ibl, options.shadow,
                           options.bloom, options.fxaa, options.debugLayer, options.skipAssets,
                           options.assetsRoot, options.sceneId);
    } catch (const std::exception& error) {
        exitCode = -3;
        lantern::log::Error("捕获到未处理异常：%s", error.what());
        std::string text = "程序遇到错误：\n";
        text += error.what();
        text += "\n\n详细信息见 exe 同目录的 lantern.log。";
        lantern::log::ShowMessageBox("启动失败", text);
    } catch (...) {
        exitCode = -4;
        lantern::log::Error("捕获到未知类型的未处理异常");
        lantern::log::ShowMessageBox("启动失败",
                                     "程序遇到未知错误。\n详细信息见 exe 同目录的 lantern.log。");
    }

    lantern::log::Info("进程退出，退出码 %d", exitCode);
    lantern::log::Shutdown();
    return exitCode;
}

#endif // _WIN32
