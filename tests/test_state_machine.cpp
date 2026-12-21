// =============================================================================
// test_state_machine.cpp —— 状态机转移、暂停、快门冻结、重拍保留机位
// =============================================================================
#include "GameSession.h"
#include "StateMachine.h"
#include "TestFramework.h"

using namespace lantern;

namespace {

const SceneDefinition& Greybox() { return *FindScene("greybox_01"); }

// 站立在光圈中心，便于直接进入拍照
GameSession MakeSessionInZone() {
    GameSession session(Greybox());
    session.SetPlayerPosition(Vec3(0.0f, 0.0f, 0.0f), 0.0f);
    return session;
}

} // namespace

TEST_CASE(状态机_初始为探索态) {
    PhotoStateMachine fsm;
    CHECK(fsm.State() == EGameState::Explore);
    CHECK(IsPhotoState(fsm.State()) == false);
    CHECK(fsm.ResumeState() == EGameState::Explore);
}

TEST_CASE(状态机_合法转移链) {
    PhotoStateMachine fsm;
    CHECK(fsm.EnterAim());
    CHECK(fsm.State() == EGameState::Aim);
    CHECK(fsm.Shutter());
    CHECK(fsm.State() == EGameState::Shot);
    CHECK(fsm.FinishShot());
    CHECK(fsm.State() == EGameState::Result);
    CHECK(fsm.Retake());
    CHECK(fsm.State() == EGameState::Aim);
    CHECK(fsm.ReturnToExplore());
    CHECK(fsm.State() == EGameState::Explore);
    CHECK(fsm.TransitionCount() == 5);
    std::printf("    转移历史长度 = %d，终态 = %s\n", fsm.TransitionCount(),
                StateLabel(fsm.State()));
}

TEST_CASE(状态机_非法转移被拒绝) {
    PhotoStateMachine fsm;
    CHECK(!fsm.Shutter());        // Explore 不能直接快门
    CHECK(!fsm.Retake());         // Explore 不能重拍
    CHECK(!fsm.FinishShot());     // Explore 不能出分
    CHECK(fsm.State() == EGameState::Explore);

    CHECK(fsm.EnterAim());
    CHECK(!fsm.EnterAim());       // Aim 不能再次进 Aim
    CHECK(!fsm.Retake());         // Aim 不能重拍
    CHECK(fsm.ReturnToExplore()); // Aim 可以返回
    CHECK(fsm.State() == EGameState::Explore);
}

TEST_CASE(状态机_暂停只能回到原状态) {
    PhotoStateMachine fsm;
    CHECK(fsm.EnterAim());
    CHECK(fsm.TogglePause());
    CHECK(fsm.State() == EGameState::Pause);
    CHECK(fsm.ResumeState() == EGameState::Aim);
    CHECK(!fsm.Shutter());        // 暂停时禁止快门
    CHECK(!fsm.EnterAim());
    CHECK(fsm.TogglePause());
    CHECK(fsm.State() == EGameState::Aim);

    // 快门帧是瞬时冻结，不允许在其上叠加暂停
    CHECK(fsm.Shutter());
    CHECK(!fsm.CanTransition(EGameState::Pause));
    CHECK(fsm.FinishShot());
    CHECK(fsm.TogglePause());
    CHECK(fsm.State() == EGameState::Pause);
    CHECK(fsm.ResumeState() == EGameState::Result);
}

TEST_CASE(会话_定点机位外不能进入拍照) {
    GameSession session(Greybox());
    session.SetPlayerPosition(Vec3(0.0f, 0.0f, -5.0f), 0.0f);
    CHECK(!session.InShootingZone());
    CHECK(!session.EnterAim());
    CHECK(session.State() == EGameState::Explore);
    std::printf("    机位外进入拍照 = 被拒绝\n");
}

