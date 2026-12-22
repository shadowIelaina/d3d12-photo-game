#pragma once
// =============================================================================
// CameraRig.h —— 第三人称弹簧臂（v0.2.0，v0.3.4 补「跟随」）
//   - 弹簧臂长度可缩放：滚轮 2..6 m（config 可调）
//   - 右肩偏移：把相机沿"右"方向平移，方便取景时不被角色挡住
//   - 遮挡检测：从注视点沿机位方向做线段 vs AABB，命中就把臂收短，
//     收短用更快的平滑系数（armSnapInFactor），恢复用常规 springLag；
//     解除遮挡后先按 armReleaseDelay 保持一小段，避免绕柱时逐帧抽动
//   - 跟随人物：目标速度前馈的一阶解析解，拖尾 = v/springLag 与帧率无关；
//     平滑出的机位再沿真实射线做一次遮挡钳制，鼠标快扫也不会扫进方块
//   - 俯仰 -60°..70°（帧率无关的指数平滑，低帧率不抖，便于测试）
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
    float heightOffset = 0.0f;      // 调试视角 Q/E 升降（锁定跟随模式下恒为 0）
    bool armBlocked = false;     // 本帧是否因遮挡被收短

private:
    // 注视点：角色胸口上方，再沿"右"方向平移 shoulderOffset（右肩偏移）
    Vec3 FocusPoint(const Vec3& actorPosition, const GameConfig& cfg) const;
    // 相机相对注视点的偏移（只含臂长，肩偏移已经在注视点里）
    Vec3 ArmOffset(float length) const;
    // 考虑遮挡后允许的最大臂长
    float AllowedArmLength(const Vec3& focus, const Vec3& direction, float wanted,
                           const GameConfig& cfg) const;
    // 跟随人物：把机位平滑到 ideal（目标速度前馈，拖尾 = v/k 与帧率无关）
    void Follow(const Vec3& ideal, const Vec3& actorPosition, float k, float dt);
    // 把"实际机位"沿 注视点→相机 的真实射线收短到遮挡允许的长度；返回是否被收短
    bool ClampToOccluders(const Vec3& focus, const GameConfig& cfg);

    std::vector<Aabb> occluders_;
    Vec3 prevIdeal_{};           // 上一帧的理想机位（跟随平滑的基准）
    Vec3 prevActorPosition_{};   // 上一帧角色位置（用位移估目标速度）
    bool followValid_ = false;   // false = 下一帧直接吸附到 ideal（传送/初始化）
    float releaseTimer_ = 0.0f;  // 遮挡解除后"暂不拉远"的剩余时间（秒）
};

} // namespace lantern
