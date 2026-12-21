// =============================================================================
// CharacterController.cpp
// =============================================================================
#include "CharacterController.h"

namespace lantern {

void CharacterController::SetColliders(std::vector<Aabb> colliders) {
    colliders_ = std::move(colliders);
}

Vec3 CharacterController::ResolvePenetration(const Vec3& position, const GameConfig& cfg,
                                             bool& hit) const {
    Vec3 p = position;
    p.y = 0.0f;
    const float radius = cfg.actorRadius;

    // 多迭代几次，避免被两个相邻方块来回推挤
    for (int iter = 0; iter < 4; ++iter) {
        bool moved = false;
        for (const Aabb& box : colliders_) {
            // 竖直方向不重叠的方块直接跳过（头顶之上 / 脚底之下）
            if (box.max.y <= 0.02f || box.min.y >= cfg.actorHeight) continue;

            const float clampedX = Clamp(p.x, box.min.x, box.max.x);
            const float clampedZ = Clamp(p.z, box.min.z, box.max.z);
            float dx = p.x - clampedX;
            float dz = p.z - clampedZ;
            float distSq = dx * dx + dz * dz;

            if (distSq >= radius * radius) continue;

            if (distSq > 1e-8f) {
                const float dist = std::sqrt(distSq);
                const float push = radius - dist;
                p.x += (dx / dist) * push;
                p.z += (dz / dist) * push;
            } else {
                // 圆心已经在方块内部：沿最近的一面推出去
                const float toMinX = p.x - box.min.x;
                const float toMaxX = box.max.x - p.x;
                const float toMinZ = p.z - box.min.z;
                const float toMaxZ = box.max.z - p.z;
                const float minPen = std::min(std::min(toMinX, toMaxX), std::min(toMinZ, toMaxZ));
                if (minPen == toMinX) {
                    p.x = box.min.x - radius;
                } else if (minPen == toMaxX) {
                    p.x = box.max.x + radius;
                } else if (minPen == toMinZ) {
                    p.z = box.min.z - radius;
                } else {
                    p.z = box.max.z + radius;
                }
            }
            hit = true;
            moved = true;
        }
        if (!moved) break;
    }
    return p;
}

bool CharacterController::Move(CharacterState& state, const Vec3& displacement,
                               const GameConfig& cfg) const {
    Vec3 target = state.position + displacement;
    target.y = 0.0f;
    bool hit = false;
    const Vec3 resolved = ResolvePenetration(target, cfg, hit);
    state.position = resolved;
    state.position.y = 0.0f;  // 灰盒没有高度差，脚底始终贴地
    return hit;
}

} // namespace lantern