TEST_CASE(会话_完整流程与重拍保留机位) {
    GameSession session = MakeSessionInZone();
    CHECK(session.InShootingZone());
    CHECK(session.EnterAim());
    CHECK(session.State() == EGameState::Aim);

    // 微调一下，确保重拍验证的是"非初始"姿态
    InputState look;
    look.lookYaw = Deg2Rad(6.0f);
    look.lookPitch = Deg2Rad(-2.0f);
    for (int i = 0; i < 20; ++i) session.Update(0.016f, look);

    const CameraState shotCamera = session.Camera();
    const Vec3 anchorBefore = session.AimAnchor();

    CHECK(session.Shutter());
    CHECK(session.State() == EGameState::Shot);
    CHECK(session.HasResult());
    CHECK(session.LastResult().success || !session.LastResult().summary.empty());

    // 冻结：时间/相机都不动
    const float frozenTime = session.Time();
    const CameraState frozenCamera = session.Camera();
    session.Update(0.5f, InputState{});
    CHECK_NEAR(session.Time(), frozenTime, 1e-6);
    CHECK_NEAR(session.Camera().position.x, frozenCamera.position.x, 1e-6);
    CHECK_NEAR(session.Camera().yaw, frozenCamera.yaw, 1e-6);

    session.NotifyFrameRendered();
    CHECK(session.State() == EGameState::Result);
    std::printf("    判定：通过=%d 失败步骤=%d 分数=%.1f 星级=%d\n",
                session.LastResult().success ? 1 : 0, session.LastResult().failedStep,
                session.LastResult().score, session.LastResult().stars);

    CHECK(session.Retake());
    CHECK(session.State() == EGameState::Aim);
    // 机位与朝向原样保留
    CHECK_NEAR(session.Camera().position.x, shotCamera.position.x, 1e-6);
    CHECK_NEAR(session.Camera().position.y, shotCamera.position.y, 1e-6);
    CHECK_NEAR(session.Camera().position.z, shotCamera.position.z, 1e-6);
    CHECK_NEAR(session.Camera().yaw, shotCamera.yaw, 1e-6);
    CHECK_NEAR(session.Camera().pitch, shotCamera.pitch, 1e-6);
    CHECK_NEAR(session.Camera().fovY, shotCamera.fovY, 1e-6);
    CHECK_NEAR((session.Camera().position - shotCamera.position).Length(), 0.0, 1e-6);
    // 6 米活动中心不因重拍而漂移
    CHECK_NEAR((session.AimAnchor() - anchorBefore).Length(), 0.0, 1e-6);

    CHECK(session.ReturnToExplore());
    CHECK(session.State() == EGameState::Explore);
    CHECK_NEAR(session.Camera().fovY, session.Config().exploreFov, 1e-4);
}

TEST_CASE(会话_快门冻结时间且暂停冻结逻辑) {
    GameSession session = MakeSessionInZone();
    CHECK(session.EnterAim());
    const float t0 = session.Time();
    session.Update(0.1f, InputState{});
    CHECK(session.Time() > t0);

    CHECK(session.TogglePause());
    CHECK(session.State() == EGameState::Pause);
    const float pausedTime = session.Time();
    session.Update(1.0f, InputState{});
    CHECK_NEAR(session.Time(), pausedTime, 1e-6);
    CHECK(session.TogglePause());
    CHECK(session.State() == EGameState::Aim);
}

TEST_CASE(会话_拍照视场角限制在25到100度) {
    GameSession session = MakeSessionInZone();
    CHECK(!session.AdjustFov(5.0f));  // 探索态不允许
    CHECK(session.EnterAim());
    const float initial = session.Camera().fovY;
    std::printf("    进入拍照 FOV = %.1f\n", initial);
    CHECK(initial >= 25.0f && initial <= 100.0f);

    CHECK(session.AdjustFov(1000.0f));
    CHECK_NEAR(session.Camera().fovY, 100.0f, 1e-4);
    CHECK(session.AdjustFov(-1000.0f));
    CHECK_NEAR(session.Camera().fovY, 25.0f, 1e-4);
    CHECK(session.AdjustFov(3.0f));
    CHECK_NEAR(session.Camera().fovY, 28.0f, 1e-4);

    // 越界后继续转滚轮不会突破限制
    CHECK(session.AdjustFov(-50.0f));
    CHECK_NEAR(session.Camera().fovY, 25.0f, 1e-4);
    CHECK(!session.AdjustFov(-50.0f));
    CHECK_NEAR(session.Camera().fovY, 25.0f, 1e-4);
    std::printf("    FOV 钳制结果 = [%.1f, %.1f]\n", 25.0f, 100.0f);
}
