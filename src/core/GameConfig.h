#pragma once
// =============================================================================
// GameConfig.h —— 玩法参数集中表
// 所有"手感数字"都在这里，场景作者和策划改数值不需要碰逻辑代码。
// 单位：米、秒、角度（对外的 Deg 字段），内部换算成弧度。
// =============================================================================
#include "LanternMath.h"

namespace lantern {

struct GameConfig {
    // ---------------- 角色「提灯者」 ----------------
    float actorRadius = 0.35f;          // 胶囊半径（XZ）
    float actorHeight = 1.75f;          // 胶囊总高
    float actorEyeHeight = 1.55f;       // 眼睛高度（仅用于 UI 提示）
    // v0.2.0 移动手感：加速度/减速度 + 三档速度
    float walkSpeed = 3.2f;             // 默认步行速度 m/s
    float sprintSpeed = 5.5f;           // 按住 Shift 冲刺 m/s
    float slowWalkSpeed = 1.6f;         // 按住 Ctrl 慢走 m/s
    float accel = 12.0f;                // 加速度 m/s²
    float decel = 16.0f;                // 减速度 m/s²
    float turnSmooth = 12.0f;           // 角色转身平滑系数
    float maxSlopeDeg = 45.0f;          // 可攀爬最大坡度（度）
    float stepHeight = 0.30f;           // 可直接迈上的台阶高度 m
    float subjectCenterHeight = 0.95f;  // 被摄主体包围盒中心高度
    Vec3 subjectHalfExtents{0.55f, 0.90f, 0.55f};  // 被摄主体包围盒半尺寸

    // ---------------- 第三人称轨道相机（v0.3.6 规格） ----------------
    // 轨道相机：枢轴点每帧取人物真实位置、LookAt 不做平滑，平滑只作用于臂长。
    float orbitPivotHeight = 1.1f;      // 枢轴高度（人物脚底以上）m
    float springArmLength = 3.5f;       // 轨道臂长默认值（= 缩放初值）
    float armMinLength = 0.8f;          // 滚轮拉近极限 m
    float armMaxLength = 5.0f;          // 滚轮推远极限 m
    float armZoomStep = 0.5f;           // 滚轮每格臂长变化 m
    float armCollisionPadding = 0.2f;   // 遮挡收短时保留的安全间隙 m
    float armShrinkK = 30.0f;           // 被遮挡时收短的平滑系数 k
    float armGrowK = 4.0f;              // 脱离遮挡后伸张的平滑系数 k
    float armShrinkMaxSpeed = 10.0f;    // 收短限速 m/s（防止转视角时臂长突跳）
    // v0.3.10 遮挡淡出：机位不动（保持臂长与角度），把挡在中间的道具淡出
    float fadeMinAlpha = 0.25f;         // 淡出后的最小不透明度
    float fadeSpeed = 9.0f;             // 淡入/淡出平滑系数 k（进出都渐变，不闪）
    float fadeMaxStepPerSec = 4.0f;     // 透明度变化限速（单位/秒），约 0.3 s 走完 1→0.25
    float fadeRayRadius = 0.22f;        // 遮挡检测线段半径（线段加粗，避免贴边漏判）
    float springPitchMin = -80.0f;      // 相机俯仰下限（度，避免 LookAt 上向量奇异）
    float springPitchMax = 70.0f;       // 相机俯仰上限（度）
    float exploreFov = 60.0f;           // 探索垂直 FOV
    float cameraNearPlane = 0.1f;       // 近裁面
    float cameraFarPlane = 500.0f;      // 远裁面
    // v0.3.11 震屏：只在"落地冲击"时触发一次并衰减，行走/跳跃上升/飞行一律不抖。
    // 滚转绕视线（枢轴在轴上），所以震屏不影响 F3 的居中。
    bool shakeEnabled = true;           // 总开关（关掉后 rollDeg 恒为 0）
    float shakeRollDeg = 0.35f;         // 落地满冲击时的最大滚转角（度）
    float shakeFrequency = 11.0f;       // 冲击抖动频率 Hz
    float shakeDecay = 6.0f;            // 冲击衰减系数（1/s），约 0.5 s 归零
    float shakeLandSpeed = 6.0f;        // 落地竖直速度达到该值算满冲击（m/s）
    // v0.3.11 台阶/落差平滑：脚底向目标地面高度靠拢的最大速度（m/s）。
    // 不这样处理的话，迈上 0.25 m 台阶会让枢轴单帧跳 0.25 m，相机跟着"闪"一下。
    // 2.5 m/s = 60 fps 下每帧 4.2 cm，迈上 0.25 m 台阶约 0.1 s，肉眼是"抬脚"不是"闪"。
    float stepSmoothSpeed = 2.5f;
    // v0.3.8 跳跃 / 飞行（探索态；数值改动只影响手感，不影响判定）
    float jumpSpeed = 4.2f;             // 跳跃初速度 m/s（约 0.63 m 高、0.6 s 滞空）
    float gravity = -14.0f;             // 重力加速度 m/s²
    float flyVerticalSpeed = 2.6f;      // 飞行升降速度 m/s
    float flyMaxHeight = 12.0f;         // 飞行最大离地高度 m
    bool flyEnabled = true;             // 飞行开关（关掉后只能跳）
    float lookSensitivityDefault = 0.0022f;  // 鼠标灵敏度（弧度/像素）
    bool invertLookYDefault = false;    // Y 轴反转

