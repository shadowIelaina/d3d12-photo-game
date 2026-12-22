#pragma once
// =============================================================================
// win_crt_shim.h —— 给"用 libc++ 在 Linux 上模拟 Windows"补最小 CRT 声明
//
// 为什么需要：静态检查用 -D_WIN32 + 模拟 SDK 头模拟 Windows。libc++ 一旦看到
// _WIN32 就会选择 <__locale_dir/support/windows.h>，它要求 MSVC CRT 的
// `_locale_t` 与 `_strtod_l/_sscanf_l/...` 声明。这些类型必须在**任何标准库头
// 之前**可见（<locale> 可能被 <functional> 之类的头提前拉进来），所以由
// tools/static_check.sh 用 `-include` 强制预包含本文件，而不是塞进 windows.h。
// =============================================================================

struct __crt_locale_pointers;
typedef struct __crt_locale_pointers* _locale_t;

inline _locale_t _create_locale(int, const char*) { return nullptr; }
inline void _free_locale(_locale_t) {}
inline double _strtod_l(const char*, char**, _locale_t) { return 0.0; }
inline long long _strtoi64_l(const char*, char**, int, _locale_t) { return 0; }
inline unsigned long long _strtoui64_l(const char*, char**, int, _locale_t) { return 0; }
inline int _sscanf_l(const char*, const char*, _locale_t, ...) { return 0; }
inline int _isdigit_l(int c, _locale_t) { return c >= '0' && c <= '9'; }
inline int _isxdigit_l(int c, _locale_t) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
// 大文件 API 与宽字符路径（Log.cpp / SceneAssets.cpp 用到）
inline int _fseeki64(struct _IO_FILE*, long long, int) { return 0; }
inline long long _ftelli64(struct _IO_FILE*) { return 0; }
inline struct _IO_FILE* _wfopen(const wchar_t*, const wchar_t*) { return nullptr; }
