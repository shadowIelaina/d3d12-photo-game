// =============================================================================
// CharacterController.cpp
// =============================================================================
#include "CharacterController.h"

#include <algorithm>
#include <cmath>

namespace lantern {

void CharacterController::SetColliders(std::vector<Aabb> colliders) {
    colliders_ = std::move(colliders);
}

bool CharacterController::SlopeAllowed(float rise, float run, const GameConfig& cfg) {
    if (rise <= 1e-5f) return true;   // 下坡/平地永远允许
    if (run <= 1e-5f) return false;   // 原地往上抬 = 垂直墙
    const float slope = std::atan2(rise, run);
    return slope <= Deg2Rad(cfg.maxSlopeDeg) + 1e-4f;
}

float CharacterController::GroundHeightAt(const Vec3& position, float feetY,
                                          const GameConfig& cfg) const {
    // 灰盒地面固定在 y=0；台面只有"不高过 stepHeight"的才算能站
    float best = 0.0f;
    const float limit = feetY + cfg.stepHeight + 1e-3f;
    for (const Aabb& box : colliders_) {
        if (position.x < box.min.x || position.x > box.max.x) continue;
        if (position.z < box.min.z || position.z > box.max.z) continue;
        if (box.max.y > limit) continue;      // 太高，迈不上去
        if (box.max.y < 0.0f) continue;
        best = std::max(best, box.max.y);
    }
    return best;
}

Vec3 CharacterController::ResolvePenetration(const Vec3& position, float feetY,
                                             const GameConfig& cfg, bool& hit) const {
    Vec3 p = position;
    p.y = feetY;
    const float radius = cfg.actorRadius;

    // 多迭代几次，避免被两个相邻方块来回推挤
    for (int iter = 0; iter < 4; ++iter) {
        bool moved = false;
        for (const Aabb& box : colliders_) {
            // 可迈上的矮台阶不算墙；头顶之上 / 脚底之下也跳过
            if (box.max.y <= feetY + cfg.stepHeight + 1e-3f) continue;
            if (box.min.y >= feetY + cfg.actorHeight) continue;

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
                               const GameConfig& cfg, float dt) const {
    const Vec3 before = state.position;
    Vec3 target = before + displacement;

    bool hit = false;
    const Vec3 resolved = ResolvePenetration(Vec3(target.x, before.y, target.z), before.y, cfg, hit);

    const float dx = resolved.x - before.x;
    const float dz = resolved.z - before.z;
    const float run = std::sqrt(dx * dx + dz * dz);
    const float groundY = GroundHeightAt(resolved, before.y, cfg);
    const float rise = groundY - before.y;

    // 台阶高度以内直接迈上去；超过台阶高度的抬升才用 45° 坡度规则否决
    const bool isStep = rise <= cfg.stepHeight + 1e-4f;
    if (!isStep && run > 1e-4f && rise > 1e-4f && !SlopeAllowed(rise, run, cfg)) {
        state.position = before;
        state.velocity = Vec3(0.0f, 0.0f, 0.0f);
        return true;
    }

    // 台阶/落差：脚底按 stepSmoothSpeed 靠拢目标地面高度，而不是单帧跳到位。
    // 只影响竖直视觉平滑，horizontal 解算与坡度判定都用原始值。
    float newY = groundY;
    const float maxRise = std::max(cfg.stepSmoothSpeed, 1e-3f) * dt;
    if (std::fabs(groundY - before.y) > maxRise) {
        newY = before.y + (groundY > before.y ? maxRise : -maxRise);
    }
    state.position = Vec3(resolved.x, newY, resolved.z);
    return hit;
}

bool CharacterController::MoveFree(CharacterState& state, const Vec3& displacement,
                                   const GameConfig& cfg) const {
    const Vec3 before = state.position;
    bool hit = false;
    // 用当前脚底高度做"可迈上/头顶之上"过滤，只有真正的墙才推人；
    // 竖直分量完全交给调用方（跳跃重力 / 飞行升降）。
    const Vec3 resolved =
        ResolvePenetration(Vec3(before.x + displacement.x, before.y, before.z + displacement.z),
                           before.y, cfg, hit);
    state.position.x = resolved.x;
    state.position.z = resolved.z;
    state.position.y = before.y + displacement.y;
    return hit;
}

} // namespace lantern
