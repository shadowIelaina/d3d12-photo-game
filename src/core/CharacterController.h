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
};

class CharacterController {
public:
    void SetColliders(std::vector<Aabb> colliders);
    const std::vector<Aabb>& Colliders() const { return colliders_; }

    // 带地形处理的位移：先解穿插，再按台阶/坡度决定脚底高度。
    // 返回是否撞到了方块（作为墙），或因为坡度过陡被拒绝。
    bool Move(CharacterState& state, const Vec3& displacement, const GameConfig& cfg) const;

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