    // ---------------- 拍照模式 ----------------
    float photoFovMin = 20.0f;          // 拍照 FOV 下限（v0.2.0：25 → 20）
    float photoFovMax = 100.0f;         // 拍照 FOV 上限
    float photoFovDefault = 45.0f;      // 进入拍照的默认 FOV（瞄准收到 45°）
    float adjustSpeed = 0.8f;           // 拍照模式 WASD 微调速度 m/s
    float adjustRadius = 6.0f;          // 以进入点为球心的活动半径
    float aimPitchMin = -80.0f;         // 拍照相机俯仰下限
    float aimPitchMax = 80.0f;          // 拍照相机俯仰上限
    float minEyeHeight = 0.45f;         // 拍照相机离地最低高度（防止穿地）
    float fovStepPerNotch = 2.0f;       // 滚轮每格 FOV 变化量

    // ---------------- 判定：八步早退 ----------------
    // 第 1 步 距离
    float judgeDistanceMin = 1.8f;
    float judgeDistanceMax = 9.0f;
    float judgeDistanceGoodMin = 3.0f;
    float judgeDistanceGoodMax = 4.2f;
    // 第 2 步 方位角（主体朝向 与 主体->相机 的水平夹角）
    float judgeAzimuthMin = 15.0f;
    float judgeAzimuthMax = 85.0f;
    float judgeAzimuthGoodMin = 30.0f;
    float judgeAzimuthGoodMax = 60.0f;
    // 第 3 步 相机俯仰
    float judgePitchMin = -20.0f;
    float judgePitchMax = 25.0f;
    float judgePitchGoodMin = -8.0f;
    float judgePitchGoodMax = 2.0f;
    // 第 4 步 近平面：相机到主体"表面"的最小距离，防止贴脸/穿模
    float judgeNearMargin = 1.2f;
    float judgeNearPlane = 0.1f;        // 与渲染投影矩阵的 near 保持一致（cameraNearPlane）
    float judgeFarPlane = 500.0f;       // 与渲染投影矩阵的 far 保持一致（cameraFarPlane）
    // 第 5 步 屏幕投影与屏占比
    float judgeCoverageMin = 0.10f;     // 屏占比下限（占屏高比例）
    float judgeCoverageMax = 0.68f;
    float judgeCoverageGoodMin = 0.25f;
    float judgeCoverageGoodMax = 0.55f;
    float judgeCenterLimit = 0.95f;     // 主体中心必须落在 NDC [-limit, limit]
    // 第 6 步 目标角点
    float judgeCornerMargin = 0.98f;    // 8 个角点必须落在 NDC [-margin, margin]
    // 第 8 步 时机
    float timingPeriod = 1.8f;          // 提灯脉动周期（秒），峰值 = 最佳快门时机

    // ---------------- 评分 ----------------
    float scoreBase = 30.0f;            // 通过全部硬性判定后的基础分
    float scoreDistance = 10.0f;
    float scoreAzimuth = 15.0f;
    float scoreCoverage = 20.0f;
    float scoreTiming = 20.0f;
    float scoreCentering = 5.0f;
    float star3Threshold = 85.0f;
    float star2Threshold = 65.0f;

    // ---------------- 场景交互 ----------------
    float enterAimRadius = 2.0f;        // 站在"定点机位"光圈内的判定半径（场景可覆盖）
    int   shotFreezeFrames = 1;         // 快门冻结帧数
};

} // namespace lantern
