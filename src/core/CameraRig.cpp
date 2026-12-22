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
    occluderAlpha_.assign(occluders_.size(), 1.0f);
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

bool ThirdPersonRig::SegmentHitsBox(const Vec3& from, const Vec3& to, const Aabb& box,
                                    float radius) const {
    // 线段加粗：把盒子外扩 radius，再退化成原来的"射线 vs AABB"
    const Vec3 delta = to - from;
    const float length = delta.Length();
    if (length < 1e-5f) return false;
    const Vec3 dir = delta / length;
    const float lo[3] = {box.min.x - radius, box.min.y - radius, box.min.z - radius};
    const float hi[3] = {box.max.x + radius, box.max.y + radius, box.max.z + radius};
    const float o[3] = {from.x, from.y, from.z};
    const float d[3] = {dir.x, dir.y, dir.z};

    float tMin = 0.0f;
    float tMax = length;
    for (int axis = 0; axis < 3; ++axis) {
        if (std::fabs(d[axis]) < 1e-6f) {
            if (o[axis] < lo[axis] || o[axis] > hi[axis]) return false;
            continue;
        }
        float t1 = (lo[axis] - o[axis]) / d[axis];
        float t2 = (hi[axis] - o[axis]) / d[axis];
        if (t1 > t2) std::swap(t1, t2);
        tMin = std::max(tMin, t1);
        tMax = std::min(tMax, t2);
        if (tMin > tMax) return false;
    }
    return tMin <= tMax;
}

bool ThirdPersonRig::CameraInsideSolid(const Vec3& position, const GameConfig& cfg) const {
    for (const Aabb& box : occluders_) {
        if (ContainsPoint(box, position, -cfg.fadeRayRadius)) return true;
    }
    return false;
}

void ThirdPersonRig::UpdateFade(const Vec3& pivot, const Vec3& cameraPos, float dt,
                                const GameConfig& cfg) {
    occluderAlpha_.resize(occluders_.size(), 1.0f);
    const float maxStep = cfg.fadeMaxStepPerSec * dt;
    for (size_t i = 0; i < occluders_.size(); ++i) {
        const bool blocking = SegmentHitsBox(pivot, cameraPos, occluders_[i], cfg.fadeRayRadius);
        const float target = blocking ? cfg.fadeMinAlpha : 1.0f;
        float& alpha = occluderAlpha_[i];
        const float next = Lerp(alpha, target, ExpSmoothFactor(cfg.fadeSpeed, dt));
        alpha = Clamp(alpha + Clamp(next - alpha, -maxStep, maxStep), 0.0f, 1.0f);
    }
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
    // v0.3.10：遮挡靠淡出解决，机位不再因遮挡收短；只有相机真的在实体内部才兜底
    armLength = desiredArmLength;
    if (CameraInsideSolid(pivot + direction * desiredArmLength, cfg)) {
        armLength = AllowedArmLength(pivot, direction, desiredArmLength, cfg);
    }
    armBlocked = armLength < desiredArmLength - 1e-3f;

    camera.position = pivot + direction * armLength;
    camera.lookAt = pivot;
    camera.lookAtValid = true;
    camera.rollDeg = 0.0f;
    camera.yaw = yaw;
    camera.pitch = pitch;
    camera.fovY = cfg.exploreFov;
    UpdateFade(pivot, camera.position, 1.0f / 60.0f, cfg);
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

    // ---- 2b. 机位不因遮挡而改变：臂长/俯仰/方位一律用玩家指定的值 ----
    // 遮挡只影响"淡出谁"，不影响"相机在哪"。唯一的例外是相机确实落在实体内部
    // （极端情况，例如玩家挤在两堵墙之间），此时才兜底收臂到 0.8 m 下限。
    const Vec3 direction = -ForwardFromYawPitch(yaw, pitch);  // 单位向量：枢轴 → 相机
    const Vec3 wantedPos = pivot + direction * desiredArmLength;

    float allowed = desiredArmLength;
    if (CameraInsideSolid(wantedPos, cfg)) {
        allowed = AllowedArmLength(pivot, direction, desiredArmLength, cfg);
    }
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
    camera.yaw = yaw;
    camera.pitch = pitch;
    camera.fovY = cfg.exploreFov;

    // ---- 6. 遮挡淡出：谁夹在枢轴与机位之间，就把谁淡出（机位本身不动）----
    UpdateFade(pivot, camera.position, dt, cfg);
}

} // namespace lantern
