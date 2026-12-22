// =============================================================================
// GameSession.cpp —— 玩法总装
// =============================================================================
#include "GameSession.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lantern {

GameSession::GameSession(const SceneDefinition& scene, const GameConfig& cfg)
    : scene_(scene), cfg_(cfg) {
    controller_.SetColliders(BuildColliders(scene_));
    occluders_ = BuildOccluders(scene_);
    photoFov_ = cfg_.photoFovDefault;

    actor_.position = scene_.playerStart;
    actor_.yaw = Deg2Rad(scene_.playerYawDeg);
    rig_.SetOccluders(occluders_);
    rig_.SetArmLength(cfg_.springArmLength, cfg_);
    rig_.SetShoulderOffset(cfg_.shoulderOffsetDefault, cfg_);
    rig_.SnapTo(actor_.position, actor_.yaw, cfg_);
    // 进场景的第一帧就要看到人物：默认锁定跟随，机位对准人物包围盒中心
    SyncCameraFromRig();
}

Vec3 GameSession::SubjectCenter() const {
    return actor_.position + Vec3(0.0f, cfg_.subjectCenterHeight, 0.0f);
}

bool GameSession::InShootingZone() const {
    const Vec3 d = actor_.position - scene_.spot.center;
    const float radius = scene_.spot.radius > 0.0f ? scene_.spot.radius : cfg_.enterAimRadius;
    return (d.XZ().Length() <= radius);
}

void GameSession::AimAtSubject() {
    const Vec3 dir = SubjectCenter() - camera_.position;
    const float len = dir.Length();
    if (len < 1e-4f) return;
    camera_.yaw = YawFromDirection(dir);
    camera_.pitch = std::asin(Clamp(dir.y / len, -1.0f, 1.0f));
}

void GameSession::SyncCameraFromRig() {
    camera_ = rig_.camera;
    // 锁定跟随模式：朝向不由鼠标决定，而是每帧"看向人物"（包围盒中心），
    // 首帧、传送、从拍照返回都会走这里，保证进场景就能看到人物。
    if (cameraMode_ == ECameraMode::Follow) AimAtSubject();
}

bool GameSession::ToggleCameraMode() {
    // 拍照态的机位是独立的定点取景相机，切模式没有意义
    if (fsm_.State() != EGameState::Explore) return false;
    cameraMode_ = (cameraMode_ == ECameraMode::Follow) ? ECameraMode::Debug : ECameraMode::Follow;
    // 切回锁定跟随时立刻恢复"对准人物"，不让上一帧的自由朝向残留
    SyncCameraFromRig();
    return true;
}

void GameSession::ClampAimCamera() {
    camera_.position.y = std::max(camera_.position.y, cfg_.minEyeHeight);
    Vec3 offset = camera_.position - aimAnchor_;
    const float len = offset.Length();
    if (len > cfg_.adjustRadius) {
        camera_.position = aimAnchor_ + offset * (cfg_.adjustRadius / len);
    }
}

void GameSession::Update(float dt, const InputState& input) {
    dt = Clamp(dt, 0.0f, 0.1f);
    switch (fsm_.State()) {
        case EGameState::Explore:
            time_ += dt;
            UpdateExplore(dt, input);
            break;
        case EGameState::Aim:
            time_ += dt;
            UpdateAim(dt, input);
            break;
        case EGameState::Result:
            time_ += dt;  // 出分后角色恢复呼吸/摆动，方便观察
            break;
        case EGameState::Shot:   // 快门冻结：时间和相机全部停住
        case EGameState::Pause:  // 暂停：逻辑完全冻结
        default:
            break;
    }
}

