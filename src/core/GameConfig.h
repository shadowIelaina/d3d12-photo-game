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
    float exploreSpeed = 3.0f;          // 探索移动速度 m/s
    float turnSmooth = 12.0f;           // 角色转身平滑系数
    float subjectCenterHeight = 0.95f;  // 被摄主体包围盒中心高度
    Vec3 subjectHalfExtents{0.55f, 0.90f, 0.55f};  // 被摄主体包围盒半尺寸

    // ---------------- 第三人称弹簧臂 ----------------
    float springArmLength = 3.6f;       // 弹簧臂长度
    float springArmHeight = 0.0f;       // 弹簧臂额外抬高
    float springFocusHeight = 1.35f;    // 注视点高度（角色胸口上方）
    float springLag = 10.0f;            // 弹簧臂跟随平滑系数
    float springPitchMin = -45.0f;      // 探索相机俯仰下限（度）
    float springPitchMax = 25.0f;       // 探索相机俯仰上限（度）
    float exploreFov = 60.0f;           // 探索视场角

    // ---------------- 拍照模式 ----------------
    float photoFovMin = 25.0f;          // 拍照 FOV 下限
    float photoFovMax = 100.0f;         // 拍照 FOV 上限
    float photoFovDefault = 55.0f;      // 进入拍照的默认 FOV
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
    float judgeNearPlane = 0.05f;       // 与投影矩阵的 near 保持一致
    float judgeFarPlane = 200.0f;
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
