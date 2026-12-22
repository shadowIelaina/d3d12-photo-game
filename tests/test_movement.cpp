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

// 相机前向 与 "相机→人物包围盒中心" 的夹角（度）：0 = 正对着人物
float AimErrorDeg(const GameSession& session) {
    const Vec3 target = session.BuildJudgeInput().subjectCenter;
    const Vec3 dir = Normalize(target - session.Camera().position);
    const float cosine = Clamp(Dot(session.Camera().Forward(), dir), -1.0f, 1.0f);
    return Rad2Deg(std::acos(cosine));
}
} // namespace

TEST_CASE(轨道相机_默认位于角色身后且枢轴在中心) {
    ThirdPersonRig rig;
    GameConfig cfg;
    rig.SnapTo(Vec3(0.0f, 0.0f, 0.0f), 0.0f, cfg);
    // 轨道相机不用肩偏移：相机在枢轴正后方，臂长 = 3.5 米
    CHECK_NEAR(rig.armLength, cfg.springArmLength, 1e-3f);
    CHECK_NEAR(rig.camera.position.x, 0.0f, 1e-3f);
    CHECK(rig.camera.position.z < 0.0f);
    CHECK_NEAR(rig.camera.position.y,
               cfg.orbitPivotHeight + cfg.springArmLength * std::sin(0.14f), 0.05f);
    // 相机→枢轴的距离严格等于臂长，且视点就是枢轴
    const Vec3 pivot = rig.PivotPoint(Vec3(0.0f, 0.0f, 0.0f), cfg);
    CHECK_NEAR((pivot - rig.camera.position).Length(), cfg.springArmLength, 1e-3f);
    CHECK(rig.camera.lookAtValid);
    CHECK_NEAR((rig.camera.lookAt - pivot).Length(), 0.0f, 1e-4f);
    std::printf("    轨道机位 = (%.2f, %.2f, %.2f)，臂长 = %.2f 米，枢轴高 %.2f 米\n",
                rig.camera.position.x, rig.camera.position.y, rig.camera.position.z,
                rig.armLength, cfg.orbitPivotHeight);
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
    CHECK((offset2 - offset1).Length() < 1e-3f);            // 无拖尾：相对机位严格恒定
    CHECK(offset2.z < -3.2f);                               // 相机仍在角色身后（臂长 3.5）
    CHECK(std::fabs(session.PivotNdc().x) < 1e-4f);         // 走路过程中枢轴仍在画面中心
    CHECK(std::fabs(session.PivotNdc().y) < 1e-4f);
    CHECK_NEAR(session.Camera().fovY, cfg.exploreFov, 1e-4f);  // 探索 FOV 仍是 60°
    std::printf("    走 1.5 秒后角色 z = %.2f，相机相对偏移 (%.2f, %.2f, %.2f)\n",
                session.Character().position.z, offset2.x, offset2.y, offset2.z);
}

TEST_CASE(轨道相机_枢轴恒在画面中心) {
    GameSession session(Greybox());
    const GameConfig cfg = session.Config();
    session.SetAspectRatio(16.0f / 9.0f);

    // 进场景第一帧：枢轴 NDC 就是 (0,0)
    CHECK(std::fabs(session.PivotNdc().x) < 1e-5f);
    CHECK(std::fabs(session.PivotNdc().y) < 1e-5f);

    // 边走边环绕、滚轮缩放、灌 Q/E 与肩偏移：枢轴必须一直在正中心
    InputState input;
    input.moveForward = 1.0f;
    float worst = 0.0f;
    for (int i = 0; i < 90; ++i) {
        input.lookYaw = (i % 3 == 0) ? 0.03f : 0.0f;
        input.lookPitch = (i % 5 == 0) ? 0.02f : 0.0f;
        input.armZoom = (i % 7 == 0) ? ((i % 14 == 0) ? 1.0f : -1.0f) : 0.0f;
        session.Update(0.016f, input);
        const Vec2 ndc = session.PivotNdc();
        worst = std::max(worst, std::max(std::fabs(ndc.x), std::fabs(ndc.y)));
    }
    CHECK(worst < 1e-5f);
    CHECK(session.Character().position.z > -9.0f + 3.0f);        // 移动输入仍然有效
    CHECK_NEAR(session.Camera().fovY, cfg.exploreFov, 1e-4f);    // 探索 FOV 60°
    CHECK(session.BuildSnapshot().armLength >= cfg.armMinLength - 1e-3f);
    CHECK(session.BuildSnapshot().armLength <= cfg.armMaxLength + 1e-3f);
    std::printf("    轨道相机：90 帧运动中最大 |NDC| = %.7f（像素 %.4f），臂长 %.2f m\n", worst,
                worst * 0.5f * 1920.0f, session.BuildSnapshot().armLength);
}

