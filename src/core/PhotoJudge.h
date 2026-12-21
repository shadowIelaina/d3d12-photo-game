#pragma once
// =============================================================================
// PhotoJudge.h —— 拍照判定（八步早退）与评分
// 顺序：距离 -> 方位角 -> 相机俯仰 -> 近平面 -> 屏幕投影/屏占比
//       -> 目标角点 -> 遮挡射线 -> 加分项
// 前七步任一失败立即早退；第八步只加分不淘汰。
// =============================================================================
#include <vector>

#include "GameConfig.h"
#include "PhotoTypes.h"

namespace lantern {

struct JudgeInput {
    CameraState camera;
    float aspectRatio = 16.0f / 9.0f;
    float nearZ = 0.05f;
    float farZ = 200.0f;

    Vec3 subjectCenter{0.0f, 0.95f, 0.0f};
    Vec3 subjectExtents{0.55f, 0.90f, 0.55f};
    float subjectYaw = 0.0f;   // 主体朝向（弧度）

    float timeSeconds = 0.0f;  // 冻结时刻，用于"时机"
    std::vector<Aabb> occluders;
};

// 屏幕投影的中间结果（HUD 入框进度条也用它）
struct FramingMetrics {
    bool centerProjected = false;
    Vec3 centerNdc{0.0f, 0.0f, 0.0f};
    float coverage = 0.0f;         // 主体包围盒在屏幕上的高度占比
    float centerOffset = 1.0f;     // 主体中心到画面中心的 NDC 距离
    int cornersInside = 0;         // 8 个角点中落在安全边距内的数量
    bool anyCornerBehind = false;
};

FramingMetrics ComputeFraming(const JudgeInput& input);
HudBars ComputeLiveBars(const JudgeInput& input, const GameConfig& cfg);
JudgeResult EvaluatePhoto(const JudgeInput& input, const GameConfig& cfg);

} // namespace lantern