void GameSession::UpdateExplore(float dt, const InputState& input) {
    // 默认锁定跟随：只吃移动输入，视角完全由人物决定；
    // 调试视角才把手动视角输入（鼠标环绕 / 滚轮变焦 / Q E 升降 / 肩偏移）透给弹簧臂。
    const bool debugView = (cameraMode_ == ECameraMode::Debug);
    InputState move = input;
    if (!debugView) {
        move.lookYaw = 0.0f;
        move.lookPitch = 0.0f;
        move.armZoom = 0.0f;
        move.shoulderDelta = 0.0f;
        move.moveUp = 0.0f;
    }

    // 移动方向相对相机（弹簧臂的 yaw），不是相对角色朝向
    const float moveYaw = rig_.yaw;
    const Vec3 forward(std::sin(moveYaw), 0.0f, std::cos(moveYaw));
    const Vec3 right(std::cos(moveYaw), 0.0f, -std::sin(moveYaw));
    Vec3 wish = forward * input.moveForward + right * input.moveRight;
    const float len = wish.Length();
    if (len > 1.0f) wish = wish / len;   // 斜向不叠加成 1.41 倍

    // 三档速度：Shift 冲刺 / Ctrl 慢走 / 默认步行
    const float speed = input.sprint ? cfg_.sprintSpeed
                        : input.walk ? cfg_.slowWalkSpeed
                                     : cfg_.walkSpeed;
    const Vec3 targetVelocity = wish * speed;
    const bool wantsMove = wish.LengthSq() > 1e-6f;
    // 有输入用加速度，松手用减速度（都不会瞬间到 0，手感更接近成品）
    const float rate = wantsMove ? cfg_.accel : cfg_.decel;
    actor_.velocity = MoveTowards(actor_.velocity, targetVelocity, rate * dt);

    if (actor_.velocity.LengthSq() > 1e-6f) {
        controller_.Move(actor_, actor_.velocity * dt, cfg_);
        // 朝向跟随实际移动方向平滑转身
        const float targetYaw = YawFromDirection(actor_.velocity);
        const float delta = WrapAngle(targetYaw - actor_.yaw);
        actor_.yaw = WrapAngle(actor_.yaw + delta * ExpSmoothFactor(cfg_.turnSmooth, dt));
    }

    rig_.Update(actor_, move, dt, cfg_);
    SyncCameraFromRig();
}

void GameSession::UpdateAim(float dt, const InputState& input) {
    camera_.yaw = WrapAngle(camera_.yaw + input.lookYaw);
    camera_.pitch = Clamp(camera_.pitch + input.lookPitch, Deg2Rad(cfg_.aimPitchMin),
                          Deg2Rad(cfg_.aimPitchMax));

    if (std::fabs(input.zoomDelta) > 1e-4f) {
        AdjustFov(input.zoomDelta);
    }

    const Vec3 forward(std::sin(camera_.yaw), 0.0f, std::cos(camera_.yaw));
    const Vec3 right(std::cos(camera_.yaw), 0.0f, -std::sin(camera_.yaw));
    Vec3 dir = right * input.moveRight + forward * input.moveForward +
               Vec3(0.0f, 1.0f, 0.0f) * input.moveUp;
    const float len = dir.Length();
    if (len > 1.0f) dir = dir / len;

    camera_.position += dir * (cfg_.adjustSpeed * dt);
    ClampAimCamera();
}

bool GameSession::EnterAim() {
    if (fsm_.State() != EGameState::Explore) return false;
    if (!InShootingZone()) return false;
    if (!fsm_.EnterAim()) return false;

    // 进入点 = 当前弹簧臂机位，之后 6 米活动范围都以此为中心
    aimAnchor_ = camera_.position;
    camera_.fovY = photoFov_;
    // 角色转身面向镜头"摆拍"，玩家需要自己绕到 3/4 侧前方
    const Vec3 toCamera = camera_.position - actor_.position;
    actor_.yaw = YawFromDirection(Vec3(toCamera.x, 0.0f, toCamera.z));
    AimAtSubject();
    return true;
}

bool GameSession::Shutter() {
    if (!fsm_.Shutter()) return false;

    shot_.camera = camera_;
    shot_.actor = actor_;
    shot_.time = time_;
    result_ = EvaluatePhoto(BuildJudgeInput(), cfg_);
    hasResult_ = true;
    freezeFrames_ = 0;
    return true;
}

void GameSession::NotifyFrameRendered() {
    if (fsm_.State() != EGameState::Shot) return;
    ++freezeFrames_;
    if (freezeFrames_ >= std::max(1, cfg_.shotFreezeFrames)) {
        fsm_.FinishShot();
    }
}

bool GameSession::Retake() {
    if (fsm_.State() != EGameState::Result) return false;
    if (!fsm_.Retake()) return false;

    // 机位与朝向原样保留：直接恢复快门瞬间的相机/角色姿态
    camera_ = shot_.camera;
    actor_ = shot_.actor;
    photoFov_ = shot_.camera.fovY;
    time_ = shot_.time;
    hasResult_ = false;
    freezeFrames_ = 0;
    return true;
}

bool GameSession::ReturnToExplore() {
    if (fsm_.State() != EGameState::Aim && fsm_.State() != EGameState::Result) return false;
    if (!fsm_.ReturnToExplore()) return false;

    hasResult_ = false;
    camera_.fovY = cfg_.exploreFov;
    rig_.SnapTo(actor_.position, actor_.yaw, cfg_);
    SyncCameraFromRig();
    return true;
}

bool GameSession::TogglePause() {
    return fsm_.TogglePause();
}

bool GameSession::AdjustFov(float deltaDegrees) {
    if (fsm_.State() != EGameState::Aim) return false;
    const float before = camera_.fovY;
    camera_.fovY = Clamp(camera_.fovY + deltaDegrees, cfg_.photoFovMin, cfg_.photoFovMax);
    photoFov_ = camera_.fovY;
    return std::fabs(camera_.fovY - before) > 1e-5f;
}

