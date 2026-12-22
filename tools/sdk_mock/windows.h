#pragma once
// =============================================================================
// 仅供 Linux 静态检查使用的最小 Windows 类型定义（不是真实 SDK！）
// 目的：让 D3D12 渲染层在 Linux 上通过 g++ -fsyntax-only，检查语法与类型，
// 不能替代 Windows 上的真实编译与运行验证。
// =============================================================================
#include <cstddef>
#include <cstdint>
#include <cstring>

using HRESULT = long;
using UINT = unsigned int;
using UINT8 = unsigned char;
using UINT32 = unsigned int;
using UINT64 = unsigned long long;
using INT = int;
using LONG = long;
using DWORD = unsigned long;
using WORD = unsigned short;
using BOOL = int;
using BYTE = unsigned char;
using SIZE_T = std::size_t;
using FLOAT = float;
using LONGLONG = long long;
using DWORD64 = unsigned long long;
using ULONG64 = unsigned long long;

using HWND = void*;
using HINSTANCE = void*;
using HANDLE = void*;
using HMODULE = void*;
using LPVOID = void*;
using WPARAM = std::uintptr_t;
using LPARAM = std::intptr_t;
using LRESULT = std::intptr_t;
using WNDPROC = LRESULT (*)(HWND, UINT, WPARAM, LPARAM);

#define TRUE 1
#define FALSE 0
#define CALLBACK
#define WINAPI
#define EXCEPTION_EXECUTE_HANDLER 1
using LPWSTR = wchar_t*;
using PWSTR = wchar_t*;
#define INFINITE 0xFFFFFFFFu
#define MAX_PATH 260
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)
#define WHEEL_DELTA 120
#define MB_OK 0x0
#define MB_ICONERROR 0x10
#define GET_WHEEL_DELTA_WPARAM(w) ((short)(((w) >> 16) & 0xffff))
#define LOWORD(l) ((WORD)((std::uintptr_t)(l) & 0xffff))
#define HIWORD(l) ((WORD)(((std::uintptr_t)(l) >> 16) & 0xffff))
#define HRESULT_FROM_WIN32(x) ((HRESULT)(x))
#define SUCCEEDED(hr) (((HRESULT)(hr)) >= 0)
#define FAILED(hr) (((HRESULT)(hr)) < 0)

struct GUID {
    unsigned int data[4];
};
struct LUID {
    DWORD LowPart;
    LONG HighPart;
};
using IID = GUID;
using REFIID = const IID&;

namespace mock {
inline IID IIDValue() { return IID{{0, 0, 0, 0}}; }
} // namespace mock

#define IID_PPV_ARGS(pp) ::mock::IIDValue(), reinterpret_cast<void**>((pp)->GetAddressOf())

struct RECT {
    LONG left;
    LONG top;
    LONG right;
    LONG bottom;
};
struct POINT {
    LONG x;
    LONG y;
};
union LARGE_INTEGER {
    LONGLONG QuadPart;
};
struct SECURITY_ATTRIBUTES;

// 渲染层用到的少量 Win32 API
using LPCSTR = const char*;
using LPCWSTR = const wchar_t*;
using LPSTR = char*;
constexpr UINT CP_ACP = 0;
constexpr UINT CP_UTF8 = 65001;
constexpr UINT MB_TOPMOST = 0x40000;
constexpr UINT MB_SETFOREGROUND = 0x10000;

struct SYSTEMTIME {
    WORD wYear;
    WORD wMonth;
    WORD wDayOfWeek;
    WORD wDay;
    WORD wHour;
    WORD wMinute;
    WORD wSecond;
    WORD wMilliseconds;
};

int MessageBoxA(HWND, const char* text, const char* caption, UINT type);
int MessageBoxW(HWND, LPCWSTR text, LPCWSTR caption, UINT type);
int WideCharToMultiByte(UINT codePage, DWORD flags, LPCWSTR str, int strLength, LPSTR buffer,
                        int bufferLength, LPCSTR defaultChar, int* usedDefaultChar);
int MultiByteToWideChar(UINT codePage, DWORD flags, LPCSTR str, int strLength, LPCWSTR buffer,
                        int bufferLength);
void GetLocalTime(SYSTEMTIME* time);
DWORD GetModuleFileNameW(HMODULE module, wchar_t* buffer, DWORD size);
void OutputDebugStringA(const char* text);

// 崩溃转储 / SEH 相关（真实 SDK 在 windows.h 里）
struct CONTEXT {
    DWORD64 Rip;
    DWORD64 Rbp;
    DWORD64 Rsp;
};
struct EXCEPTION_RECORD {
    DWORD ExceptionCode;
    DWORD ExceptionFlags;
    EXCEPTION_RECORD* ExceptionRecord;
    void* ExceptionAddress;
    DWORD NumberParameters;
};
struct EXCEPTION_POINTERS {
    EXCEPTION_RECORD* ExceptionRecord;
    CONTEXT* ContextRecord;
};

#define INVALID_HANDLE_VALUE ((HANDLE)(std::intptr_t)-1)
constexpr DWORD GENERIC_WRITE = 0x40000000;
constexpr DWORD CREATE_ALWAYS = 2;
constexpr DWORD FILE_ATTRIBUTE_NORMAL = 0x80;

HANDLE GetCurrentProcess();
HANDLE GetCurrentThread();
DWORD GetCurrentThreadId();
DWORD GetCurrentProcessId();
HANDLE CreateFileA(const char* path, DWORD access, DWORD share, void* security,
                   DWORD creation, DWORD flags, HANDLE templateFile);
#define ZeroMemory(dest, size) memset((dest), 0, (size))
HANDLE CreateEventW(SECURITY_ATTRIBUTES*, BOOL manualReset, BOOL initialState, const wchar_t* name);
DWORD WaitForSingleObject(HANDLE, DWORD milliseconds);
BOOL CloseHandle(HANDLE);
DWORD GetLastError();
DWORD GetFileAttributesA(const char* path);

// 入口层用到的少量 API（main.cpp）
const wchar_t* GetCommandLineW();
using LPTOP_LEVEL_EXCEPTION_FILTER = LONG (*)(EXCEPTION_POINTERS* info);
LPTOP_LEVEL_EXCEPTION_FILTER SetUnhandledExceptionFilter(LPTOP_LEVEL_EXCEPTION_FILTER filter);
