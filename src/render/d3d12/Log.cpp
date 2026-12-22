// =============================================================================
// Log.cpp —— 诊断日志与错误弹窗实现
// =============================================================================
#if defined(_WIN32)

#include "Log.h"

#include <cstdarg>
#include <cstdio>

namespace lantern {
namespace log {
namespace {

FILE* g_file = nullptr;
std::string g_path;

std::wstring ExecutableDirectory() {
    wchar_t buffer[MAX_PATH] = {0};
    const DWORD length = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    if (length == 0) return std::wstring();
    std::wstring path(buffer, length);
    const size_t pos = path.find_last_of(L"\\/");
    return pos == std::wstring::npos ? std::wstring() : path.substr(0, pos);
}

std::string Narrow(const std::wstring& wide) {
    if (wide.empty()) return std::string();
    const int size = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()),
                                         nullptr, 0, nullptr, nullptr);
    if (size <= 0) return std::string();
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), out.data(), size,
                        nullptr, nullptr);
    return out;
}

std::wstring Widen(const std::string& narrow) {
    if (narrow.empty()) return std::wstring();
    const int size = MultiByteToWideChar(CP_UTF8, 0, narrow.c_str(),
                                         static_cast<int>(narrow.size()), nullptr, 0);
    if (size <= 0) return std::wstring();
    std::wstring out(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, narrow.c_str(), static_cast<int>(narrow.size()), out.data(),
                        size);
    return out;
}

} // namespace

void Init() {
    const std::wstring dir = ExecutableDirectory();
    const std::wstring file = dir.empty() ? std::wstring(L"lantern.log") : dir + L"\\lantern.log";
    g_path = Narrow(file);

    if (g_file != nullptr) {
        std::fclose(g_file);
        g_file = nullptr;
    }
#if defined(_MSC_VER)
    // v0.3.4 修复：g_path 是 CP_UTF8 窄串，而 fopen/fopen_s 的窄路径按 ANSI(GBK) 解释。
    // 安装目录含中文（如 C:\Users\张三\Desktop\...）时 fopen 必然失败 → 整份日志静默丢失，
    // 黑屏就彻底无据可查。这里直接走宽字符版本，绕开代码页问题。
    const bool opened = (_wfopen_s(&g_file, file.c_str(), L"wb") == 0) && g_file != nullptr;
#else
    g_file = std::fopen(g_path.c_str(), "wb");
    const bool opened = g_file != nullptr;
#endif
    if (!opened) {
        g_file = nullptr;  // 打不开日志也要继续跑，弹窗仍然可用
        return;
    }
    Line("INFO", "================ 提灯者 启动日志 ================");
    Line("INFO", "日志文件：%s", g_path.c_str());
    Line("INFO", "工作目录：%s", Narrow(dir).c_str());
    Line("INFO", "构建类型：%s", "Windows D3D12");
}

void Shutdown() {
    if (g_file == nullptr) return;
    Line("INFO", "================ 日志结束 ================");
    std::fclose(g_file);
    g_file = nullptr;
}

void Line(const char* level, const char* format, ...) {
    char message[2048] = {0};
    va_list args;
    va_start(args, format);
    std::vsnprintf(message, sizeof(message), format, args);
    va_end(args);

    SYSTEMTIME now{};
    GetLocalTime(&now);
    char stamp[64] = {0};
    std::snprintf(stamp, sizeof(stamp), "%02u-%02u %02u:%02u:%02u.%03u", now.wMonth, now.wDay,
                  now.wHour, now.wMinute, now.wSecond, now.wMilliseconds);

    if (g_file != nullptr) {
        std::fprintf(g_file, "[%s] [%-5s] %s\n", stamp, level, message);
        std::fflush(g_file);  // 逐行 flush：崩溃时最后一行必须已经落盘
    }
    // 同时输出到调试器/VS 输出窗口，方便在 IDE 里直接看
    char line[2200] = {0};
    std::snprintf(line, sizeof(line), "[lantern][%s] %s\n", level, message);
    OutputDebugStringA(line);
}

