// =============================================================================
// test_movement.cpp —— v0.2.0 移动手感：加减速、三档速度、台阶、坡度、碰撞
// =============================================================================
#include "CameraRig.h"
#include "CharacterController.h"
#include "GameSession.h"
#include "TestFramework.h"

using namespace lantern;

namespace {
const SceneDefinition& Greybox() { return *FindScene("greybox_01"); }

// 水平位移长度
float HorizontalDistance(const Vec3& a, const Vec3& b) { return (a - b).XZ().Length(); }
} // namespace

TEST_CASE(弹簧臂_默认位于角色身后) {
    ThirdPersonRig rig;
    GameConfig cfg;
    rig.SnapTo(Vec3(0.0f, 0.0f, 0.0f), 0.0f, cfg);
    // 右肩偏移让相机略微偏右，但臂长仍等于 3.6 米
    CHECK_NEAR(rig.armLength, cfg.springArmLength, 1e-3f);
    CHECK(rig.camera.position.x > 0.0f);
    CHECK(rig.camera.position.z < 0.0f);
    CHECK(rig.camera.position.y > cfg.springFocusHeight);
    std::printf("    弹簧臂机位 = (%.2f, %.2f, %.2f)，臂长 = %.2f 米\n", rig.camera.position.x,
                rig.camera.position.y, rig.camera.position.z, rig.armLength);
}

TEST_CASE(移动_加速度把速度推到步行上限) {
    GameSession session(Greybox());
    session.SetPlayerPosition(Vec3(0.0f, 0.0f, -9.0f), 0.0f);
    GameConfig cfg = session.Config();

    InputState input;
    input.moveForward = 1.0f;
    const Vec3 start = session.Character().position;

    session.Update(0.02f, input);
    const float firstStep = HorizontalDistance(start, session.Character().position);
    CHECK(firstStep > 0.0f);
    CHECK(firstStep < cfg.walkSpeed * 0.02f + 1e-4f);  // 第一帧不可能瞬间到全速

    for (int i = 0; i < 100; ++i) session.Update(0.01f, input);  // 合计约 1.02 秒
    const float speed = session.Character().velocity.Length();
    CHECK_NEAR(speed, cfg.walkSpeed, 0.05f);
    std::printf("    1.02 秒后速度 = %.2f m/s（目标 %.1f），起步第一帧位移 %.4f 米\n", speed,
                cfg.walkSpeed, firstStep);
}

TEST_CASE(移动_松手后按减速度滑停) {
    GameSession session(Greybox());
    session.SetPlayerPosition(Vec3(0.0f, 0.0f, -9.0f), 0.0f);
    GameConfig cfg = session.Config();

    InputState input;
    input.moveForward = 1.0f;
    for (int i = 0; i < 120; ++i) session.Update(0.01f, input);
    CHECK_NEAR(session.Character().velocity.Length(), cfg.walkSpeed, 0.05f);

    // 松手：减速度 16 m/s²，3.2 m/s 应该约 0.2 秒停住
    InputState idle;
    const Vec3 release = session.Character().position;
    int frames = 0;
    while (session.Character().velocity.Length() > 0.01f && frames < 200) {
        session.Update(0.01f, idle);
        ++frames;
    }
    const float slide = HorizontalDistance(release, session.Character().position);
    CHECK(frames <= 30);
    CHECK(slide > 0.2f && slide < 0.5f);
    std::printf("    滑停用了 %d 帧（%.2f 秒），滑行 %.2f 米\n", frames, frames * 0.01f, slide);
}

TEST_CASE(移动_Shift冲刺与Ctrl慢走) {
    GameSession session(Greybox());
    GameConfig cfg = session.Config();

    InputState sprint;
    sprint.moveForward = 1.0f;
    sprint.sprint = true;
    for (int i = 0; i < 200; ++i) session.Update(0.01f, sprint);
    CHECK_NEAR(session.Character().velocity.Length(), cfg.sprintSpeed, 0.05f);

    GameSession slowSession(Greybox());
    InputState slow;
    slow.moveForward = 1.0f;
    slow.walk = true;
    for (int i = 0; i < 200; ++i) slowSession.Update(0.01f, slow);
    CHECK_NEAR(slowSession.Character().velocity.Length(), cfg.slowWalkSpeed, 0.05f);
    std::printf("    冲刺 = %.2f m/s，慢走 = %.2f m/s（步行 %.1f）\n",
                session.Character().velocity.Length(),
                slowSession.Character().velocity.Length(), cfg.walkSpeed);
}

TEST_CASE(移动_斜向不叠加成根号二倍速度) {
    GameSession session(Greybox());
    GameConfig cfg = session.Config();
    InputState input;
    input.moveForward = 1.0f;
    input.moveRight = 1.0f;
    for (int i = 0; i < 200; ++i) session.Update(0.01f, input);
    CHECK_NEAR(session.Character().velocity.Length(), cfg.walkSpeed, 0.06f);
}

