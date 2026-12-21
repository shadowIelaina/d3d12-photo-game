#pragma once
// =============================================================================
// CameraRig.h —— 第三人称弹簧臂
// 相机不用物理弹簧，而是帧率无关的指数平滑逼近理想机位：
// 行为稳定、低帧率不抖、也方便测试。
// =============================================================================
#include "CharacterController.h"
#include "GameConfig.h"
#include "PhotoTypes.h"

namespace lantern {

class ThirdPersonRig {
public:
    // 传送/初始化时直接吸附到理想机位
    void SnapTo(const Vec3& actorPosition, float actorYaw, const GameConfig& cfg);
    // 每帧跟随：鼠标控制 yaw/pitch，位置平滑跟随注视点
    void Update(const CharacterState& actor, const InputState& input, float dt,
                const GameConfig& cfg);

    CameraState camera;
    float yaw = 0.0f;
    float pitch = -0.14f;  // 默认略微俯视

private:
    Vec3 DesiredPosition(const Vec3& focus, const GameConfig& cfg) const;
};

} // namespace lantern
