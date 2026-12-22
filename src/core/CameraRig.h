#pragma once
// =============================================================================
// CameraRig.h —— 第三人称轨道相机（v0.3.6 按相机规格重写）
//   - 居中：每帧取人物当帧真实枢轴（脚底 + orbitPivotHeight）作为 LookAt 目标，
//     枢轴不做任何平滑 → 枢轴永远落在画面正中心（NDC 0,0）
//   - 平滑只作用于臂长：被遮挡收短用 armSnapInFactor（k=30），脱离遮挡伸张用
//     springLag（k=4）；机位 = 枢轴 + 偏移，不做位置滞后、不做速度前瞻
//   - 遮挡：从枢轴沿机位方向做线段 vs AABB，命中就把臂收短并留 armCollisionPadding 间隙
//   - 禁止：肩部横移、速度前瞻偏移、基于平滑枢轴的看向目标
//   - 自由相机（V 调试视角）：允许肩偏移 / Q E 升降，按 yaw/pitch 朝向、不强制居中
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
    void SetShoulderOffset(float offset, const GameConfig& cfg);
    // true = 轨道相机（默认探索）；false = 自由相机（V 调试视角）
    void SetOrbit(bool orbit) { orbit_ = orbit; }
    bool Orbit() const { return orbit_; }

    // 人物当帧真实枢轴：脚底位置 + 枢轴高度，无任何平滑
    Vec3 PivotPoint(const Vec3& actorPosition, const GameConfig& cfg) const;

    CameraState camera;
    float yaw = 0.0f;
    float pitch = -0.14f;        // 默认略微俯视
    float armLength = 3.5f;      // 当前实际臂长（含遮挡收短）
    float desiredArmLength = 3.5f;  // 玩家设定臂长（armMinLength..armMaxLength）
    float shoulderOffset = 0.0f;    // 右肩偏移（仅自由相机生效，轨道相机恒为 0）
    float heightOffset = 0.0f;      // 自由相机 Q/E 升降（轨道相机恒为 0）
    bool armBlocked = false;     // 本帧是否因遮挡被收短

private:
    // 考虑遮挡后允许的最大臂长
    float AllowedArmLength(const Vec3& pivot, const Vec3& direction, float wanted,
                           const GameConfig& cfg) const;

    std::vector<Aabb> occluders_;
    bool orbit_ = true;
    float releaseTimer_ = 0.0f;  // 遮挡解除后"暂不拉远"的剩余时间（秒）
};

} // namespace lantern
