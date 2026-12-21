// =============================================================================
// test_aim_bounds.cpp —— 拍照模式微调速度与 6 米活动范围
// =============================================================================
#include "GameSession.h"
#include "TestFramework.h"

using namespace lantern;

namespace {

const SceneDefinition& Greybox() { return *FindScene("greybox_01"); }

GameSession MakeAimSession() {
    GameSession session(Greybox());
    session.SetPlayerPosition(Vec3(0.0f, 0.0f, 0.0f), 0.0f);
    session.EnterAim();
    return session;
}

void Run(GameSession& session, const InputState& input, float seconds, float dt = 0.01f) {
    const int steps = static_cast<int>(seconds / dt + 0.5f);
    for (int i = 0; i < steps; ++i) session.Update(dt, input);
}

} // namespace

TEST_CASE(拍照微调_WASD速度0点8米每秒) {
    GameSession session = MakeAimSession();
    const Vec3 start = session.Camera().position;

    InputState forward;
    forward.moveForward = 1.0f;
    Run(session, forward, 1.0f);
    const float forwardMoved = (session.Camera().position - start).Length();
    CHECK_NEAR(forwardMoved, 0.8f, 0.01f);
    std::printf("    前进 1 秒位移 = %.3f 米（期望 0.8）\n", forwardMoved);

    GameSession side = MakeAimSession();
    const Vec3 sideStart = side.Camera().position;
    InputState right;
    right.moveRight = 1.0f;
    Run(side, right, 1.0f);
    CHECK_NEAR((side.Camera().position - sideStart).Length(), 0.8f, 0.01f);

    // 斜向不能叠加成 1.6 m/s
    GameSession diagonal = MakeAimSession();
    const Vec3 diagStart = diagonal.Camera().position;
    InputState diag;
    diag.moveForward = 1.0f;
    diag.moveRight = 1.0f;
    Run(diagonal, diag, 1.0f);
    const float diagMoved = (diagonal.Camera().position - diagStart).Length();
    CHECK_NEAR(diagMoved, 0.8f, 0.02f);
    std::printf("    斜向 1 秒位移 = %.3f 米（已归一化）\n", diagMoved);
}

TEST_CASE(拍照微调_六米活动范围钳制) {
    GameSession session = MakeAimSession();
    const Vec3 anchor = session.AimAnchor();

    InputState forward;
    forward.moveForward = 1.0f;
    Run(session, forward, 30.0f, 0.02f);
    const float distForward = (session.Camera().position - anchor).Length();
    CHECK_NEAR(distForward, 6.0f, 1e-3);
    std::printf("    一直前进后的距锚点距离 = %.4f 米\n", distForward);

    GameSession diagonal = MakeAimSession();
    const Vec3 diagAnchor = diagonal.AimAnchor();
    InputState diag;
    diag.moveForward = 1.0f;
    diag.moveRight = 1.0f;
    Run(diagonal, diag, 30.0f, 0.02f);
    const float distDiag = (diagonal.Camera().position - diagAnchor).Length();
    CHECK_NEAR(distDiag, 6.0f, 1e-3);
    std::printf("    斜向顶到边界后的距离 = %.4f 米\n", distDiag);

    GameSession up = MakeAimSession();
    const Vec3 upAnchor = up.AimAnchor();
    InputState rise;
    rise.moveUp = 1.0f;
    Run(up, rise, 15.0f, 0.02f);
    const float distUp = (up.Camera().position - upAnchor).Length();
    CHECK_NEAR(distUp, 6.0f, 1e-3);
    CHECK(up.Camera().position.y >= up.Config().minEyeHeight - 1e-5f);
    std::printf("    上升到边界后的距离 = %.4f 米，高度 = %.2f 米\n", distUp,
                up.Camera().position.y);

    // 反向移动同样不会越过球壳
    InputState back;
    back.moveForward = -1.0f;
    Run(session, back, 30.0f, 0.02f);
    CHECK_NEAR((session.Camera().position - anchor).Length(), 6.0f, 1e-3);
}

TEST_CASE(拍照微调_重拍后仍以原进入点为球心) {
    GameSession session = MakeAimSession();
    const Vec3 anchor = session.AimAnchor();

    InputState forward;
    forward.moveForward = 1.0f;
    Run(session, forward, 1.0f);
    const Vec3 beforeShot = session.Camera().position;

    CHECK(session.Shutter());
    session.NotifyFrameRendered();
    CHECK(session.State() == EGameState::Result);
    CHECK(session.Retake());
    CHECK_NEAR((session.Camera().position - beforeShot).Length(), 0.0, 1e-6);
    CHECK_NEAR((session.AimAnchor() - anchor).Length(), 0.0, 1e-6);

    Run(session, forward, 30.0f, 0.02f);
    const float dist = (session.Camera().position - anchor).Length();
    CHECK_NEAR(dist, 6.0f, 1e-3);
    std::printf("    重拍后继续前进，距原锚点 = %.4f 米（未漂移）\n", dist);
}

TEST_CASE(拍照微调_离开拍照后重新进入会重置锚点) {
    GameSession session = MakeAimSession();
    const Vec3 firstAnchor = session.AimAnchor();
    InputState forward;
    forward.moveForward = 1.0f;
    Run(session, forward, 2.0f);  // 1.6 米

    CHECK(session.ReturnToExplore());
    // 在光圈内换一个站位再进入，锚点应以新进入点为准
    session.SetPlayerPosition(Vec3(1.0f, 0.0f, 0.0f), 0.0f);
    CHECK(session.EnterAim());
    const Vec3 secondAnchor = session.AimAnchor();
    CHECK((secondAnchor - firstAnchor).Length() > 0.8f);
    std::printf("    新锚点与旧锚点距离 = %.2f 米\n", (secondAnchor - firstAnchor).Length());
}
