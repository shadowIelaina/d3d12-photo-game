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
        const float hit = SegmentHit(pivot, direction, wanted, box, cfg.armCollisionPadding);
        if (hit < allowed) allowed = hit;
    }
    // 留一点最小距离，避免相机钻进角色身体
    return Clamp(allowed, 0.35f, cfg.armMaxLength);
}

void ThirdPersonRig::SetArmLength(float length, const GameConfig& cfg) {
    desiredArmLength = Clamp(length, cfg.armMinLength, cfg.armMaxLength);
    armLength = desiredArmLength;
}

void ThirdPersonRig::SetShoulderOffset(float offset, const GameConfig& cfg) {
    shoulderOffset = Clamp(offset, cfg.shoulderOffsetMin, cfg.shoulderOffsetMax);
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

    releaseTimer_ = 0.0f;
    heightOffset = 0.0f;  // 自由相机的升降不跨场景保留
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

    if (orbit_) {
        // 轨道相机：禁止肩部横移与升降，机位只由 yaw/pitch + 臂长决定
        shoulderOffset = 0.0f;
        heightOffset = 0.0f;
    } else {
        if (std::fabs(input.shoulderDelta) > 1e-6f) {
            shoulderOffset = Clamp(shoulderOffset + input.shoulderDelta, cfg.shoulderOffsetMin,
                                   cfg.shoulderOffsetMax);
        }
        if (std::fabs(input.moveUp) > 1e-6f) {
            heightOffset = Clamp(heightOffset + input.moveUp * cfg.debugHeightSpeed * dt,
                                 cfg.debugHeightMin, cfg.debugHeightMax);
        }
    }

    // ---- 2. 取当帧真实枢轴（不平滑）并做弹簧臂射线 ----
    const Vec3 pivot = PivotPoint(actor.position, cfg);
    // 自由相机的肩偏移作用在注视点上，臂长仍严格等于 armLength
    const Vec3 right(std::cos(yaw), 0.0f, -std::sin(yaw));
    const Vec3 lookAnchor = orbit_ ? pivot : pivot + right * shoulderOffset;

    // 弹簧臂方向：枢轴 → 相机，只由 yaw/pitch 决定（单位向量）
    const Vec3 direction = -ForwardFromYawPitch(yaw, pitch);
    const float wanted = desiredArmLength;

    const float allowed = AllowedArmLength(lookAnchor, direction, wanted, cfg);
    const bool blocked = allowed < wanted - 1e-3f;
    armBlocked = blocked;

    // 遮挡迟滞（默认 armReleaseDelay = 0，等于不启用）
    float armTarget = allowed;
    if (blocked) {
        releaseTimer_ = cfg.armReleaseDelay;
    } else if (releaseTimer_ > 0.0f) {
        releaseTimer_ = std::max(0.0f, releaseTimer_ - dt);
        armTarget = armLength;  // 迟滞窗口内按住不动
    }

    // ---- 3. 平滑只作用于臂长：收短快（k=30）、伸张慢（k=4），与帧率无关 ----
    const float armK = blocked ? cfg.armSnapInFactor : cfg.springLag;
    armLength = Lerp(armLength, armTarget, ExpSmoothFactor(armK, dt));
    armLength = Clamp(armLength, 0.35f, cfg.armMaxLength);

    // ---- 4. 机位 = 枢轴 + 偏移（无位置滞后、无速度前瞻）----
    camera.position = lookAnchor + direction * armLength;
    if (!orbit_) camera.position += Vec3(0.0f, heightOffset, 0.0f);

    // ---- 5. 轨道相机 LookAt 真实枢轴，枢轴必在画面中心 ----
    camera.lookAtValid = orbit_;
    camera.lookAt = pivot;
    camera.yaw = yaw;
    camera.pitch = pitch;
    camera.fovY = cfg.exploreFov;
}

} // namespace lantern
