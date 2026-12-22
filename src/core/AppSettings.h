#pragma once
// =============================================================================
// AppSettings.h —— 可重绑定按键 + 视图参数（纯逻辑，不接触任何平台 API）
// 目的：
//   - 键位、灵敏度、Y 轴反转、右肩偏移、臂长集中在这里；
//   - ToIni/FromIni 是纯字符串函数，Linux 上可以直接测试；
//   - Windows 层只负责读写文件、把虚拟键码喂给输入映射。
// 注意：虚拟键码用数值常量，core 层不引入 windows.h。
// =============================================================================
#include <array>
#include <string>

namespace lantern {

// 默认键位对应的虚拟键码（与 Windows VK_* 数值一致）
namespace vk {
constexpr int kBackspace = 0x08;
constexpr int kTab = 0x09;
constexpr int kEnter = 0x0D;
constexpr int kShift = 0x10;
constexpr int kControl = 0x11;
constexpr int kAlt = 0x12;
constexpr int kEscape = 0x1B;
constexpr int kSpace = 0x20;
constexpr int kLeft = 0x25;
constexpr int kUp = 0x26;
constexpr int kRight = 0x27;
constexpr int kDown = 0x28;
} // namespace vk

// 可重绑定的动作（顺序 = ini 里的顺序 = 设置面板的顺序）
enum class EAction {
    Forward = 0,  // W
    Back,         // S
    Left,         // A
    Right,        // D
    Sprint,       // Shift
    Walk,         // Ctrl
    EnterAim,     // F
    Shutter,      // 空格
    Retake,       // R
    Pause,        // P
    Rise,         // E（调试视角：上升 / 拍照模式上升）
    Lower,        // Q（调试视角：下降 / 拍照模式下降）
    ToggleCameraMode,  // V（锁定跟随 ⇄ 调试视角）
    Count
};

constexpr int kActionCount = static_cast<int>(EAction::Count);

const char* ActionName(EAction action);   // 中文名（HUD/设置面板）
const char* ActionIniKey(EAction action); // ini 里的键名（ASCII）
const char* VirtualKeyName(int virtualKey); // 87 → "W"，0x20 → "Space"

struct AppSettings {
    // 默认：WASD / Shift / Ctrl / F / 空格 / R / P / E / Q / V
    std::array<int, kActionCount> keys{{
        'W', 'S', 'A', 'D', vk::kShift, vk::kControl, 'F', vk::kSpace, 'R', 'P', 'E', 'Q', 'V',
    }};
    float lookSensitivity = 0.0022f;  // 弧度/像素
    bool invertLookY = false;
    float shoulderOffset = 0.45f;
    float armLength = 3.6f;

    int Key(EAction action) const;
    // 非法键码（<=0 或 >255）会被忽略，返回是否真的改了
    bool SetKey(EAction action, int virtualKey);

    void ResetToDefaults();
    std::string ToIni() const;
    // 解析失败的行会被跳过；缺失的项保持当前值。返回是否至少读到一项
    bool FromIni(const std::string& text);

    // 数值钳制（FromIni / 设置面板共用）
    void ClampValues();
};

} // namespace lantern