TEST_CASE(轨道相机_参数符合相机规格) {
    GameSession session(Greybox());
    const GameConfig cfg = session.Config();
    CHECK_NEAR(cfg.orbitPivotHeight, 1.1f, 1e-4f);
    CHECK_NEAR(cfg.springArmLength, 3.5f, 1e-4f);
    CHECK_NEAR(cfg.armMinLength, 0.8f, 1e-4f);
    CHECK_NEAR(cfg.armMaxLength, 5.0f, 1e-4f);
    CHECK_NEAR(cfg.exploreFov, 60.0f, 1e-4f);
    CHECK_NEAR(cfg.photoFovDefault, 45.0f, 1e-4f);
    CHECK_NEAR(cfg.springPitchMin, -80.0f, 1e-4f);
    CHECK_NEAR(cfg.springPitchMax, 70.0f, 1e-4f);
    CHECK_NEAR(cfg.cameraNearPlane, 0.1f, 1e-6f);
    CHECK_NEAR(cfg.cameraFarPlane, 500.0f, 1e-3f);
    CHECK_NEAR(cfg.armShrinkK, 30.0f, 1e-4f);
    CHECK_NEAR(cfg.armGrowK, 4.0f, 1e-4f);
    CHECK_NEAR(cfg.armShrinkMaxSpeed, 10.0f, 1e-4f);
    CHECK_NEAR(cfg.armCollisionPadding, 0.2f, 1e-4f);

    // 帧率无关：144/60/30 fps 同一时刻的机位差
    auto cameraAt = [&cfg](float dt, float seconds) {
        CharacterState actor;
        ThirdPersonRig rig;
        rig.SnapTo(actor.position, 0.0f, cfg);
        const int frames = static_cast<int>(std::lround(seconds / dt));
        for (int i = 0; i < frames; ++i) {
            actor.position.z = cfg.walkSpeed * static_cast<float>(i + 1) * dt;
            rig.Update(actor, InputState{}, dt, cfg);
        }
        return rig.camera.position;
    };
    const Vec3 a = cameraAt(1.0f / 144.0f, 1.0f);
    const Vec3 b = cameraAt(1.0f / 60.0f, 1.0f);
    const Vec3 c = cameraAt(1.0f / 30.0f, 1.0f);
    CHECK((a - b).Length() < 1e-4f);
    CHECK((a - c).Length() < 1e-4f);
    std::printf("    规格参数全部命中；144/60/30 fps 机位差 %.3f / %.3f mm\n",
                (a - b).Length() * 1000.0f, (a - c).Length() * 1000.0f);
}

