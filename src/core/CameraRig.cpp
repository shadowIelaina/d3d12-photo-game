// =============================================================================
// CameraRig.cpp
// =============================================================================
#include "CameraRig.h"

namespace lantern {

Vec3 ThirdPersonRig::DesiredPosition(const Vec3& focus, const GameConfig& cfg) const {
    const Vec3 forward = ForwardFromYawPitch(yaw, pitch);
    return focus - forward * cfg.springArmLength + Vec3(0.0f, cfg.springArmHeight, 0.0f);
}

void ThirdPersonRig::SnapTo(const Vec3& actorPosition, float actorYaw, const GameConfig& cfg) {
    yaw = actorYaw;
    pitch = Deg2Rad(-8.0f);
    const Vec3 focus = actorPosition + Vec3(0.0f, cfg.springFocusHeight, 0.0f);
    camera.position = DesiredPosition(focus, cfg);
    camera.yaw = yaw;
    camera.pitch = pitch;
    camera.fovY = cfg.exploreFov;
}

void ThirdPersonRig::Update(const CharacterState& actor, const InputState& input, float dt,
                            const GameConfig& cfg) {
    yaw = WrapAngle(yaw + input.lookYaw);
    pitch = Clamp(pitch + input.lookPitch, Deg2Rad(cfg.springPitchMin),
                  Deg2Rad(cfg.springPitchMax));

    const Vec3 focus = actor.position + Vec3(0.0f, cfg.springFocusHeight, 0.0f);
    const Vec3 desired = DesiredPosition(focus, cfg);
    const float t = ExpSmoothFactor(cfg.springLag, dt);
    camera.position = Lerp(camera.position, desired, t);
    camera.yaw = yaw;
    camera.pitch = pitch;
    camera.fovY = cfg.exploreFov;
}

} // namespace lantern
