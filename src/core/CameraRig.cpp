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

Vec3 ThirdPersonRig::FocusPoint(const Vec3& actorPosition, const GameConfig& cfg) const {
    // 右肩偏移作用在注视点上（而不是斜拉相机），这样 |臂长| 就严格等于 armLength，
    // 缩放边界 2..6 米才是可测的确定值。
    const Vec3 right(std::cos(yaw), 0.0f, -std::sin(yaw));
    return actorPosition + Vec3(0.0f, cfg.springFocusHeight, 0.0f) + right * shoulderOffset;
}

Vec3 ThirdPersonRig::ArmOffset(float length) const {
    const Vec3 forward = ForwardFromYawPitch(yaw, pitch);
    return Vec3(0.0f, 0.0f, 0.0f) - forward * length;
}

float ThirdPersonRig::AllowedArmLength(const Vec3& focus, const Vec3& direction, float wanted,
                                       const GameConfig& cfg) const {
    float allowed = wanted;
    for (const Aabb& box : occluders_) {
        const float hit = SegmentHit(focus, direction, wanted, box, cfg.armCollisionPadding);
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
    if (shoulderOffset == 0.0f) shoulderOffset = cfg.shoulderOffsetDefault;

    const Vec3 focus = FocusPoint(actorPosition, cfg);
    const Vec3 offset = ArmOffset(desiredArmLength);
    const float wanted = offset.Length();
    const Vec3 direction = wanted > 1e-4f ? offset / wanted : Vec3(0.0f, 0.0f, -1.0f);
    armLength = AllowedArmLength(focus, direction, wanted, cfg);
    armBlocked = armLength < wanted - 1e-3f;

    camera.position = focus + direction * armLength + Vec3(0.0f, cfg.springArmHeight, 0.0f);
    camera.yaw = yaw;
    camera.pitch = pitch;
    camera.fovY = cfg.exploreFov;
}

void ThirdPersonRig::Update(const CharacterState& actor, const InputState& input, float dt,
                            const GameConfig& cfg) {
    yaw = WrapAngle(yaw + input.lookYaw);
    pitch = Clamp(pitch + input.lookPitch, Deg2Rad(cfg.springPitchMin),
                  Deg2Rad(cfg.springPitchMax));

    // 滚轮缩放（探索模式）：正值 = 向前滚 = 拉近（臂变短），与 FOV 缩小的手感一致
    if (std::fabs(input.armZoom) > 1e-6f) {
        desiredArmLength = Clamp(desiredArmLength - input.armZoom * cfg.armZoomStep,
                                 cfg.armMinLength, cfg.armMaxLength);
    }
    if (std::fabs(input.shoulderDelta) > 1e-6f) {
        shoulderOffset = Clamp(shoulderOffset + input.shoulderDelta, cfg.shoulderOffsetMin,
                               cfg.shoulderOffsetMax);
    }

    const Vec3 focus = FocusPoint(actor.position, cfg);
    const Vec3 offset = ArmOffset(desiredArmLength);
    const float wanted = offset.Length();
    const Vec3 direction = wanted > 1e-4f ? offset / wanted : Vec3(0.0f, 0.0f, -1.0f);

    const float allowed = AllowedArmLength(focus, direction, wanted, cfg);
    armBlocked = allowed < wanted - 1e-3f;

    // 被墙挡住时"快速收短"，脱离遮挡后"缓慢拉远"，这是第三人称相机的常规做法
    const float armFactor = armBlocked ? cfg.armSnapInFactor : cfg.springLag;
    armLength = Lerp(armLength, allowed, ExpSmoothFactor(armFactor, dt));
    armLength = Clamp(armLength, 0.35f, cfg.armMaxLength);

    const Vec3 desired = focus + direction * armLength + Vec3(0.0f, cfg.springArmHeight, 0.0f);
    const float posFactor = armBlocked ? cfg.armSnapInFactor : cfg.springLag;
    camera.position = Lerp(camera.position, desired, ExpSmoothFactor(posFactor, dt));
    camera.yaw = yaw;
    camera.pitch = pitch;
    camera.fovY = cfg.exploreFov;
}

} // namespace lantern
