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
    rig_.SnapTo(actor_.position, actor_.yaw, cfg_);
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
}

Vec3 GameSession::PivotPoint() const {
    return rig_.PivotPoint(actor_.position, cfg_);
}

bool GameSession::ToggleCenterDebug() {
    centerDebug_ = !centerDebug_;
    return centerDebug_;
}

Vec2 GameSession::PivotNdc() const {
    // 验收口径：枢轴 → View×Proj → 透视除法
    const Mat4 viewProj = camera_.ViewMatrix() *
                          camera_.ProjMatrix(aspect_, cfg_.cameraNearPlane, cfg_.cameraFarPlane);
    const Vec3 p = PivotPoint();
    const float x = p.x * viewProj.m[0] + p.y * viewProj.m[4] + p.z * viewProj.m[8] + viewProj.m[12];
    const float y = p.x * viewProj.m[1] + p.y * viewProj.m[5] + p.z * viewProj.m[9] + viewProj.m[13];
    const float w = p.x * viewProj.m[3] + p.y * viewProj.m[7] + p.z * viewProj.m[11] + viewProj.m[15];
    if (std::fabs(w) < 1e-6f) return Vec2(0.0f, 0.0f);
    return Vec2(x / w, y / w);
}

float GameSession::ShakeRollDeg() const {
    // v0.3.11：只有落地冲击才震屏（走路/跳跃上升/飞行一律 0）。
    // 旧实现按速度乘正弦，走路时每帧都在滚转，观感就是"镜头抖"。
    if (!cfg_.shakeEnabled || cfg_.shakeRollDeg <= 0.0f) return 0.0f;
    if (landImpact_ <= 1e-4f) return 0.0f;
    const float phase = time_ * cfg_.shakeFrequency * 6.2831853f;
    return cfg_.shakeRollDeg * landImpact_ * std::sin(phase);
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
    // ---- 垂直：飞行开关 / 跳跃 / 重力（v0.3.8）----
    const float groundY = controller_.GroundHeightAt(actor_.position, actor_.position.y, cfg_);
    if (!cfg_.flyEnabled) actor_.flying = false;
    if (input.toggleFly && cfg_.flyEnabled) {
        actor_.flying = !actor_.flying;
        actor_.verticalVelocity = 0.0f;  // 起降时清掉残余竖直速度，手感干净
    }
    if (actor_.flying) {
        // 飞行：不受重力，E 上升 / Q 下降，限制在 [地面, flyMaxHeight]
        actor_.position.y = Clamp(actor_.position.y + input.moveUp * cfg_.flyVerticalSpeed * dt,
                                  groundY, cfg_.flyMaxHeight);
        actor_.verticalVelocity = 0.0f;
        actor_.onGround = (actor_.position.y <= groundY + 1e-3f);
    } else {
        if (input.jump && actor_.onGround) {
            actor_.verticalVelocity = cfg_.jumpSpeed;
            actor_.onGround = false;
        }
        if (!actor_.onGround) {
            actor_.verticalVelocity += cfg_.gravity * dt;
            actor_.position.y += actor_.verticalVelocity * dt;
        }
    }
    const bool airborne = !actor_.onGround || actor_.flying;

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

    if (actor_.velocity.LengthSq() > 1e-6f || airborne) {
        const Vec3 step(actor_.velocity.x * dt, 0.0f, actor_.velocity.z * dt);
        // 空中/飞行只解 XZ 穿墙，不把角色吸回地面
        if (airborne) controller_.MoveFree(actor_, step, cfg_);
        else controller_.Move(actor_, step, cfg_, dt);
        // 朝向跟随实际移动方向平滑转身
        const float targetYaw = YawFromDirection(actor_.velocity);
        const float delta = WrapAngle(targetYaw - actor_.yaw);
        actor_.yaw = WrapAngle(actor_.yaw + delta * ExpSmoothFactor(cfg_.turnSmooth, dt));
    }

    // 落地结算：只在下落中真正触地时结算，绝不在台阶平滑途中把脚底吸回目标高度
    // （否则 CharacterController 的竖直限速会被这一帧抹掉，枢轴又变回逐帧跳变）。
    if (!actor_.flying) {
        const float landY = controller_.GroundHeightAt(actor_.position, actor_.position.y, cfg_);
        const float drop = actor_.position.y - landY;
        if (actor_.onGround) {
            // 走出台面边缘：落差在台阶高度以内交给竖直平滑（慢慢落），超过就当悬空下落
            if (drop > cfg_.stepHeight + 1e-3f) {
                actor_.onGround = false;
                actor_.verticalVelocity = 0.0f;
            }
        } else if (drop <= 1e-4f) {
            const float fallSpeed = -actor_.verticalVelocity;
            actor_.position.y = landY;
            actor_.verticalVelocity = 0.0f;
            if (fallSpeed > 1.0f) {
                // 冲击强度按落速归一化：从台阶上走下来（≈1 m/s）几乎不震，跳下来才明显
                landImpact_ = Clamp(fallSpeed / std::max(cfg_.shakeLandSpeed, 1e-3f), 0.0f, 1.0f);
            }
            actor_.onGround = true;
        }
    }
    // 冲击衰减与帧率无关，约 0.5 s 归零
    if (landImpact_ > 0.0f) {
        landImpact_ *= std::exp(-cfg_.shakeDecay * dt);
        if (landImpact_ < 1e-4f) landImpact_ = 0.0f;
    }

    // 海岛场景：把角色限制在可行走圆内，避免走到海面上"踩水"。
    // 纯数据开关（walkableRadius=0 时完全不生效），灰盒场景行为不变。
    if (scene_.walkableRadius > 0.0f) {
        const Vec2 xz = actor_.position.XZ();
        const float length = xz.Length();
        if (length > scene_.walkableRadius) {
            const float scale = scene_.walkableRadius / length;
            actor_.position.x *= scale;
            actor_.position.z *= scale;
        }
    }

    rig_.Update(actor_, input, dt, cfg_);
    SyncCameraFromRig();
    camera_.rollDeg = ShakeRollDeg();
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
    camera_.lookAtValid = false;  // 拍照相机是自由相机：按 yaw/pitch 朝向
    camera_.rollDeg = 0.0f;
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

void GameSession::SetAspectRatio(float aspect) {
    aspect_ = Clamp(aspect, 0.5f, 3.0f);
}

void GameSession::SetPlayerPosition(const Vec3& position, float yaw) {
    actor_.position = position;
    actor_.position.y = 0.0f;
    actor_.yaw = yaw;
    // 传送：清掉跳跃/飞行残留状态，避免下一次落地判定错乱
    actor_.verticalVelocity = 0.0f;
    actor_.onGround = true;
    actor_.flying = false;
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
    // v0.3.6：居中调试（F3）数据 + 渲染使用的近远裁面
    snap.occluderAlpha = rig_.OccluderAlpha();
    snap.flying = actor_.flying;
    snap.feetHeight = actor_.position.y;
    snap.showCenterDebug = centerDebug_;
    snap.pivotNdc = (snap.state == EGameState::Explore) ? PivotNdc() : Vec2(0.0f, 0.0f);
    snap.nearZ = cfg_.cameraNearPlane;
    snap.farZ = cfg_.cameraFarPlane;

    switch (snap.state) {
        case EGameState::Explore:
            if (snap.inZone) {
                snap.hint = actor_.flying
                                ? "飞行中：E 上升 / Q 下降 · G 落地 · 已就位，按 F 进入拍照"
                                : "轨道相机：右键环绕 · 滚轮 0.8-5 m · 已就位，按 F 进入拍照";
            } else {
                snap.hint = actor_.flying
                                ? "飞行中：E 上升 / Q 下降 · G 落地 · WASD 平飞"
                                : "轨道相机：右键环绕 · 滚轮 0.8-5 m · J 跳跃 / G 飞行 · 走到光圈中央按 F";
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
