#pragma once
// =============================================================================
// CharacterController.h —— 角色移动与简单碰撞
// 角色简化成竖直胶囊（XZ 平面上是圆），灰盒方块是 AABB，
// 只做水平推挤 + 地面钳制，不做重力/跳跃，够用且稳定。
// =============================================================================
#include <vector>

#include "GameConfig.h"
#include "LanternMath.h"

namespace lantern {

struct CharacterState {
    Vec3 position{0.0f, 0.0f, 0.0f};
    float yaw = 0.0f;  // 朝向（弧度）
};

class CharacterController {
public:
    void SetColliders(std::vector<Aabb> colliders);
    const std::vector<Aabb>& Colliders() const { return colliders_; }

    // 位移后解决穿插；返回是否撞到了方块
    bool Move(CharacterState& state, const Vec3& displacement, const GameConfig& cfg) const;

private:
    Vec3 ResolvePenetration(const Vec3& position, const GameConfig& cfg, bool& hit) const;

    std::vector<Aabb> colliders_;
};

} // namespace lantern
