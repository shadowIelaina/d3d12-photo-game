// =============================================================================
// CameraRig.cpp
// =============================================================================
#include "CameraRig.h"

#include <algorithm>
#include <cmath>

namespace lantern {
namespace {

// 线段 origin + t*dir（t ∈ [0, maxLen]）与 AABB 求交，返回最近命中参数；
// 没有命中返回 maxLen。padding 让相机与墙面保持一点间隙。
float SegmentHit(const Vec3& origin, const Vec3& dir, float maxLen, const Aabb& box,
                 float padding) {
    const float lo[3] = {box.min.x - padding, box.min.y - padding, box.min.z - padding};
    const float hi[3] = {box.max.x + padding, box.max.y + padding, box.max.z + padding};
    const float o[3] = {origin.x, origin.y, origin.z};
    const float d[3] = {dir.x, dir.y, dir.z};

    float tMin = 0.0f;
    float tMax = maxLen;
    for (int axis = 0; axis < 3; ++axis) {
        if (std::fabs(d[axis]) < 1e-6f) {
            if (o[axis] < lo[axis] || o[axis] > hi[axis]) return maxLen;
            continue;
        }
        float t1 = (lo[axis] - o[axis]) / d[axis];
        float t2 = (hi[axis] - o[axis]) / d[axis];
        if (t1 > t2) std::swap(t1, t2);
        tMin = std::max(tMin, t1);
        tMax = std::min(tMax, t2);
        if (tMin > tMax) return maxLen;
    }
    return (tMin > 0.0f && tMin <= maxLen) ? tMin : maxLen;
}

// 点在盒子内（含外扩 padding）
bool ContainsPoint(const Aabb& box, const Vec3& p, float padding) {
    return p.x >= box.min.x - padding && p.x <= box.max.x + padding &&
           p.y >= box.min.y - padding && p.y <= box.max.y + padding &&
           p.z >= box.min.z - padding && p.z <= box.max.z + padding;
}

} // namespace

void ThirdPersonRig::SetOccluders(std::vector<Aabb> occluders) {
    occluders_ = std::move(occluders);
}

Vec3 ThirdPersonRig::PivotPoint(const Vec3& actorPosition, const GameConfig& cfg) const {
    // 真实枢轴：当帧人物位置 + 枢轴高度。不含肩偏移，也不做任何平滑。
    return actorPosition + Vec3(0.0f, cfg.orbitPivotHeight, 0.0f);
}

float ThirdPersonRig::AllowedArmLength(const Vec3& pivot, const Vec3& direction, float wanted,
                                       const GameConfig& cfg) const {
    float allowed = wanted;
    for (const Aabb& box : occluders_) {
        // 枢轴已经在盒子里 = 角色自身碰撞体 / 把人物整个包住的贴身道具：
        // 从内部起射线没有意义，直接忽略，否则会算出 0.1~0.4 米的"遮挡"，
        // 把相机挤进人物身体里（v0.3.6 的 bug）。
        if (ContainsPoint(box, pivot, 0.0f)) continue;
        // 先用"不含安全缝"的原始射线求交，再退回 armCollisionPadding 的间隙：
        // 这样贴墙（近到不足一个间隙）时得到的是 0.8 米下限，而不是"起点在盒内→当作没遮挡"。
        const float reach = wanted + cfg.armCollisionPadding;
        const float hit = SegmentHit(pivot, direction, reach, box, 0.0f);
        if (hit <= reach) {
            allowed = std::min(allowed, hit - cfg.armCollisionPadding);
        }
    }
    // 规格硬约束：臂长任何情况下都不低于 armMinLength（0.8 m）。
    // 贴墙极近时宁可让相机与遮挡物重叠一帧，也不贴到人物身上。
    return Clamp(allowed, cfg.armMinLength, cfg.armMaxLength);
}

void ThirdPersonRig::SearchAvoid(const Vec3& pivot, float baseYaw, float basePitch, float wanted,
                                 const GameConfig& cfg, float& pitchOffset,
                                 float& yawOffset) const {
    pitchOffset = 0.0f;
    yawOffset = 0.0f;

    const float stepP = Deg2Rad(cfg.avoidPitchStepDeg);
    const float maxP = Deg2Rad(cfg.avoidPitchMaxDeg);
    const float stepY = Deg2Rad(cfg.avoidYawStepDeg);
    const float maxY = Deg2Rad(cfg.avoidYawMaxDeg);
    // 注意方向约定：机位 = 枢轴 - forward(pitch) * 臂长，所以"把相机抬高"是
    // pitch 变小（更负），下限是 springPitchMin。
    const float liftLimit = Deg2Rad(cfg.springPitchMin);
    if (stepP <= 0.0f && stepY <= 0.0f) return;

    auto clear = [&](float yawRad, float pitchRad) {
        const Vec3 dir = -ForwardFromYawPitch(yawRad, pitchRad);
        return AllowedArmLength(pivot, dir, wanted, cfg) >= wanted - 1e-3f;
    };

    // 1) 优先抬高：相机沿球面往上挪，越过矮墙/柱子顶部
    for (float up = stepP; up <= maxP + 1e-4f; up += stepP) {
        const float p = std::max(basePitch - up, liftLimit);
        if (clear(baseYaw, p)) {
            pitchOffset = p - basePitch;
            return;
        }
        if (p <= liftLimit + 1e-4f) break;
    }

    // 2) 再横向偏转：先当前高度，再抬到上限后左右扫
    for (int lift = 0; lift < 2; ++lift) {
        const float p = (lift == 0) ? basePitch : std::max(basePitch - maxP, liftLimit);
        const float yaws[2] = {1.0f, -1.0f};
        for (float dy = stepY; dy <= maxY + 1e-4f; dy += stepY) {
            for (float sign : yaws) {
                if (clear(baseYaw + sign * dy, p)) {
                    pitchOffset = p - basePitch;
                    yawOffset = sign * dy;
                    return;
                }
            }
        }
    }
    // 3) 球面上找不到：交给收臂（调用方按 AllowedArmLength 收短）
}

void ThirdPersonRig::SetArmLength(float length, const GameConfig& cfg) {
    desiredArmLength = Clamp(length, cfg.armMinLength, cfg.armMaxLength);
    armLength = desiredArmLength;
}

void ThirdPersonRig::SnapTo(const Vec3& actorPosition, float actorYaw, const GameConfig& cfg) {
    yaw = actorYaw;
    pitch = Deg2Rad(-8.0f);
    if (desiredArmLength <= 0.0f) desiredArmLength = cfg.springArmLength;

    const Vec3 pivot = PivotPoint(actorPosition, cfg);
    const Vec3 direction = -ForwardFromYawPitch(yaw, pitch);  // 单位向量：枢轴 → 相机
    armLength = AllowedArmLength(pivot, direction, desiredArmLength, cfg);
    armBlocked = armLength < desiredArmLength - 1e-3f;

    camera.position = pivot + direction * armLength;
    camera.lookAt = pivot;
    camera.lookAtValid = true;
    camera.rollDeg = 0.0f;
    camera.yaw = yaw;
    camera.pitch = pitch;
    camera.fovY = cfg.exploreFov;
    avoidPitch = 0.0f;
    avoidYaw = 0.0f;
}

void ThirdPersonRig::Update(const CharacterState& actor, const InputState& input, float dt,
                            const GameConfig& cfg) {
    // ---- 1. 先更新 yaw / pitch ----
    yaw = WrapAngle(yaw + input.lookYaw);
    pitch = Clamp(pitch + input.lookPitch, Deg2Rad(cfg.springPitchMin),
                  Deg2Rad(cfg.springPitchMax));

    // 滚轮缩放：正值 = 向前滚 = 拉近（臂变短），与 FOV 缩小的手感一致
    if (std::fabs(input.armZoom) > 1e-6f) {
        desiredArmLength = Clamp(desiredArmLength - input.armZoom * cfg.armZoomStep,
                                 cfg.armMinLength, cfg.armMaxLength);
    }

    // ---- 2. 取当帧真实枢轴（不平滑）并做弹簧臂射线 ----
    const Vec3 pivot = PivotPoint(actor.position, cfg);

    // ---- 2b. 遮挡规避：期望机位被挡住时，先在球面上抬高/横向绕开 ----
    const bool userTurning = (std::fabs(input.lookYaw) + std::fabs(input.lookPitch)) > 1e-5f;
    float targetPitch = 0.0f;
    float targetYaw = 0.0f;
    if (cfg.avoidEnabled && !userTurning) {
        const Vec3 wantedDir = -ForwardFromYawPitch(yaw, pitch);
        if (AllowedArmLength(pivot, wantedDir, desiredArmLength, cfg) <
            desiredArmLength - 1e-3f) {
            SearchAvoid(pivot, yaw, pitch, desiredArmLength, cfg, targetPitch, targetYaw);
        }
    }
    // 玩家一转视角就让位（输入优先）：目标归零 + 更快收敛，仍受每帧限速约束
    const float avoidK = userTurning ? cfg.avoidSmoothK * cfg.avoidUserBoost : cfg.avoidSmoothK;
    const float maxStep = Deg2Rad(cfg.avoidMaxSpeedDeg) * dt;
    auto approach = [&](float current, float target) {
        const float next = Lerp(current, target, ExpSmoothFactor(avoidK, dt));
        return current + Clamp(next - current, -maxStep, maxStep);
    };
    avoidPitch = approach(avoidPitch, targetPitch);
    avoidYaw = approach(avoidYaw, targetYaw);

    const float effYaw = yaw + avoidYaw;
    const float effPitch =
        Clamp(pitch + avoidPitch, Deg2Rad(cfg.springPitchMin), Deg2Rad(cfg.springPitchMax));
    const Vec3 direction = -ForwardFromYawPitch(effYaw, effPitch);  // 单位向量：枢轴 → 相机

    const float allowed = AllowedArmLength(pivot, direction, desiredArmLength, cfg);
    armBlocked = allowed < desiredArmLength - 1e-3f;

    // ---- 3. 平滑只作用于臂长：收短 armShrinkK、伸张 armGrowK，都与帧率无关 ----
    const float armK = armBlocked ? cfg.armShrinkK : cfg.armGrowK;
    float next = Lerp(armLength, allowed, ExpSmoothFactor(armK, dt));
    // 收短限速：k=30 在 30 fps 下几乎是一帧到位，转视角时会"突然变大"；
    // 这里再按 m/s 限速，臂长只能匀速收回，画面不会跳。
    if (next < armLength) {
        next = std::max(next, armLength - cfg.armShrinkMaxSpeed * dt);
    }
    armLength = Clamp(next, cfg.armMinLength, cfg.armMaxLength);

    // ---- 4. 机位 = 枢轴 + 偏移（无位置滞后、无速度前瞻）----
    camera.position = pivot + direction * armLength;

    // ---- 5. LookAt 真实枢轴，枢轴必在画面中心 ----
    camera.lookAtValid = true;
    camera.lookAt = pivot;
    camera.yaw = effYaw;
    camera.pitch = effPitch;
    camera.fovY = cfg.exploreFov;
}

} // namespace lantern
