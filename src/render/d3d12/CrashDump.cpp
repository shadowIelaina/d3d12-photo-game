// =============================================================================
// CrashDump.cpp —— 写 lantern.dmp + 用 dbghelp 把调用栈符号化写进日志
// 线索约定：每帧日志都有时间戳，崩溃前最后一条"阶段"日志就是元凶位置。
// =============================================================================
#if defined(_WIN32)

#include "CrashDump.h"

#include <dbghelp.h>

#include <cstdio>
#include <string>

#include "Log.h"

namespace lantern {
namespace log {
namespace {

bool g_symbolsReady = false;

std::string ExecutableDirectoryA() {
    wchar_t buffer[MAX_PATH] = {0};
    const DWORD length = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    if (length == 0) return std::string(".");
    std::wstring wide(buffer, length);
    const size_t pos = wide.find_last_of(L"\\/");
    if (pos == std::wstring::npos) return std::string(".");
    wide = wide.substr(0, pos);

    char narrow[MAX_PATH * 2] = {0};
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, narrow, sizeof(narrow), nullptr, nullptr);
    return std::string(narrow);
}

bool EnsureSymbols() {
    if (g_symbolsReady) return true;
    SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_NO_PROMPTS);
    // 搜索顺序：exe 目录（PDB 在这里）→ 当前目录
    const std::string searchPath = ExecutableDirectoryA() + ";" + ExecutableDirectoryA();
    if (!SymInitialize(GetCurrentProcess(), searchPath.c_str(), FALSE)) {
        Error("dbghelp SymInitialize 失败（GetLastError=%lu），无法符号化", GetLastError());
        return false;
    }
    g_symbolsReady = true;
    return true;
}

// 把 "模块名+0x偏移 函数名 (文件:行)" 拼成一行日志
void LogFrame(int index, DWORD64 address) {
    const HANDLE process = GetCurrentProcess();

    std::string text;
    char buffer[256] = {0};

    // 模块基址与名字
    DWORD64 moduleBase = SymGetModuleBase64(process, address);
    std::string moduleName = "?";
    if (moduleBase != 0) {
        IMAGEHLP_MODULE64 moduleInfo;
        ZeroMemory(&moduleInfo, sizeof(moduleInfo));
        moduleInfo.SizeOfStruct = sizeof(moduleInfo);
#pragma warning(push)
#pragma warning(disable : 4996)  // SymGetModuleInfo64 在部分 SDK 被标记为过时，仍然可用
        if (SymGetModuleInfo64(process, address, &moduleInfo)) {
            moduleName = moduleInfo.ModuleName;
        } else if (SymGetModuleInfo64(process, moduleBase, &moduleInfo)) {
            moduleName = moduleInfo.ModuleName;
        }
#pragma warning(pop)
    }

    // 函数名
    alignas(SYMBOL_INFO) char symbolStorage[sizeof(SYMBOL_INFO) + 256] = {0};
    SYMBOL_INFO* symbol = reinterpret_cast<SYMBOL_INFO*>(symbolStorage);
    symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
    symbol->MaxNameLen = 255;
    DWORD64 displacement = 0;
    const bool hasSymbol = SymFromAddr(process, address, &displacement, symbol) != FALSE;

    if (moduleBase != 0) {
        std::snprintf(buffer, sizeof(buffer), "#%02d %p  %s+0x%llX", index,
                      reinterpret_cast<void*>(address), moduleName.c_str(),
                      static_cast<unsigned long long>(address - moduleBase));
    } else {
        std::snprintf(buffer, sizeof(buffer), "#%02d %p  <unknown module>", index,
                      reinterpret_cast<void*>(address));
    }
    text = buffer;

    if (hasSymbol) {
        text += "  ";
        text += symbol->Name;
        if (displacement != 0) {
            std::snprintf(buffer, sizeof(buffer), "+0x%llX",
                          static_cast<unsigned long long>(displacement));
            text += buffer;
        }
    } else {
        text += "  <no pdb symbol>";
    }

    // 源码行列（有 PDB 时才有）
    IMAGEHLP_LINE64 line;
    ZeroMemory(&line, sizeof(line));
    line.SizeOfStruct = sizeof(line);
    DWORD lineDisplacement = 0;
#pragma warning(push)
#pragma warning(disable : 4996)
    if (SymGetLineFromAddr64(process, address, &lineDisplacement, &line)) {
        std::snprintf(buffer, sizeof(buffer), "  (%s:%lu)", line.FileName,
                      static_cast<unsigned long>(line.LineNumber));
        text += buffer;
    }
#pragma warning(pop)

    Info("  栈 %s", text.c_str());
}

// 用 StackWalk64 把整个调用栈打出来（最多 32 层）
void WalkStack(EXCEPTION_POINTERS* info, CONTEXT* context) {
    if (info == nullptr || context == nullptr) return;
    const HANDLE process = GetCurrentProcess();
    const HANDLE thread = GetCurrentThread();

    STACKFRAME64 frame;
    ZeroMemory(&frame, sizeof(frame));
    frame.AddrPC.Offset = context->Rip;
    frame.AddrPC.Mode = AddrModeFlat;
    frame.AddrFrame.Offset = context->Rbp;
    frame.AddrFrame.Mode = AddrModeFlat;
    frame.AddrStack.Offset = context->Rsp;
    frame.AddrStack.Mode = AddrModeFlat;

    for (int index = 0; index < 32; ++index) {
        if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, thread, &frame, context, nullptr,
                         SymFunctionTableAccess64, SymGetModuleBase64, nullptr)) {
            Info("  栈 #%02d 之后的帧不可用（StackWalk64 结束）", index);
            break;
        }
        if (frame.AddrPC.Offset == 0) {
            Info("  栈 #%02d 到达根部（空地址）", index);
            break;
        }
        LogFrame(index, frame.AddrPC.Offset);
    }
}

} // namespace

