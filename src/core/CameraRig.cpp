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

    // 传送/初始化：下一帧跟随直接吸附，不要从上一次机位慢慢飘过来
    followValid_ = false;
    releaseTimer_ = 0.0f;
    heightOffset = 0.0f;  // 回到默认机位（调试视角的升降不跨场景保留）
}

void ThirdPersonRig::Follow(const Vec3& ideal, const Vec3& actorPosition, float k, float dt) {
    if (dt <= 1e-6f) return;  // 零帧长：保持不动，避免吸附造成一次跳变
    if (!followValid_) {
        camera.position = ideal;
        prevIdeal_ = ideal;
        prevActorPosition_ = actorPosition;
        followValid_ = true;
        return;
    }

    // 一阶跟随的解析解：目标在 dt 内按"上一帧测到的速度"匀速移动时
    //   c(t) = T(t) - v/k + (c0 - T0 + v/k) * e^(-k*t)
    // 稳态拖尾恰好是 v/k，与 dt 无关。直接用 Lerp(c, T, 1-e^(-k*dt)) 的话，
    // 拖尾会变成 v*dt*(1-a)/a，帧率越低拖得越短（30 fps 比 144 fps 少 4 cm），
    // 走路时相机和角色的距离会随帧率变化。
    // 速度只取角色位移：鼠标环绕、滚轮缩放带来的机位跳变仍走普通平滑
    const Vec3 targetVelocity = (actorPosition - prevActorPosition_) * (1.0f / dt);
    const Vec3 trail = targetVelocity * (1.0f / k);
    const float decay = std::exp(-k * dt);
    camera.position = ideal - trail + (camera.position - prevIdeal_ + trail) * decay;

    prevIdeal_ = ideal;
    prevActorPosition_ = actorPosition;
}

bool ThirdPersonRig::ClampToOccluders(const Vec3& focus, const GameConfig& cfg) {
    // 平滑出来的机位不一定在"注视点→理想机位"这条射线上（鼠标快扫时更明显），
    // 所以这里按 注视点→实际机位 再收短一次，保证贴墙/绕柱都不穿模。
    const Vec3 offset = camera.position - focus;
    const float length = offset.Length();
    if (length < 1e-4f) return false;

    const Vec3 direction = offset / length;
    const float allowed = AllowedArmLength(focus, direction, length, cfg);
    if (allowed >= length - 1e-3f) return false;

    camera.position = focus + direction * allowed;
    return true;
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
    // 调试视角的 Q/E 升降（锁定跟随模式下 GameSession 会把 moveUp 清零）
    if (std::fabs(input.moveUp) > 1e-6f) {
        heightOffset = Clamp(heightOffset + input.moveUp * cfg.debugHeightSpeed * dt,
                             cfg.debugHeightMin, cfg.debugHeightMax);
    }

    const Vec3 focus = FocusPoint(actor.position, cfg);
    const Vec3 offset = ArmOffset(desiredArmLength);
    const float wanted = offset.Length();
    const Vec3 direction = wanted > 1e-4f ? offset / wanted : Vec3(0.0f, 0.0f, -1.0f);

    const float allowed = AllowedArmLength(focus, direction, wanted, cfg);
    const bool blocked = allowed < wanted - 1e-3f;
    armBlocked = blocked;

    // 遮挡迟滞：解除遮挡后先保持当前臂长一小段（armReleaseDelay），
    // 否则绕着方柱走时会在"收短-拉远"之间逐帧来回切换，看上去像相机在抽动。
    float armTarget = allowed;
    if (blocked) {
        releaseTimer_ = cfg.armReleaseDelay;
    } else if (releaseTimer_ > 0.0f) {
        releaseTimer_ = std::max(0.0f, releaseTimer_ - dt);
        armTarget = armLength;  // 迟滞窗口内按住不动
    }

    // 被墙挡住时"快速收短"，脱离遮挡后"缓慢拉远"，这是第三人称相机的常规做法
    const float armFactor = blocked ? cfg.armSnapInFactor : cfg.springLag;
    armLength = Lerp(armLength, armTarget, ExpSmoothFactor(armFactor, dt));
    armLength = Clamp(armLength, 0.35f, cfg.armMaxLength);

    const Vec3 ideal = focus + direction * armLength +
                       Vec3(0.0f, cfg.springArmHeight + heightOffset, 0.0f);
    Follow(ideal, actor.position, armFactor, dt);
    // 兜底：平滑出的机位再按真实射线收短一次，贴墙/快扫都不会穿模
    if (ClampToOccluders(focus, cfg)) armBlocked = true;

    camera.yaw = yaw;
    camera.pitch = pitch;
    camera.fovY = cfg.exploreFov;
}

} // namespace lantern
