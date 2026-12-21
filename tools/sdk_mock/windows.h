#pragma once
// =============================================================================
// 仅供 Linux 静态检查使用的最小 Windows 类型定义（不是真实 SDK！）
// 目的：让 D3D12 渲染层在 Linux 上通过 g++ -fsyntax-only，检查语法与类型，
// 不能替代 Windows 上的真实编译与运行验证。
// =============================================================================
#include <cstddef>
#include <cstdint>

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
int MessageBoxA(HWND, const char* text, const char* caption, UINT type);
HANDLE CreateEventW(SECURITY_ATTRIBUTES*, BOOL manualReset, BOOL initialState, const wchar_t* name);
DWORD WaitForSingleObject(HANDLE, DWORD milliseconds);
BOOL CloseHandle(HANDLE);
DWORD GetLastError();
DWORD GetFileAttributesA(const char* path);
