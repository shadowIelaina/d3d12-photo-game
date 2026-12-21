// =============================================================================
// main.cpp —— 程序入口（Windows）
// 诊断约定：任何异常/崩溃都先写 lantern.log，再弹窗，最后带退出码结束。
// =============================================================================
#if defined(_WIN32)

#include <windows.h>

#include <cstdio>
#include <exception>
#include <string>

#include "Log.h"
#include "Win32App.h"

namespace {

// 未处理的 SEH 异常（访问冲突、除零、栈溢出等）会绕过 C++ catch，
// 这里统一兜底：写日志 + 弹窗，然后让系统终止进程。
LONG WINAPI CrashFilter(EXCEPTION_POINTERS* info) {
    DWORD code = 0;
    void* address = nullptr;
    if (info != nullptr && info->ExceptionRecord != nullptr) {
        code = info->ExceptionRecord->ExceptionCode;
        address = info->ExceptionRecord->ExceptionAddress;
    }
    char buffer[512] = {0};
    std::snprintf(buffer, sizeof(buffer), "未处理的结构化异常：异常码 0x%08X，地址 %p",
                  static_cast<unsigned int>(code), address);
    lantern::log::Error("%s", buffer);

    std::string text = buffer;
    text += "\n\n程序即将关闭，详细信息见 exe 同目录的 lantern.log。";
    lantern::log::ShowMessageBox("程序崩溃", text);
    lantern::log::Shutdown();
    return EXCEPTION_EXECUTE_HANDLER;
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCmd) {
    lantern::log::Init();
    SetUnhandledExceptionFilter(&CrashFilter);
    lantern::log::Info("wWinMain 进入");

    int exitCode = 0;
    try {
        lantern::app::Win32App app;
        exitCode = app.Run(instance, showCmd);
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
