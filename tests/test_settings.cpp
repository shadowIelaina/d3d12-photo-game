// =============================================================================
// test_settings.cpp —— v0.2.0 设置：按键重绑定 + ini 往返 + 数值钳制
// =============================================================================
#include "AppSettings.h"
#include "TestFramework.h"

using namespace lantern;

TEST_CASE(设置_默认键位是WASD加ShiftCtrl) {
    AppSettings settings;
    CHECK((settings.Key(EAction::Forward)) == (static_cast<int>('W')));
    CHECK((settings.Key(EAction::Back)) == (static_cast<int>('S')));
    CHECK((settings.Key(EAction::Left)) == (static_cast<int>('A')));
    CHECK((settings.Key(EAction::Right)) == (static_cast<int>('D')));
    CHECK((settings.Key(EAction::Sprint)) == (vk::kShift));
    CHECK((settings.Key(EAction::Walk)) == (vk::kControl));
    CHECK((settings.Key(EAction::EnterAim)) == (static_cast<int>('F')));
    CHECK((settings.Key(EAction::Shutter)) == (vk::kSpace));
    CHECK((settings.Key(EAction::ToggleCameraMode)) == (static_cast<int>('V')));
    CHECK(kActionCount == 13);
}

TEST_CASE(设置_重绑定与非法键码) {
    AppSettings settings;
    CHECK(settings.SetKey(EAction::Forward, static_cast<int>('I')));
    CHECK((settings.Key(EAction::Forward)) == (static_cast<int>('I')));
    CHECK(!settings.SetKey(EAction::Forward, 0));     // 非法
    CHECK(!settings.SetKey(EAction::Forward, 999));   // 非法
    CHECK((settings.Key(EAction::Forward)) == (static_cast<int>('I')));
    CHECK(!settings.SetKey(EAction::Forward, static_cast<int>('I')));  // 没变化
    std::printf("    重绑定 W → I，非法键码被拒绝\n");
}

TEST_CASE(设置_ini往返一致) {
    AppSettings a;
    a.SetKey(EAction::Sprint, static_cast<int>('Q'));
    a.SetKey(EAction::Shutter, vk::kEnter);
    a.lookSensitivity = 0.0035f;
    a.invertLookY = true;
    a.shoulderOffset = -0.4f;
    a.armLength = 4.25f;

    const std::string ini = a.ToIni();
    AppSettings b;
    CHECK(b.FromIni(ini));
    for (int i = 0; i < kActionCount; ++i) {
        CHECK((b.keys[static_cast<size_t>(i)]) == (a.keys[static_cast<size_t>(i)]));
    }
    CHECK_NEAR(b.lookSensitivity, a.lookSensitivity, 1e-6f);
    CHECK((b.invertLookY) == (true));
    CHECK_NEAR(b.shoulderOffset, a.shoulderOffset, 1e-4f);
    CHECK_NEAR(b.armLength, a.armLength, 1e-4f);
    std::printf("    ini 往返：%d 个键位 + 4 项视图参数一致\n", kActionCount);
}

TEST_CASE(设置_ini越界值被钳制) {
    AppSettings s;
    const std::string ini =
        "[view]\nLookSensitivity=99\nInvertY=1\nShoulderOffset=-9\nArmLength=42\n";
    CHECK(s.FromIni(ini));
    CHECK_NEAR(s.lookSensitivity, 0.02f, 1e-6f);
    CHECK((s.invertLookY) == (true));
    CHECK_NEAR(s.shoulderOffset, -1.0f, 1e-4f);
    CHECK_NEAR(s.armLength, 5.0f, 1e-4f);   // 轨道臂长上限 5 m
    std::printf("    越界值钳制：灵敏度 %.2f，肩偏移 %.1f，臂长 %.1f\n", s.lookSensitivity,
                s.shoulderOffset, s.armLength);
}

TEST_CASE(设置_坏行被忽略且保留默认) {
    AppSettings s;
    const std::string ini =
        "; 注释\n[input]\nForward=73\nNoSuchKey=5\nBadLineWithoutEquals\nShutter=abc\n";
    s.FromIni(ini);
    CHECK((s.Key(EAction::Forward)) == (static_cast<int>('I')));
    CHECK((s.Key(EAction::Shutter)) == (vk::kSpace));  // abc 解析成 0 → 保持默认
    CHECK((s.Key(EAction::Back)) == (static_cast<int>('S')));
    std::printf("    坏行/未知键被忽略，其余项正常\n");
}

TEST_CASE(设置_键名可读) {
    CHECK(std::string(VirtualKeyName('W')) == "W");
    CHECK(std::string(VirtualKeyName(vk::kSpace)) == "Space");
    CHECK(std::string(VirtualKeyName(vk::kShift)) == "Shift");
    CHECK(std::string(VirtualKeyName(0x70)) == "F1");
    CHECK(std::string(ActionName(EAction::Sprint)) == "冲刺");
    std::printf("    键名：W / Space / Shift / F1，动作名「冲刺」\n");
}