TEST_CASE(移动_相机跟着角色走且相对机位不变) {
    GameSession session(Greybox());
    session.SetPlayerPosition(Vec3(0.0f, 0.0f, -9.0f), 0.0f);
    const GameConfig cfg = session.Config();

    InputState input;
    input.moveForward = 1.0f;
    // 先走 1 秒（加速段结束、进入匀速）
    for (int i = 0; i < 100; ++i) session.Update(0.01f, input);
    const Vec3 offset1 = session.Camera().position - session.Character().position;
    for (int i = 0; i < 50; ++i) session.Update(0.01f, input);  // 再走 0.5 秒
    const Vec3 offset2 = session.Camera().position - session.Character().position;

    CHECK(session.Character().position.z > -9.0f + 3.0f);   // 确实在走
    CHECK((offset2 - offset1).Length() < 0.02f);            // 匀速段相对机位稳定（跟住了）
    CHECK(offset2.z < -3.5f);                               // 相机仍在角色身后
    CHECK_NEAR(session.Camera().fovY, cfg.exploreFov, 1e-4f);  // 探索 FOV 仍是 60°
    std::printf("    走 1.5 秒后角色 z = %.2f，相机相对偏移 (%.2f, %.2f, %.2f)\n",
                session.Character().position.z, offset2.x, offset2.y, offset2.z);
}

TEST_CASE(胶囊碰撞_无法穿过灰盒方块) {
    GameConfig cfg;
    CharacterController controller;
    controller.SetColliders(
        {Aabb::FromCenterExtents(Vec3(3.0f, 1.5f, 0.0f), Vec3(1.0f, 1.5f, 1.0f))});

    CharacterState actor;
    actor.position = Vec3(0.0f, 0.0f, 0.0f);
    for (int i = 0; i < 200; ++i) {
        controller.Move(actor, Vec3(cfg.walkSpeed * 0.016f, 0.0f, 0.0f), cfg);
    }
    const float stopX = actor.position.x;
    CHECK(stopX < 2.0f);
    CHECK_NEAR(stopX, 2.0f - cfg.actorRadius, 0.02f);
    CHECK_NEAR(actor.position.y, 0.0f, 1e-6);
    std::printf("    撞墙后停在 x = %.3f（方块面 x=2.0，胶囊半径 %.2f）\n", stopX, cfg.actorRadius);
}

TEST_CASE(台阶_0点25米可迈上去并站住) {
    GameConfig cfg;
    CharacterController controller;
    // 台面高 0.25 米（低于 0.3 米台阶上限）
    controller.SetColliders(
        {Aabb::FromCenterExtents(Vec3(2.0f, 0.125f, 0.0f), Vec3(1.0f, 0.125f, 1.0f))});

    CharacterState actor;
    actor.position = Vec3(0.0f, 0.0f, 0.0f);
    // 走 45 帧 ≈ 2.3 米，正好站在台面上
    for (int i = 0; i < 45; ++i) {
        controller.Move(actor, Vec3(cfg.walkSpeed * 0.016f, 0.0f, 0.0f), cfg);
    }
    CHECK(actor.position.x > 1.2f && actor.position.x < 3.0f);
    CHECK_NEAR(actor.position.y, 0.25f, 1e-3f);

    // 继续走出台面边缘，脚底回到地面
    for (int i = 0; i < 60; ++i) {
        controller.Move(actor, Vec3(cfg.walkSpeed * 0.016f, 0.0f, 0.0f), cfg);
    }
    CHECK(actor.position.x > 3.0f);
    CHECK_NEAR(actor.position.y, 0.0f, 1e-3f);
    std::printf("    迈上台阶：x = %.2f，脚底 y = %.3f\n", actor.position.x, actor.position.y);
}

TEST_CASE(台阶_0点8米仍然当墙推开) {
    GameConfig cfg;
    CharacterController controller;
    controller.SetColliders(
        {Aabb::FromCenterExtents(Vec3(3.0f, 0.4f, 0.0f), Vec3(1.0f, 0.4f, 1.0f))});  // 顶面 0.8

    CharacterState actor;
    actor.position = Vec3(0.0f, 0.0f, 0.0f);
    for (int i = 0; i < 200; ++i) {
        controller.Move(actor, Vec3(cfg.walkSpeed * 0.016f, 0.0f, 0.0f), cfg);
    }
    CHECK(actor.position.x < 2.0f);
    CHECK_NEAR(actor.position.y, 0.0f, 1e-6f);
    std::printf("    0.8 米高台面被当墙：停在 x = %.3f，y = %.2f\n", actor.position.x,
                actor.position.y);
}

TEST_CASE(坡度_45度以内可走_更陡拒绝) {
    GameConfig cfg;
    // 45°：rise = run
    CHECK(CharacterController::SlopeAllowed(0.30f, 0.30f, cfg));
    CHECK(CharacterController::SlopeAllowed(0.20f, 0.40f, cfg));
    // 更陡：atan2(0.5, 0.3) ≈ 59°
    CHECK(!CharacterController::SlopeAllowed(0.50f, 0.30f, cfg));
    // 垂直墙：zero run
    CHECK(!CharacterController::SlopeAllowed(0.30f, 0.0f, cfg));
    // 下坡永远允许
    CHECK(CharacterController::SlopeAllowed(-0.50f, 0.30f, cfg));
    std::printf("    45° 通过 / 59° 拒绝 / 垂直拒绝 / 下坡通过\n");
}

TEST_CASE(碰撞_擦边可以滑过方块) {
    GameConfig cfg;
    CharacterController controller;
    controller.SetColliders(
        {Aabb::FromCenterExtents(Vec3(3.0f, 1.5f, 0.0f), Vec3(1.0f, 1.5f, 1.0f))});

    CharacterState actor;
    actor.position = Vec3(0.0f, 0.0f, -1.6f);  // 从方块侧面擦过
    for (int i = 0; i < 300; ++i) {
        controller.Move(actor, Vec3(2.0f * 0.016f, 0.0f, 0.0f), cfg);
    }
    CHECK(actor.position.x > 4.0f);
    std::printf("    擦边后穿过到 x = %.2f（未被卡住）\n", actor.position.x);
}
