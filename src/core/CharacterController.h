#pragma once
// =============================================================================
// CharacterController.h —— 角色移动与碰撞
// 角色是竖直胶囊（XZ 平面上是圆），灰盒方块是 AABB。
// v0.2.0 增加：台阶高度（可直接迈上）、坡度限制（>45° 走不上去）、
// 以及水平速度状态（加速度/减速度在 GameSession 里积分）。
// =============================================================================
#include <vector>

#include "GameConfig.h"
#include "LanternMath.h"

namespace lantern {

struct CharacterState {
    Vec3 position{0.0f, 0.0f, 0.0f};
    float yaw = 0.0f;            // 朝向（弧度）
    Vec3 velocity{0.0f, 0.0f, 0.0f};  // 水平速度（m/s），用于加减速与转向
    // v0.3.8 跳跃 / 飞行：垂直运动由 GameSession 积分，y 不再恒等于地面高度
    float verticalVelocity = 0.0f;  // 竖直速度（m/s，向上为正）
    bool onGround = true;           // 是否站在地面/台面上
    bool flying = false;            // 是否处于飞行（不受重力）
};

class CharacterController {
public:
    void SetColliders(std::vector<Aabb> colliders);
    const std::vector<Aabb>& Colliders() const { return colliders_; }

    // 带地形处理的位移：先解穿插，再按台阶/坡度决定脚底高度。
    // 返回是否撞到了方块（作为墙），或因为坡度过陡被拒绝。
    bool Move(CharacterState& state, const Vec3& displacement, const GameConfig& cfg,
              float dt = 1.0f / 60.0f) const;

    // 跳跃/飞行时的位移：只解 XZ 方向的穿墙，竖直位置由调用方积分（不吸到地面）
    bool MoveFree(CharacterState& state, const Vec3& displacement, const GameConfig& cfg) const;

    // 脚下的可站立高度：台面高于 feetY + stepHeight 的方块不算地面。
    float GroundHeightAt(const Vec3& position, float feetY, const GameConfig& cfg) const;

    // rise/run 是否在允许坡度内（台阶也是 rise/run 的特例）
    static bool SlopeAllowed(float rise, float run, const GameConfig& cfg);

private:
    Vec3 ResolvePenetration(const Vec3& position, float feetY, const GameConfig& cfg,
                            bool& hit) const;

    std::vector<Aabb> colliders_;
};

} // namespace lantern