void SymbolizeAddress(void* address, const char* label) {
    if (address == nullptr) return;
    if (!EnsureSymbols()) return;
    Info("符号化 %s：", label);
    LogFrame(0, reinterpret_cast<DWORD64>(address));
}

void WriteCrashDump(EXCEPTION_POINTERS* info, const char* reason) {
    const std::string exeDir = ExecutableDirectoryA();
    const std::string dumpPath = exeDir + "\\lantern.dmp";

    // 1. 先把异常信息写日志（即使后面转储失败也留得下）
    DWORD code = 0;
    void* address = nullptr;
    if (info != nullptr && info->ExceptionRecord != nullptr) {
        code = info->ExceptionRecord->ExceptionCode;
        address = info->ExceptionRecord->ExceptionAddress;
    }
    Error("崩溃：%s；异常码 0x%08X，地址 %p", reason, static_cast<unsigned int>(code), address);
    Info("崩溃转储将写入：%s", dumpPath.c_str());

    // 2. 写 minidump（Normal + 线程/句柄信息，约几 MB）
    HANDLE file = CreateFileA(dumpPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION dumpInfo{};
        dumpInfo.ThreadId = GetCurrentThreadId();
        dumpInfo.ExceptionPointers = info;
        dumpInfo.ClientPointers = FALSE;
        const BOOL ok = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file,
                                          MiniDumpNormal, &dumpInfo, nullptr, nullptr);
        CloseHandle(file);
        if (ok) {
            Info("崩溃转储写入成功：%s", dumpPath.c_str());
        } else {
            Error("MiniDumpWriteDump 失败（GetLastError=%lu）", GetLastError());
        }
    } else {
        Error("无法创建转储文件 %s（GetLastError=%lu）", dumpPath.c_str(), GetLastError());
    }

    // 3. 符号化异常地址与调用栈
    if (EnsureSymbols()) {
        Info("---- 崩溃调用栈（PDB 位于 exe 同目录 build\\Release）----");
        if (address != nullptr) {
            std::string text = "异常地址 " + std::string(reason);
            SymbolizeAddress(address, text.c_str());
        }
        WalkStack(info, info != nullptr ? info->ContextRecord : nullptr);
        Info("---- 崩溃调用栈结束 ----");
    } else {
        Warn("符号化不可用：请确认 dbghelp.dll 与 PDB 在 exe 同目录");
    }
}

} // namespace log
} // namespace lantern

#endif // _WIN32
