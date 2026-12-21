// =============================================================================
// test_movement.cpp —— 探索移动、弹簧臂、胶囊碰撞
// =============================================================================
#include "CameraRig.h"
#include "CharacterController.h"
#include "GameSession.h"
#include "TestFramework.h"

using namespace lantern;

namespace {
const SceneDefinition& Greybox() { return *FindScene("greybox_01"); }
}

TEST_CASE(弹簧臂_默认位于角色身后) {
    ThirdPersonRig rig;
    GameConfig cfg;
    rig.SnapTo(Vec3(0.0f, 0.0f, 0.0f), 0.0f, cfg);
    const float expectedZ = -cfg.springArmLength * std::cos(Deg2Rad(8.0f));
    CHECK_NEAR(rig.camera.position.x, 0.0f, 1e-4);
    CHECK_NEAR(rig.camera.position.z, expectedZ, 1e-3);
    CHECK(rig.camera.position.y > cfg.springFocusHeight);
    std::printf("    弹簧臂机位 = (%.2f, %.2f, %.2f)，臂长 = %.1f 米\n",
                rig.camera.position.x, rig.camera.position.y, rig.camera.position.z,
                cfg.springArmLength);
}

TEST_CASE(探索移动_速度约3米每秒) {
    GameSession session(Greybox());
    session.SetPlayerPosition(Vec3(0.0f, 0.0f, -9.0f), 0.0f);
    InputState input;
    input.moveForward = 1.0f;
    const Vec3 start = session.Character().position;
    for (int i = 0; i < 100; ++i) session.Update(0.01f, input);
    const float moved = (session.Character().position - start).Length();
    CHECK_NEAR(moved, 3.0f, 0.05f);
    CHECK_NEAR(session.Character().position.y, 0.0f, 1e-6);
    std::printf("    1 秒前进距离 = %.3f 米\n", moved);
}

TEST_CASE(胶囊碰撞_无法穿过灰盒方块) {
    GameConfig cfg;
    CharacterController controller;
    controller.SetColliders({Aabb::FromCenterExtents(Vec3(3.0f, 1.5f, 0.0f), Vec3(1.0f, 1.5f, 1.0f))});

    CharacterState actor;
    actor.position = Vec3(0.0f, 0.0f, 0.0f);
    for (int i = 0; i < 200; ++i) {
        controller.Move(actor, Vec3(cfg.exploreSpeed * 0.016f, 0.0f, 0.0f), cfg);
    }
    const float stopX = actor.position.x;
    CHECK(stopX < 2.0f);
    CHECK_NEAR(stopX, 2.0f - cfg.actorRadius, 0.02f);
    CHECK_NEAR(actor.position.y, 0.0f, 1e-6);
    std::printf("    撞墙后停在 x = %.3f（方块面 x=2.0，胶囊半径 %.2f）\n", stopX, cfg.actorRadius);
}

TEST_CASE(胶囊碰撞_擦边滑过方块) {
    GameConfig cfg;
    CharacterController controller;
    controller.SetColliders({Aabb::FromCenterExtents(Vec3(3.0f, 1.5f, 0.0f), Vec3(1.0f, 1.5f, 1.0f))});

    CharacterState actor;
    actor.position = Vec3(0.0f, 0.0f, -1.6f);  // 从方块侧面擦过
    for (int i = 0; i < 300; ++i) {
        controller.Move(actor, Vec3(2.0f * 0.016f, 0.0f, 0.0f), cfg);
    }
    CHECK(actor.position.x > 4.0f);
    std::printf("    擦边后穿过到 x = %.2f（未被卡住）\n", actor.position.x);
}