void GameSession::SetArmLength(float length) {
    rig_.SetArmLength(length, cfg_);
    SyncCameraFromRig();
}

void GameSession::SetShoulderOffset(float offset) {
    rig_.SetShoulderOffset(offset, cfg_);
    SyncCameraFromRig();
}

void GameSession::SetAspectRatio(float aspect) {
    aspect_ = Clamp(aspect, 0.5f, 3.0f);
}

void GameSession::SetPlayerPosition(const Vec3& position, float yaw) {
    actor_.position = position;
    actor_.position.y = 0.0f;
    actor_.yaw = yaw;
    rig_.SnapTo(actor_.position, actor_.yaw, cfg_);
    SyncCameraFromRig();
}

JudgeInput GameSession::BuildJudgeInput() const {
    JudgeInput input;
    input.camera = camera_;
    input.aspectRatio = aspect_;
    input.nearZ = cfg_.judgeNearPlane;
    input.farZ = cfg_.judgeFarPlane;
    input.subjectCenter = SubjectCenter();
    input.subjectExtents = cfg_.subjectHalfExtents;
    input.subjectYaw = actor_.yaw;
    input.timeSeconds = time_;
    input.occluders = occluders_;
    return input;
}

SessionSnapshot GameSession::BuildSnapshot() const {
    SessionSnapshot snap;
    snap.state = fsm_.State();
    snap.cameraMode = cameraMode_;
    snap.camera = camera_;
    snap.actorPosition = actor_.position;
    snap.actorYaw = actor_.yaw;
    snap.inZone = InShootingZone();
    snap.frozen = (snap.state == EGameState::Shot || snap.state == EGameState::Pause);
    snap.canEnterPhoto = (snap.state == EGameState::Explore && snap.inZone);
    snap.fov = camera_.fovY;
    snap.aspect = aspect_;
    snap.time = time_;
    snap.aimAnchorDistance = (camera_.position - aimAnchor_).Length();
    snap.distanceToSubject = (camera_.position - SubjectCenter()).Length();
    snap.armLength = rig_.armLength;
    snap.armBlocked = rig_.armBlocked;
    snap.pitchDeg = Rad2Deg(camera_.pitch);
    snap.flash = (snap.state == EGameState::Shot);
    // v0.3.0：走路起伏由快照里的速度比例驱动（冲刺 = 1），渲染层不做玩法判断
    snap.actorSpeed01 =
        cfg_.sprintSpeed > 1e-4f ? Clamp01(actor_.velocity.Length() / cfg_.sprintSpeed) : 0.0f;
    {
        const Vec3 toCamera(camera_.position.x - actor_.position.x, 0.0f,
                            camera_.position.z - actor_.position.z);
        const Vec3 facing(std::sin(actor_.yaw), 0.0f, std::cos(actor_.yaw));
        const float length = toCamera.Length();
        if (length > 1e-4f) {
            const float cosine = Clamp(Dot(facing, toCamera) / length, -1.0f, 1.0f);
            snap.azimuthDeg = Rad2Deg(std::acos(cosine));
        }
    }
    snap.bars = ComputeLiveBars(BuildJudgeInput(), cfg_);
    snap.hasResult = hasResult_ && snap.state == EGameState::Result;
    snap.result = result_;

    switch (snap.state) {
        case EGameState::Explore:
            if (cameraMode_ == ECameraMode::Debug) {
                snap.hint = snap.inZone
                                ? "调试视角：右键环绕 · 滚轮缩放臂长 · Q/E 升降 · [ ] 肩偏移 · 已就位，按 F 拍照 · V 回到锁定跟随"
                                : "调试视角：右键环绕 · 滚轮缩放臂长 · Q/E 升降 · [ ] 肩偏移 · V 回到锁定跟随";
            } else {
                snap.hint = snap.inZone
                                ? "相机锁定跟随提灯者：按 F 进入拍照模式（V 切调试视角）"
                                : "相机锁定跟随提灯者，走到地面光圈中央按 F（V 切调试视角 · Shift 冲刺 / Ctrl 慢走）";
            }
            break;
        case EGameState::Aim:
            snap.hint = "鼠标取景 · WASD 微调（0.8 m/s，6 米内）· 滚轮变焦 20°-100° · 空格快门 · Esc 返回";
            break;
        case EGameState::Shot:
            snap.hint = "快门已按下：冻结这一帧";
            break;
        case EGameState::Result:
            snap.hint = result_.success ? "按 R 重拍，或按 Esc 返回探索" : result_.summary;
            break;
        case EGameState::Pause:
            snap.hint = "已暂停：按 P 继续";
            break;
    }
    return snap;
}

} // namespace lantern
