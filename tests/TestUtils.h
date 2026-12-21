// =============================================================================
// TestUtils.h —— 测试用的拍照场景构造器
// 用解析几何摆出一个指定「距离 / 方位角 / 俯仰 / FOV」的机位，
// 便于逐条验证八步判定。
// =============================================================================
#pragma once

#include "GameConfig.h"
#include "PhotoJudge.h"

namespace testutil {

using namespace lantern;

// subject 位于 (0, 0.95, 0)，朝向 +Z。
// distance   : 相机到主体中心的距离
// azimuthDeg : 主体朝向与「主体->相机」水平方向的夹角（0 = 正面，180 = 背面）
// pitchDeg   : 相机注视主体时的俯仰（负 = 俯视）
inline JudgeInput MakeShot(float distance, float azimuthDeg, float pitchDeg, float fovDeg,
                           float timeSeconds) {
    JudgeInput in;
    in.subjectCenter = Vec3(0.0f, 0.95f, 0.0f);
    in.subjectExtents = Vec3(0.55f, 0.90f, 0.55f);
    in.subjectYaw = 0.0f;
    in.aspectRatio = 16.0f / 9.0f;
    in.nearZ = 0.05f;
    in.farZ = 200.0f;
    in.timeSeconds = timeSeconds;

    const float az = Deg2Rad(azimuthDeg);
    const float pitch = Deg2Rad(pitchDeg);
    const Vec3 dirH(std::sin(az), 0.0f, std::cos(az));
    const Vec3 cameraPos = in.subjectCenter + dirH * (distance * std::cos(pitch)) +
                           Vec3(0.0f, -distance * std::sin(pitch), 0.0f);
    in.camera.position = cameraPos;

    const Vec3 toCenter = in.subjectCenter - cameraPos;
    in.camera.yaw = YawFromDirection(toCenter);
    in.camera.pitch = std::asin(toCenter.y / distance);
    in.camera.fovY = fovDeg;
    return in;
}

// 理想快门时机（提灯脉动峰值）
inline float PeakTime(const GameConfig& cfg) { return cfg.timingPeriod * 0.5f; }

} // namespace testutil
