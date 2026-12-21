#pragma once
// =============================================================================
// Log.h —— 运行期诊断日志（exe 同目录 lantern.log）
// 目的：窗口一闪而过时，能靠日志定位停在哪一步。
//   - 每行带毫秒时间戳，写完立刻 fflush，进程崩了也能留下最后一行；
//   - Init() 覆盖写，所以每次运行只保留本次记录；
//   - HresultFailure / ShowMessageBox 在出错时同时写日志并弹窗。
// 只在 Windows 渲染层使用，纯逻辑层不依赖。
// =============================================================================
#if defined(_WIN32)

#include <windows.h>

#include <string>

namespace lantern {
namespace log {

// 在 exe 同目录打开 lantern.log（覆盖写），并写入启动头
void Init();
void Shutdown();

// 通用写日志：level 为 "INFO"/"WARN"/"ERROR"/"HB"
void Line(const char* level, const char* format, ...);
void Info(const char* format, ...);
void Warn(const char* format, ...);
void Error(const char* format, ...);
// 心跳：每秒一条左右，用来判断是"卡住"还是"已退出"
void Heartbeat(const char* format, ...);

// 常见 HRESULT 的中文说明；未知返回 "未知错误"
const char* DescribeHresult(HRESULT hr);
// "0x887A0005 DXGI_ERROR_DEVICE_REMOVED：显卡设备被移除或驱动重置"
std::string FormatHresult(HRESULT hr);
// 记录失败步骤 + HRESULT 说明，并弹出模态提示框
void HresultFailure(const char* step, HRESULT hr);

// 弹窗：UTF-8 文本转宽字符，保证中文不乱码；窗口置顶
void ShowMessageBox(const char* caption, const std::string& text);

const std::string& FilePath();

} // namespace log
} // namespace lantern

#endif // _WIN32
