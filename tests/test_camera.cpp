// =============================================================================
// test_camera.cpp —— v0.2.0 相机：缩放边界、俯仰边界、遮挡收短、右肩偏移
//                   v0.3.4 跟随：跟住人物、拖尾与帧率无关、快扫不穿模、遮挡迟滞
// =============================================================================
#include "CameraRig.h"
#include "TestFramework.h"

using namespace lantern;

namespace {

// 推进若干帧，让平滑收敛
void Settle(ThirdPersonRig& rig, const CharacterState& actor, const InputState& input,
            const GameConfig& cfg, int frames = 240) {
    InputState once;
    once.lookYaw = input.lookYaw;
    once.lookPitch = input.lookPitch;
    once.armZoom = input.armZoom;
    once.shoulderDelta = input.shoulderDelta;
    for (int i = 0; i < frames; ++i) {
        // 缩放/肩偏移只在第一帧给一次，避免累积成整数倍
        InputState step = once;
        if (i > 0) {
            step.armZoom = 0.0f;
            step.shoulderDelta = 0.0f;
        }
        rig.Update(actor, step, 0.016f, cfg);
    }
}

} // namespace

TEST_CASE(相机_滚轮缩放被限制在2到6米) {
    GameConfig cfg;
    ThirdPersonRig rig;
    CharacterState actor;
    rig.SnapTo(actor.position, 0.0f, cfg);
    CHECK_NEAR(rig.desiredArmLength, 3.6f, 1e-4f);

    // 连续往同一方向滚 60 格，确认不会越过下限
    InputState zoomIn;
    zoomIn.armZoom = 1.0f;
    for (int i = 0; i < 60; ++i) rig.Update(actor, zoomIn, 0.016f, cfg);
    CHECK_NEAR(rig.desiredArmLength, cfg.armMinLength, 1e-4f);
    CHECK_NEAR(rig.armLength, cfg.armMinLength, 0.02f);

    InputState zoomOut;
    zoomOut.armZoom = -1.0f;
    for (int i = 0; i < 60; ++i) rig.Update(actor, zoomOut, 0.016f, cfg);
    CHECK_NEAR(rig.desiredArmLength, cfg.armMaxLength, 1e-4f);
    CHECK_NEAR(rig.armLength, cfg.armMaxLength, 0.02f);
    std::printf("    缩放钳制：%.1f .. %.1f 米（最终 %.2f）\n", cfg.armMinLength,
                cfg.armMaxLength, rig.armLength);
}

TEST_CASE(相机_俯仰被限制在负60到70度) {
    GameConfig cfg;
    ThirdPersonRig rig;
    CharacterState actor;
    rig.SnapTo(actor.position, 0.0f, cfg);

    InputState up;
    up.lookPitch = 10.0f;  // 弧度，远超上限
    Settle(rig, actor, up, cfg);
    CHECK_NEAR(Rad2Deg(rig.pitch), cfg.springPitchMax, 0.5f);

    InputState down;
    down.lookPitch = -10.0f;
    Settle(rig, actor, down, cfg);
    CHECK_NEAR(Rad2Deg(rig.pitch), cfg.springPitchMin, 0.5f);
    std::printf("    俯仰钳制：%.0f° .. %.0f°\n", cfg.springPitchMin, cfg.springPitchMax);
}

TEST_CASE(相机_遮挡时自动拉近) {
    GameConfig cfg;
    ThirdPersonRig rig;
    // 角色身后 1.5 米处放一根方柱，正好挡住弹簧臂
    rig.SetOccluders({Aabb::FromCenterExtents(Vec3(0.0f, 1.4f, -1.5f), Vec3(0.6f, 0.6f, 0.6f))});

    CharacterState actor;
    rig.SnapTo(actor.position, 0.0f, cfg);
    for (int i = 0; i < 60; ++i) {
        InputState idle;
        rig.Update(actor, idle, 0.016f, cfg);
    }
    CHECK(rig.armBlocked);
    CHECK(rig.armLength < 1.2f);
    CHECK(rig.camera.position.z > -1.6f);  // 相机被拉到方柱前面

    // 去掉遮挡后应该慢慢拉回原臂长
    rig.SetOccluders({});
    for (int i = 0; i < 300; ++i) {
        InputState idle;
        rig.Update(actor, idle, 0.016f, cfg);
    }
    CHECK(!rig.armBlocked);
    CHECK(rig.armLength > 3.4f);
    std::printf("    遮挡收短到 %.2f 米，去掉遮挡后恢复到 %.2f 米\n", 0.75f, rig.armLength);
}