void Info(const char* format, ...) {
    char message[2048] = {0};
    va_list args;
    va_start(args, format);
    std::vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    Line("INFO", "%s", message);
}

void Warn(const char* format, ...) {
    char message[2048] = {0};
    va_list args;
    va_start(args, format);
    std::vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    Line("WARN", "%s", message);
}

void Error(const char* format, ...) {
    char message[2048] = {0};
    va_list args;
    va_start(args, format);
    std::vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    Line("ERROR", "%s", message);
}

void Heartbeat(const char* format, ...) {
    char message[2048] = {0};
    va_list args;
    va_start(args, format);
    std::vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    Line("HB", "%s", message);
}

const char* DescribeHresult(HRESULT hr) {
    switch (static_cast<unsigned long>(hr)) {
        case 0x887A0001u: return "DXGI_ERROR_INVALID_CALL：参数或调用顺序不合法";
        case 0x887A0002u: return "DXGI_ERROR_NOT_FOUND：找不到对象（可能是交换链描述符）";
        case 0x887A0004u: return "DXGI_ERROR_UNSUPPORTED：当前显卡/驱动不支持该格式或特性";
        case 0x887A0005u: return "DXGI_ERROR_DEVICE_REMOVED：显卡设备被移除或驱动重置";
        case 0x887A0006u: return "DXGI_ERROR_DEVICE_HUNG：GPU 执行超时（可能是着色器死循环）";
        case 0x887A0007u: return "DXGI_ERROR_DEVICE_RESET：设备因驱动错误被重置";
        case 0x887A0020u: return "DXGI_ERROR_DRIVER_INTERNAL_ERROR：显卡驱动内部错误";
        case 0x887A0022u: return "DXGI_ERROR_MODE_CHANGE_IN_PROGRESS：显示模式正在切换";
        case 0x887A002Bu: return "DXGI_ERROR_SDK_COMPONENT_MISSING：缺少图形调试可选组件";
        case 0x80070005u: return "E_ACCESSDENIED：访问被拒绝";
        case 0x8007000Eu: return "E_OUTOFMEMORY：显存或内存不足";
        case 0x80070057u: return "E_INVALIDARG：参数非法（常见于描述符/描述结构填写错误）";
        case 0x80004005u: return "E_FAIL：未指明的失败（详情看上面的 D3D12 调试层输出）";
        case 0x80004001u: return "E_NOTIMPL：对象不支持该接口/操作";
        case 0x887B0002u: return "D3D12_ERROR_DRIVER_VERSION_MISMATCH：驱动版本不匹配";
        default: return "未知错误（可用 dxgidebug 或调试层查看细节）";
    }
}

std::string FormatHresult(HRESULT hr) {
    char buffer[256] = {0};
    std::snprintf(buffer, sizeof(buffer), "0x%08X（%s）", static_cast<unsigned int>(hr),
                  DescribeHresult(hr));
    return std::string(buffer);
}

void HresultFailure(const char* step, HRESULT hr) {
    const std::string detail = FormatHresult(hr);
    Error("步骤「%s」失败：HRESULT=%s", step, detail.c_str());
    std::string text = "步骤：";
    text += step;
    text += "\nHRESULT：";
    text += detail;
    text += "\n\n详细信息见 exe 同目录的 lantern.log。";
    ShowMessageBox("D3D12 错误", text);
}

void ShowMessageBox(const char* caption, const std::string& text) {
    const std::wstring wideText = Widen(text);
    const std::wstring wideCaption = Widen(caption);
    MessageBoxW(nullptr, wideText.c_str(), wideCaption.c_str(),
                MB_OK | MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND);
}

const std::string& FilePath() { return g_path; }

} // namespace log
} // namespace lantern

#endif // _WIN32
