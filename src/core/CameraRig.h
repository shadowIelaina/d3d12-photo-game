#pragma once
// =============================================================================
// CameraRig.h —— 第三人称轨道相机（v0.3.7）
//   - 居中：每帧取人物当帧真实枢轴（脚底 + orbitPivotHeight）作为 LookAt 目标，
//     枢轴不做任何平滑 → 枢轴永远落在画面正中心（NDC 0,0）
//   - 平滑只作用于臂长：被遮挡收短用 armShrinkK，脱离遮挡伸张用 armGrowK；
//     收短额外限速（armShrinkMaxSpeed），避免转视角时臂长突跳
//   - 臂长任何情况下都不低于 armMinLength（0.8 m），相机不会被挤到人物身上
//   - 遮挡规避（v0.3.9）：期望机位被挡住时先在枢轴球面上搜索——优先抬高俯仰越过
//     遮挡，其次左右横向偏转，都不行才收臂（保留 0.8 m 下限与收短限速）；
//     抬高/绕开平滑过渡，玩家一转视角就让位（输入优先）
//   - 遮挡：从枢轴沿机位方向做线段 vs AABB；忽略把枢轴包在里面的盒子
//     （角色自身 / 贴身道具），否则从内部起射线会得到无意义的近距离
//   - 俯仰 springPitchMin..springPitchMax（默认 -80°..70°，避免 LookAt 上向量奇异）
// =============================================================================
#include <vector>

#include "CharacterController.h"
#include "GameConfig.h"
#include "PhotoTypes.h"

namespace lantern {

class ThirdPersonRig {
public:
    void SetOccluders(std::vector<Aabb> occluders);

    // 传送/初始化时直接吸附到理想机位（臂长不插值）
    void SnapTo(const Vec3& actorPosition, float actorYaw, const GameConfig& cfg);
    // 每帧更新：yaw/pitch → 真实枢轴 → 弹簧臂射线 + 臂长平滑 → 机位 = 枢轴 + 偏移
    void Update(const CharacterState& actor, const InputState& input, float dt,
                const GameConfig& cfg);

    // 设置（来自 ini / 设置面板）
    void SetArmLength(float length, const GameConfig& cfg);

    // 人物当帧真实枢轴：脚底位置 + 枢轴高度，无任何平滑
    Vec3 PivotPoint(const Vec3& actorPosition, const GameConfig& cfg) const;

    CameraState camera;
    float yaw = 0.0f;
    float pitch = -0.14f;        // 默认略微俯视
    float armLength = 3.5f;      // 当前实际臂长（含遮挡收短，恒 ≥ armMinLength）
    float desiredArmLength = 3.5f;  // 玩家设定臂长（armMinLength..armMaxLength）
    bool armBlocked = false;     // 本帧是否因遮挡被收短（规避也失败时才为 true）
    float avoidPitch = 0.0f;     // 当前规避俯仰偏移（弧度，抬高为正）
    float avoidYaw = 0.0f;       // 当前规避横向偏移（弧度）

private:
    // 考虑遮挡后允许的最大臂长（已钳制到 armMinLength..armMaxLength）
    float AllowedArmLength(const Vec3& pivot, const Vec3& direction, float wanted,
                           const GameConfig& cfg) const;
    // 在枢轴球面上搜索不被遮挡的机位：先抬高，再横向偏转；返回俯仰/横向偏移
    void SearchAvoid(const Vec3& pivot, float baseYaw, float basePitch, float wanted,
                     const GameConfig& cfg, float& pitchOffset, float& yawOffset) const;

    std::vector<Aabb> occluders_;
};

} // namespace lantern
