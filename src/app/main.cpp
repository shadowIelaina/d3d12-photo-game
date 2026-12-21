// =============================================================================
// main.cpp —— 程序入口（Windows）
// 诊断约定：任何异常/崩溃都先写 lantern.log，再弹窗，最后带退出码结束。
// =============================================================================
#if defined(_WIN32)

#include <windows.h>

#include <cstdio>
#include <exception>
#include <string>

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

// 命令行开关：--no-imgui 跳过全部 ImGui 渲染（保留窗口与场景），用于隔离 UI 嫌疑
bool HasNoImGuiFlag() {
    const std::wstring commandLine = GetCommandLineW();
    return commandLine.find(L"--no-imgui") != std::wstring::npos;
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCmd) {
    lantern::log::Init();
    SetUnhandledExceptionFilter(&CrashFilter);
    const bool noImgui = HasNoImGuiFlag();
    lantern::log::Info("wWinMain 进入（--no-imgui：%s）", noImgui ? "开" : "关");

    int exitCode = 0;
    try {
        lantern::app::Win32App app;
        exitCode = app.Run(instance, showCmd, noImgui);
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
