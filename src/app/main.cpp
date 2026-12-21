// =============================================================================
// main.cpp —— 程序入口（Windows）
// =============================================================================
#if defined(_WIN32)

#include <windows.h>

#include <exception>

#include "Win32App.h"

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCmd) {
    try {
        lantern::app::Win32App app;
        return app.Run(instance, showCmd);
    } catch (const std::exception& error) {
        MessageBoxA(nullptr, error.what(), "启动失败", MB_ICONERROR | MB_OK);
        return -1;
    }
}

#endif // _WIN32