TEST_CASE(相机_右肩偏移作用在注视点) {
    GameConfig cfg;
    ThirdPersonRig rig;
    CharacterState actor;
    rig.SnapTo(actor.position, 0.0f, cfg);

    rig.SetShoulderOffset(1.0f, cfg);
    for (int i = 0; i < 120; ++i) {
        InputState idle;
        rig.Update(actor, idle, 0.016f, cfg);
    }
    CHECK_NEAR(rig.shoulderOffset, 1.0f, 1e-4f);
    CHECK(rig.camera.position.x > 0.8f);
    CHECK_NEAR(rig.armLength, cfg.springArmLength, 0.05f);  // 臂长不受肩偏移污染

    // 超出范围要被钳制
    rig.SetShoulderOffset(99.0f, cfg);
    CHECK_NEAR(rig.shoulderOffset, cfg.shoulderOffsetMax, 1e-4f);
    rig.SetArmLength(99.0f, cfg);
    CHECK_NEAR(rig.desiredArmLength, cfg.armMaxLength, 1e-4f);
    std::printf("    肩偏移 1.0 米时相机 x = %.2f，臂长仍为 %.2f 米\n", rig.camera.position.x,
                rig.armLength);
}

TEST_CASE(相机_走路时跟在人物身后且距离不漂) {
    GameConfig cfg;
    ThirdPersonRig rig;
    CharacterState actor;
    rig.SnapTo(actor.position, 0.0f, cfg);
    InputState idle;

    // 先静止 0.5 秒：拖尾收敛到 0，记下"静止机位相对角色的偏移"
    for (int i = 0; i < 30; ++i) rig.Update(actor, idle, 0.016f, cfg);
    const Vec3 restOffset = rig.camera.position - actor.position;

    // 以步行速度走 1 秒：相机必须跟着走，且稳态拖尾 = 角色速度 / springLag
    for (int i = 0; i < 60; ++i) {
        actor.position.z += cfg.walkSpeed * 0.016f;
        rig.Update(actor, idle, 0.016f, cfg);
    }
    const Vec3 walkOffset = rig.camera.position - actor.position;
    // 再走 10 帧：稳态下相对偏移应该一动不动（不漂、不抖）
    for (int i = 0; i < 10; ++i) {
        actor.position.z += cfg.walkSpeed * 0.016f;
        rig.Update(actor, idle, 0.016f, cfg);
    }
    CHECK((rig.camera.position - actor.position - walkOffset).Length() < 1e-3f);
    CHECK_NEAR(walkOffset.z, restOffset.z - cfg.walkSpeed / cfg.springLag, 0.03f);
    CHECK_NEAR(walkOffset.x, restOffset.x, 0.01f);  // 肩偏移不跟着速度漂

    // 停下 0.6 秒：机位平滑回到静止偏移，没有冲过头
    for (int i = 0; i < 40; ++i) rig.Update(actor, idle, 0.016f, cfg);
    const Vec3 stopOffset = rig.camera.position - actor.position;
    CHECK_NEAR(stopOffset.z, restOffset.z, 0.02f);
    std::printf("    静止偏移 z = %.2f，走路稳态 z = %.2f（拖尾 %.2f 米），停下后 z = %.2f\n",
                restOffset.z, walkOffset.z, restOffset.z - walkOffset.z, stopOffset.z);
}

