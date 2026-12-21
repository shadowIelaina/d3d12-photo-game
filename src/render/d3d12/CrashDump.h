#pragma once
// =============================================================================
// CrashDump.h —— 崩溃转储与调用栈符号化（仅 Windows）
// SEH 过滤器里调用：写 exe 同目录 lantern.dmp，并把异常地址/模块/函数名写进日志。
// PDB 与 exe 放在同一目录（build\Release），所以 SymInitialize 搜 exe 目录即可。
// =============================================================================
#if defined(_WIN32)

#include <windows.h>

namespace lantern {
namespace log {

// info 可以为 SEH 过滤器的 EXCEPTION_POINTERS；reason 是一句人话描述
void WriteCrashDump(EXCEPTION_POINTERS* info, const char* reason);

// 只做符号化（不起转储），用于手动诊断某个地址
void SymbolizeAddress(void* address, const char* label);

} // namespace log
} // namespace lantern

#endif // _WIN32
