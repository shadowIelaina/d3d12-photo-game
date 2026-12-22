#pragma once
// =============================================================================
// CameraRig.h —— 第三人称弹簧臂（v0.2.0）
//   - 弹簧臂长度可缩放：滚轮 2..6 m（config 可调）
//   - 右肩偏移：把相机沿"右"方向平移，方便取景时不被角色挡住
//   - 遮挡检测：从注视点沿机位方向做线段 vs AABB，命中就把臂收短，
//     收短用更快的平滑系数（armSnapInFactor），恢复用常规 springLag
//   - 俯仰 -60°..70°，帧率无关的指数平滑（低帧率不抖，便于测试）
// =============================================================================
#include <vector>

#include "CharacterController.h"
#include "GameConfig.h"
#include "PhotoTypes.h"

namespace lantern {

class ThirdPersonRig {
public:
    void SetOccluders(std::vector<Aabb> occluders);

    // 传送/初始化时直接吸附到理想机位
    void SnapTo(const Vec3& actorPosition, float actorYaw, const GameConfig& cfg);
    // 每帧跟随：鼠标控制 yaw/pitch，滚轮缩放臂长，位置平滑跟随
    void Update(const CharacterState& actor, const InputState& input, float dt,
                const GameConfig& cfg);

    // 设置（来自 ini / 设置面板）
    void SetArmLength(float length, const GameConfig& cfg);
    void SetShoulderOffset(float offset, const GameConfig& cfg);

    CameraState camera;
    float yaw = 0.0f;
    float pitch = -0.14f;        // 默认略微俯视
    float armLength = 3.6f;      // 当前实际臂长（含遮挡收短）
    float desiredArmLength = 3.6f;  // 玩家设定臂长（2..6）
    float shoulderOffset = 0.45f;   // 右肩偏移
    bool armBlocked = false;     // 本帧是否因遮挡被收短

private:
    // 注视点：角色胸口上方，再沿"右"方向平移 shoulderOffset（右肩偏移）
    Vec3 FocusPoint(const Vec3& actorPosition, const GameConfig& cfg) const;
    // 相机相对注视点的偏移（只含臂长，肩偏移已经在注视点里）
    Vec3 ArmOffset(float length) const;
    // 考虑遮挡后允许的最大臂长
    float AllowedArmLength(const Vec3& focus, const Vec3& direction, float wanted,
                           const GameConfig& cfg) const;

    std::vector<Aabb> occluders_;
};

} // namespace lantern