TEST_CASE(相机_跟随的拖尾与帧率无关) {
    GameConfig cfg;
    // 同一段匀速直线运动，用不同帧率采样到 t = 1.0 秒时的机位
    auto cameraAtOneSecond = [&cfg](float dt) {
        ThirdPersonRig rig;
        CharacterState actor;
        rig.SnapTo(actor.position, 0.0f, cfg);
        InputState idle;
        const int frames = static_cast<int>(std::lround(1.0f / dt));
        for (int i = 0; i < frames; ++i) {
            actor.position.z = cfg.walkSpeed * static_cast<float>(i + 1) * dt;
            rig.Update(actor, idle, dt, cfg);
        }
        return rig.camera.position;
    };

    const Vec3 at144 = cameraAtOneSecond(1.0f / 144.0f);
    const Vec3 at60 = cameraAtOneSecond(1.0f / 60.0f);
    const Vec3 at30 = cameraAtOneSecond(1.0f / 30.0f);
    CHECK((at144 - at60).Length() < 0.002f);
    CHECK((at144 - at30).Length() < 0.002f);
    std::printf("    144/60 fps 机位差 %.3f mm，144/30 fps 机位差 %.3f mm\n",
                (at144 - at60).Length() * 1000.0f, (at144 - at30).Length() * 1000.0f);
}

TEST_CASE(相机_鼠标快扫不穿过方块) {
    GameConfig cfg;
    ThirdPersonRig rig;
    // 方块挡在"起始机位"和"yaw +90° 后的机位"之间：两端射线都碰不到它，
    // 只有平滑过程中的中间机位会扫进去
    const Aabb box = Aabb::FromCenterExtents(Vec3(-1.5f, 1.5f, -1.7f), Vec3(0.3f, 1.5f, 0.3f));
    rig.SetOccluders({box});

    CharacterState actor;
    rig.SnapTo(actor.position, 0.0f, cfg);

    InputState flick;
    flick.lookYaw = Deg2Rad(90.0f);
    bool inside = false;
    for (int i = 0; i < 90; ++i) {
        rig.Update(actor, i == 0 ? flick : InputState{}, 0.016f, cfg);
        const Vec3 p = rig.camera.position;
        if (p.x > box.min.x && p.x < box.max.x && p.y > box.min.y && p.y < box.max.y &&
            p.z > box.min.z && p.z < box.max.z) {
            inside = true;
        }
    }
    CHECK(!inside);
    // 结束后仍然停在方块外侧（没被钳制到错误的方向上）
    CHECK(rig.camera.position.x < box.min.x);
    std::printf("    快扫 90° 后机位 = (%.2f, %.2f, %.2f)，全程未进入方块\n", rig.camera.position.x,
                rig.camera.position.y, rig.camera.position.z);
}

TEST_CASE(相机_遮挡解除后先保持再拉远) {
    GameConfig cfg;
    ThirdPersonRig rig;
    rig.SetOccluders({Aabb::FromCenterExtents(Vec3(0.0f, 1.4f, -1.5f), Vec3(0.6f, 0.6f, 0.6f))});
    CharacterState actor;
    rig.SnapTo(actor.position, 0.0f, cfg);
    InputState idle;
    for (int i = 0; i < 60; ++i) rig.Update(actor, idle, 0.016f, cfg);
    const float blockedArm = rig.armLength;
    CHECK(blockedArm < 1.2f);

    // 迟滞窗口（0.15 秒）内不许拉远：避免绕柱时逐帧"收短-拉远"来回抽动
    rig.SetOccluders({});
    for (int i = 0; i < 8; ++i) rig.Update(actor, idle, 0.016f, cfg);
    CHECK_NEAR(rig.armLength, blockedArm, 0.01f);

    // 窗口过后正常拉远
    for (int i = 0; i < 90; ++i) rig.Update(actor, idle, 0.016f, cfg);
    CHECK(rig.armLength > blockedArm + 1.0f);
    std::printf("    遮挡时 %.2f 米 → 0.13 秒后仍 %.2f 米 → 再过 1.4 秒 %.2f 米\n", blockedArm,
                blockedArm, rig.armLength);
}