TEST_CASE(相机模式_拍照态用定点机位且返回后仍居中) {
    GameSession session(Greybox());
    session.SetPlayerPosition(Vec3(0.0f, 0.0f, 0.0f), 0.0f);  // 定点机位中心
    CHECK(session.EnterAim());
    CHECK(!session.Camera().lookAtValid);  // 拍照相机是自由相机（定点机位）
    CHECK_NEAR(session.Camera().fovY, session.Config().photoFovDefault, 1e-4f);  // 瞄准 45°

    CHECK(session.ReturnToExplore());
    CHECK(session.Camera().lookAtValid);
    CHECK(std::fabs(session.PivotNdc().x) < 1e-5f);
    CHECK(std::fabs(session.PivotNdc().y) < 1e-5f);
    std::printf("    拍照 FOV %.0f°、自由相机；返回探索后 NDC=(%.6f, %.6f)\n", session.Camera().fovY,
                session.PivotNdc().x, session.PivotNdc().y);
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

// =============================================================================
// v0.3.8 跳跃 / 飞行 / 相机垂直跟随
// =============================================================================
TEST_CASE(跳跃_有初速度与重力并落回地面) {
    GameSession session(Greybox());
    const GameConfig cfg = session.Config();
    session.SetPlayerPosition(Vec3(0.0f, 0.0f, -9.0f), 0.0f);

    InputState jump;
    jump.jump = true;
    session.Update(1.0f / 60.0f, jump);   // 第一帧起跳
    CHECK(session.Character().position.y > 0.0f);
    CHECK(session.Character().verticalVelocity > 0.0f);

    // 空中松开跳跃键：只受重力，先升后落
    float apex = 0.0f;
    int frames = 1;
    while (!session.Character().onGround && frames < 600) {
        session.Update(1.0f / 60.0f, InputState{});
        apex = std::max(apex, session.Character().position.y);
        ++frames;
    }
    CHECK(session.Character().onGround);
    CHECK_NEAR(session.Character().position.y, 0.0f, 1e-3f);
    // 理论最高点 = v²/(2g) = 4.2²/(2*14) ≈ 0.63 m
    const float expectedApex = cfg.jumpSpeed * cfg.jumpSpeed / (-2.0f * cfg.gravity);
    CHECK_NEAR(apex, expectedApex, 0.06f);
    // 滞空时间 = 2v/g ≈ 0.6 s
    CHECK_NEAR(static_cast<float>(frames) / 60.0f, 2.0f * cfg.jumpSpeed / -cfg.gravity, 0.08f);
    std::printf("    跳跃：最高 %.2f m（理论 %.2f），滞空 %.2f s，落地 y=%.2f\n", apex,
                expectedApex, static_cast<float>(frames) / 60.0f,
                session.Character().position.y);
}

TEST_CASE(跳跃_空中不能二次起跳_落地后可再跳) {
    GameSession session(Greybox());
    session.SetPlayerPosition(Vec3(0.0f, 0.0f, -9.0f), 0.0f);

    InputState jump;
    jump.jump = true;
    session.Update(1.0f / 60.0f, jump);
    const float v1 = session.Character().verticalVelocity;
    for (int i = 0; i < 6; ++i) session.Update(1.0f / 60.0f, InputState{});
    const float vBeforeSecond = session.Character().verticalVelocity;
    session.Update(1.0f / 60.0f, jump);   // 空中再按：被拒绝
    CHECK(session.Character().verticalVelocity < vBeforeSecond);  // 继续受重力
    CHECK(session.Character().verticalVelocity < v1);

    for (int i = 0; i < 120 && !session.Character().onGround; ++i) {
        session.Update(1.0f / 60.0f, InputState{});
    }
    CHECK(session.Character().onGround);
    session.Update(1.0f / 60.0f, jump);   // 落地后再跳：可以
    CHECK(session.Character().verticalVelocity > 0.0f);
    std::printf("    空中二段跳被拒绝，落地后可再起跳\n");
}

TEST_CASE(飞行_开关生效_不受重力_可升降) {
    GameSession session(Greybox());
    const GameConfig cfg = session.Config();
    session.SetPlayerPosition(Vec3(0.0f, 0.0f, -9.0f), 0.0f);

    InputState fly;
    fly.toggleFly = true;
    session.Update(1.0f / 60.0f, fly);
    CHECK(session.Character().flying);
    CHECK(session.BuildSnapshot().flying);

    // 松手 1 秒：飞行不受重力，高度保持不变
    const float h0 = session.Character().position.y;
    for (int i = 0; i < 60; ++i) session.Update(1.0f / 60.0f, InputState{});
    CHECK_NEAR(session.Character().position.y, h0, 1e-4f);

    // E 上升 1 秒
    InputState up;
    up.moveUp = 1.0f;
    for (int i = 0; i < 60; ++i) session.Update(1.0f / 60.0f, up);
    CHECK_NEAR(session.Character().position.y, h0 + cfg.flyVerticalSpeed * 1.0f, 0.05f);
    // Q 下降
    InputState down;
    down.moveUp = -1.0f;
    for (int i = 0; i < 30; ++i) session.Update(1.0f / 60.0f, down);
    CHECK(session.Character().position.y < h0 + cfg.flyVerticalSpeed * 0.5f + 0.15f);

    // 高度上限
    for (int i = 0; i < 600; ++i) session.Update(1.0f / 60.0f, up);
    CHECK(session.Character().position.y <= cfg.flyMaxHeight + 1e-3f);

    // 关掉飞行：落回地面
    InputState land;
    land.toggleFly = true;
    session.Update(1.0f / 60.0f, land);
    CHECK(!session.Character().flying);
    for (int i = 0; i < 600 && !session.Character().onGround; ++i) {
        session.Update(1.0f / 60.0f, InputState{});
    }
    CHECK(session.Character().onGround);
    CHECK_NEAR(session.Character().position.y, 0.0f, 1e-2f);
    std::printf("    飞行：1 秒上升 %.2f m（配置 %.2f），封顶 %.1f m，关闭后落地 y=%.2f\n",
                cfg.flyVerticalSpeed, cfg.flyVerticalSpeed, cfg.flyMaxHeight,
                session.Character().position.y);
}

TEST_CASE(飞行开关关闭时按键无效) {
    GameConfig cfg;
    cfg.flyEnabled = false;
    GameSession session(Greybox(), cfg);
    InputState fly;
    fly.toggleFly = true;
    session.Update(1.0f / 60.0f, fly);
    CHECK(!session.Character().flying);
    std::printf("    flyEnabled=false：飞行开关被忽略\n");
}

TEST_CASE(相机_跟随枢轴升高且臂长与居中不变) {
    GameSession session(Greybox());
    const GameConfig cfg = session.Config();
    session.SetAspectRatio(16.0f / 9.0f);
    session.SetPlayerPosition(Vec3(0.0f, 0.0f, -9.0f), 0.0f);

    const float baseFeet = session.Character().position.y;
    const float baseCamY = session.Camera().position.y;
    const float baseArm = session.BuildSnapshot().armLength;

    // 起跳后逐帧检查：相机高度 = 枢轴高度 + 臂长 * sin(8°)，臂长不变，枢轴仍居中
    InputState jump;
    jump.jump = true;
    session.Update(1.0f / 60.0f, jump);
    float maxNdc = 0.0f;
    float maxLift = 0.0f;
    for (int i = 0; i < 40; ++i) {
        session.Update(1.0f / 60.0f, InputState{});
        const float feet = session.Character().position.y;
        const float pivotY = feet + cfg.orbitPivotHeight;
        const float expectCamY =
            pivotY + session.BuildSnapshot().armLength * std::sin(-session.Camera().pitch);
        CHECK_NEAR(session.Camera().position.y, expectCamY, 1e-3f);
        CHECK_NEAR(session.BuildSnapshot().armLength, baseArm, 1e-3f);
        const Vec2 ndc = session.PivotNdc();
        maxNdc = std::max(maxNdc, std::max(std::fabs(ndc.x), std::fabs(ndc.y)));
        maxLift = std::max(maxLift, session.Camera().position.y - baseCamY);
    }
    CHECK(maxNdc < 1e-5f);
    CHECK(maxLift > 0.4f);   // 相机确实跟着升高
    std::printf("    跳跃时相机最高抬起 %.2f m（脚底 %.2f → 枢轴同步），臂长恒 %.2f m，"
                "NDC 最大 %.7f\n",
                maxLift, baseFeet, baseArm, maxNdc);
}

TEST_CASE(相机_飞行时枢轴仍居中且跟到高处) {
    GameSession session(Greybox());
    const GameConfig cfg = session.Config();
    session.SetAspectRatio(16.0f / 9.0f);
    session.SetPlayerPosition(Vec3(0.0f, 0.0f, -9.0f), 0.0f);

    InputState fly;
    fly.toggleFly = true;
    session.Update(1.0f / 60.0f, fly);
    InputState up;
    up.moveUp = 1.0f;
    for (int i = 0; i < 120; ++i) session.Update(1.0f / 60.0f, up);

    const float feet = session.Character().position.y;
    CHECK(feet > 4.0f);
    CHECK_NEAR(session.Camera().position.y,
               feet + cfg.orbitPivotHeight +
                   session.BuildSnapshot().armLength * std::sin(-session.Camera().pitch),
               1e-3f);
    CHECK(std::fabs(session.PivotNdc().x) < 1e-5f);
    CHECK(std::fabs(session.PivotNdc().y) < 1e-5f);
    std::printf("    飞到 y=%.2f m：相机 y=%.2f m，枢轴 NDC=(%.6f, %.6f)\n", feet,
                session.Camera().position.y, session.PivotNdc().x, session.PivotNdc().y);
}

// =============================================================================
// v0.3.11 镜头抖动回归：匀速行走 / 上下台阶 / 震屏触发条件
// =============================================================================
TEST_CASE(相机_匀速行走逐帧差分连续无跳变) {
    GameSession session(Greybox());
    const GameConfig cfg = session.Config();
    session.SetAspectRatio(16.0f / 9.0f);
    session.SetPlayerPosition(Vec3(0.0f, 0.0f, -9.0f), 0.0f);

    InputState walk;
    walk.moveForward = 1.0f;
    for (int i = 0; i < 30; ++i) session.Update(1.0f / 60.0f, walk);  // 先跑到匀速

    Vec3 prevPos = session.Camera().position;
    float prevYaw = session.Camera().yaw;
    float prevPitch = session.Camera().pitch;
    float prevStep = -1.0f;
    float minStep = 1e9f;
    float maxStep = 0.0f;
    float maxSecondDiff = 0.0f;   // 相邻帧位移长度之差：二阶差分，跳变会在这里露头
    float maxRoll = 0.0f;
    float maxNdc = 0.0f;
    for (int i = 0; i < 120; ++i) {
        session.Update(1.0f / 60.0f, walk);
        const SessionSnapshot snap = session.BuildSnapshot();
        const Vec3 pos = snap.camera.position;
        const float step = (pos - prevPos).Length();
        if (prevStep >= 0.0f) maxSecondDiff = std::max(maxSecondDiff, std::fabs(step - prevStep));
        prevStep = step;
        minStep = std::min(minStep, step);
        maxStep = std::max(maxStep, step);
        // 没有鼠标输入，朝向必须逐帧一模一样（任何重算/一帧延迟都会在这里暴露）
        CHECK_NEAR(snap.camera.yaw, prevYaw, 1e-6f);
        CHECK_NEAR(snap.camera.pitch, prevPitch, 1e-6f);
        maxRoll = std::max(maxRoll, std::fabs(snap.camera.rollDeg));
        maxNdc = std::max(maxNdc, std::max(std::fabs(snap.pivotNdc.x), std::fabs(snap.pivotNdc.y)));
        prevPos = pos;
        prevYaw = snap.camera.yaw;
        prevPitch = snap.camera.pitch;
    }
    CHECK_NEAR(maxStep, cfg.walkSpeed / 60.0f, 1e-4f);   // 一帧就走 3.2/60 米
    CHECK_NEAR(maxStep, minStep, 1e-5f);                 // 逐帧步长一致：没有忽快忽慢
    CHECK(maxSecondDiff < 1e-5f);                        // 二阶差分连续：没有跳变
    CHECK_NEAR(maxRoll, 0.0f, 1e-6f);                    // 走路不震屏
    CHECK(maxNdc < 1e-5f);                               // 枢轴仍居中
    std::printf("    行走 120 帧：每帧位移 %.5f m（最小 %.5f）、二阶差分 %.2e m、"
                "roll %.6f°、NDC %.2e\n",
                maxStep, minStep, maxSecondDiff, maxRoll, maxNdc);
}

TEST_CASE(相机_上下台阶不闪且枢轴仍居中) {
    // 在灰盒场景里加一级 0.25 m 的台阶（低于 stepHeight 0.3，可直接迈上去）
    SceneDefinition scene = *FindScene("greybox_01");
    Landmark stair;
    stair.name = "测试台阶";
    stair.bounds = Aabb::FromCenterExtents(Vec3(0.0f, 0.125f, -6.5f), Vec3(2.0f, 0.125f, 2.0f));
    stair.color = Vec3(0.55f, 0.55f, 0.57f);
    scene.landmarks.push_back(stair);

    GameSession session(scene);
    const GameConfig cfg = session.Config();
    session.SetAspectRatio(16.0f / 9.0f);

    InputState walk;
    walk.moveForward = 1.0f;
    float prevY = session.Camera().position.y;
    float maxJump = 0.0f;
    float maxNdc = 0.0f;
    float maxY = 0.0f;
    for (int i = 0; i < 150; ++i) {
        session.Update(1.0f / 60.0f, walk);
        const SessionSnapshot snap = session.BuildSnapshot();
        maxJump = std::max(maxJump, std::fabs(snap.camera.position.y - prevY));
        maxNdc = std::max(maxNdc, std::max(std::fabs(snap.pivotNdc.x), std::fabs(snap.pivotNdc.y)));
        maxY = std::max(maxY, snap.camera.position.y);
        prevY = snap.camera.position.y;
    }
    const float stepPerFrame = cfg.stepSmoothSpeed / 60.0f;
    CHECK_NEAR(session.Character().position.y, 0.0f, 1e-3f);   // 已经走下台阶回到地面
    CHECK(maxY > cfg.orbitPivotHeight);                        // 确实上过台阶
    CHECK(maxJump <= stepPerFrame + 1e-3f);                    // 竖直变化被限速，不再单帧跳 0.25 m
    CHECK(maxNdc < 1e-5f);                                     // 上下台阶时枢轴仍居中
    std::printf("    走过台阶：机位单帧最大竖直变化 %.4f m（限速 %.4f）、最高 %.2f m、"
                "NDC 最大 %.2e\n",
                maxJump, stepPerFrame, maxY, maxNdc);
}

TEST_CASE(相机_震屏只在落地冲击时触发) {
    GameSession session(Greybox());
    const GameConfig cfg = session.Config();
    CHECK(cfg.shakeEnabled);

    for (int i = 0; i < 10; ++i) session.Update(1.0f / 60.0f, InputState{});
    CHECK_NEAR(session.Camera().rollDeg, 0.0f, 1e-6f);      // 站着不动不抖

    InputState walk;
    walk.moveForward = 1.0f;
    float maxWalkRoll = 0.0f;
    for (int i = 0; i < 60; ++i) {
        session.Update(1.0f / 60.0f, walk);
        maxWalkRoll = std::max(maxWalkRoll, std::fabs(session.Camera().rollDeg));
    }
    CHECK_NEAR(maxWalkRoll, 0.0f, 1e-6f);                   // 正常走路不抖

    InputState jump;
    jump.moveForward = 1.0f;
    jump.jump = true;
    session.Update(1.0f / 60.0f, jump);                     // 起跳
    jump.jump = false;
    float airRoll = 0.0f;
    float landRoll = 0.0f;
    for (int i = 0; i < 180; ++i) {
        session.Update(1.0f / 60.0f, jump);
        const float roll = std::fabs(session.Camera().rollDeg);
        if (session.Character().onGround) landRoll = std::max(landRoll, roll);
        else airRoll = std::max(airRoll, roll);
    }
    CHECK_NEAR(airRoll, 0.0f, 1e-6f);                       // 上升/下落过程不抖
    CHECK(landRoll > 0.0f);                                 // 落地才有冲击
    CHECK(landRoll <= cfg.shakeRollDeg + 1e-4f);            // 且不超过配置上限

    // 开关关掉：同样的落地也完全不抖
    GameConfig quietCfg = cfg;
    quietCfg.shakeEnabled = false;
    GameSession quiet(Greybox(), quietCfg);
    InputState quietJump;
    quietJump.jump = true;
    quiet.Update(1.0f / 60.0f, quietJump);
    float maxQuietRoll = 0.0f;
    for (int i = 0; i < 180; ++i) {
        quiet.Update(1.0f / 60.0f, InputState{});
        maxQuietRoll = std::max(maxQuietRoll, std::fabs(quiet.Camera().rollDeg));
    }
    CHECK(quiet.Character().onGround);
    CHECK_NEAR(maxQuietRoll, 0.0f, 1e-6f);                  // shakeEnabled=false 时恒为 0
    std::printf("    震屏：行走 %.4f°、空中 %.4f°、落地 %.3f°（上限 %.2f°）、"
                "开关关闭 %.4f°\n",
                maxWalkRoll, airRoll, landRoll, cfg.shakeRollDeg, maxQuietRoll);
}
