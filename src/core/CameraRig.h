#pragma once
// =============================================================================
// CameraRig.h —— 第三人称轨道相机（v0.3.7）
//   - 居中：每帧取人物当帧真实枢轴（脚底 + orbitPivotHeight）作为 LookAt 目标，
//     枢轴不做任何平滑 → 枢轴永远落在画面正中心（NDC 0,0）
//   - 平滑只作用于臂长：被遮挡收短用 armShrinkK，脱离遮挡伸张用 armGrowK；
//     收短额外限速（armShrinkMaxSpeed），避免转视角时臂长突跳
//   - 臂长任何情况下都不低于 armMinLength（0.8 m），相机不会被挤到人物身上
//   - 遮挡淡出（v0.3.10）：机位保持玩家指定的臂长与俯仰/方位不动；用"枢轴→机位"
//     的加粗线段（fadeRayRadius）检测挡在中间的道具，把它们的不透明度平滑淡出
//     （fadeMinAlpha、fadeSpeed 限速），离挡后平滑恢复。0.8 m 收臂只作为
//     "相机确实在实体内部"时的极端兜底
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
    bool armBlocked = false;     // 仅"相机在实体内部"的极端兜底才会为 true
    // 每个遮挡物的当前不透明度（与 SetOccluders 的顺序一致，1 = 完全不透明）
    const std::vector<float>& OccluderAlpha() const { return occluderAlpha_; }

private:
    // 考虑遮挡后允许的最大臂长（已钳制到 armMinLength..armMaxLength）
    float AllowedArmLength(const Vec3& pivot, const Vec3& direction, float wanted,
                           const GameConfig& cfg) const;
    // 枢轴→机位的加粗线段是否穿过该盒（用于淡出判定）
    bool SegmentHitsBox(const Vec3& from, const Vec3& to, const Aabb& box, float radius) const;
    // 机位是否落在某个实体内部（极端兜底：只有这时才收臂）
    bool CameraInsideSolid(const Vec3& position, const GameConfig& cfg) const;
    // 每帧刷新遮挡物的淡出目标与当前透明度
    void UpdateFade(const Vec3& pivot, const Vec3& cameraPos, float dt, const GameConfig& cfg);

    std::vector<Aabb> occluders_;
    std::vector<float> occluderAlpha_;   // 每个遮挡物当前不透明度
};

} // namespace lantern
