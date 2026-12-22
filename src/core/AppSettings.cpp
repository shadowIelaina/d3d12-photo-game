// =============================================================================
// AppSettings.cpp —— ini 序列化与键位表
// ini 格式（键名固定，顺序无关）：
//   [input]
//   Forward=87
//   Sprint=16
//   [view]
//   LookSensitivity=0.0022
//   InvertY=0
//   ShoulderOffset=0.45
//   ArmLength=3.6
// =============================================================================
#include "AppSettings.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace lantern {
namespace {

const char* const kActionNames[kActionCount] = {
    "前进", "后退", "左移", "右移", "冲刺", "慢走", "进拍照", "快门", "重拍", "暂停", "上升", "下降",
    "切换视角",
};

const char* const kActionIniKeys[kActionCount] = {
    "Forward", "Back", "Left", "Right", "Sprint", "Walk", "EnterAim", "Shutter", "Retake", "Pause",
    "Rise", "Lower", "ToggleCameraMode",
};

std::string Trim(const std::string& text) {
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return text.substr(begin, end - begin);
}

bool EqualsIgnoreCase(const std::string& a, const char* b) {
    size_t i = 0;
    for (; i < a.size() && b[i] != '\0'; ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return i == a.size() && b[i] == '\0';
}

} // namespace

const char* ActionName(EAction action) {
    const int index = static_cast<int>(action);
    if (index < 0 || index >= kActionCount) return "?";
    return kActionNames[index];
}

const char* ActionIniKey(EAction action) {
    const int index = static_cast<int>(action);
    if (index < 0 || index >= kActionCount) return "?";
    return kActionIniKeys[index];
}

const char* VirtualKeyName(int virtualKey) {
    static const char* const kLetters[26] = {
        "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M",
        "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z",
    };
    static const char* const kDigits[10] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9"};

    if (virtualKey >= 'A' && virtualKey <= 'Z') return kLetters[virtualKey - 'A'];
    if (virtualKey >= '0' && virtualKey <= '9') return kDigits[virtualKey - '0'];
    if (virtualKey >= 0x70 && virtualKey <= 0x7B) {
        static const char* const kF[12] = {"F1",  "F2",  "F3",  "F4",  "F5",  "F6",
                                           "F7",  "F8",  "F9",  "F10", "F11", "F12"};
        return kF[virtualKey - 0x70];
    }
    switch (virtualKey) {
        case vk::kShift: return "Shift";
        case vk::kControl: return "Ctrl";
        case vk::kAlt: return "Alt";
        case vk::kSpace: return "Space";
        case vk::kEscape: return "Esc";
        case vk::kEnter: return "Enter";
        case vk::kTab: return "Tab";
        case vk::kBackspace: return "Backspace";
        case vk::kLeft: return "Left";
        case vk::kUp: return "Up";
        case vk::kRight: return "Right";
        case vk::kDown: return "Down";
        default: break;
    }
    return "未知键";
}

int AppSettings::Key(EAction action) const {
    const int index = static_cast<int>(action);
    if (index < 0 || index >= kActionCount) return 0;
    return keys[static_cast<size_t>(index)];
}

bool AppSettings::SetKey(EAction action, int virtualKey) {
    const int index = static_cast<int>(action);
    if (index < 0 || index >= kActionCount) return false;
    if (virtualKey <= 0 || virtualKey > 255) return false;
    if (keys[static_cast<size_t>(index)] == virtualKey) return false;
    keys[static_cast<size_t>(index)] = virtualKey;
    return true;
}

void AppSettings::ResetToDefaults() {
    keys = {{'W', 'S', 'A', 'D', vk::kShift, vk::kControl, 'F', vk::kSpace, 'R', 'P', 'E', 'Q', 'V'}};
    lookSensitivity = 0.0022f;
    invertLookY = false;
    shoulderOffset = 0.45f;
    armLength = 3.5f;   // 与 GameConfig::springArmLength 一致
}

void AppSettings::ClampValues() {
    if (!(lookSensitivity > 0.0f)) lookSensitivity = 0.0022f;
    if (lookSensitivity < 0.0002f) lookSensitivity = 0.0002f;
    if (lookSensitivity > 0.02f) lookSensitivity = 0.02f;
    if (shoulderOffset < -1.0f) shoulderOffset = -1.0f;
    if (shoulderOffset > 1.2f) shoulderOffset = 1.2f;
    if (armLength < 0.8f) armLength = 0.8f;   // 轨道相机臂长 0.8..5 m
    if (armLength > 5.0f) armLength = 5.0f;
}

std::string AppSettings::ToIni() const {
    std::string out;
    out += "; 提灯者 · 设置（自动生成，可手改）\n";
    out += "[input]\n";
    for (int i = 0; i < kActionCount; ++i) {
        char line[64] = {0};
        std::snprintf(line, sizeof(line), "%s=%d\n", kActionIniKeys[i], keys[static_cast<size_t>(i)]);
        out += line;
    }
    out += "[view]\n";
    char buffer[96] = {0};
    std::snprintf(buffer, sizeof(buffer), "LookSensitivity=%.4f\n", lookSensitivity);
    out += buffer;
    std::snprintf(buffer, sizeof(buffer), "InvertY=%d\n", invertLookY ? 1 : 0);
    out += buffer;
    std::snprintf(buffer, sizeof(buffer), "ShoulderOffset=%.3f\n", shoulderOffset);
    out += buffer;
    std::snprintf(buffer, sizeof(buffer), "ArmLength=%.3f\n", armLength);
    out += buffer;
    return out;
}

bool AppSettings::FromIni(const std::string& text) {
    bool readAnything = false;
    size_t cursor = 0;
    while (cursor <= text.size()) {
        size_t next = text.find('\n', cursor);
        if (next == std::string::npos) next = text.size();
        std::string line = Trim(text.substr(cursor, next - cursor));
        cursor = next + 1;

        if (line.empty() || line[0] == ';' || line[0] == '#' || line[0] == '[') continue;

        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string name = Trim(line.substr(0, eq));
        const std::string value = Trim(line.substr(eq + 1));
        if (value.empty()) continue;

        bool matched = false;
        for (int i = 0; i < kActionCount; ++i) {
            if (EqualsIgnoreCase(name, kActionIniKeys[i])) {
                const int key = std::atoi(value.c_str());
                if (key > 0 && key <= 255) {
                    keys[static_cast<size_t>(i)] = key;
                    readAnything = true;
                }
                matched = true;
                break;
            }
        }
        if (matched) continue;

        if (EqualsIgnoreCase(name, "LookSensitivity")) {
            lookSensitivity = static_cast<float>(std::atof(value.c_str()));
            readAnything = true;
        } else if (EqualsIgnoreCase(name, "InvertY")) {
            invertLookY = std::atoi(value.c_str()) != 0;
            readAnything = true;
        } else if (EqualsIgnoreCase(name, "ShoulderOffset")) {
            shoulderOffset = static_cast<float>(std::atof(value.c_str()));
            readAnything = true;
        } else if (EqualsIgnoreCase(name, "ArmLength")) {
            armLength = static_cast<float>(std::atof(value.c_str()));
            readAnything = true;
        }
    }

    ClampValues();
    return readAnything;
}

} // namespace lantern
