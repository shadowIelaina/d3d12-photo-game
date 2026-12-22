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

TEST_CASE(相机_滚轮缩放被限制在零点八到五米) {
    GameConfig cfg;
    ThirdPersonRig rig;
    CharacterState actor;
    rig.SnapTo(actor.position, 0.0f, cfg);
    CHECK_NEAR(rig.desiredArmLength, cfg.springArmLength, 1e-4f);

    // 连续往同一方向滚 60 格，确认不会越过下限
    InputState zoomIn;
    zoomIn.armZoom = 1.0f;
    for (int i = 0; i < 60; ++i) rig.Update(actor, zoomIn, 0.016f, cfg);
    CHECK_NEAR(rig.desiredArmLength, cfg.armMinLength, 1e-4f);
    CHECK_NEAR(rig.armLength, cfg.armMinLength, 0.15f);  // 臂长平滑收敛中

    InputState zoomOut;
    zoomOut.armZoom = -1.0f;
    for (int i = 0; i < 60; ++i) rig.Update(actor, zoomOut, 0.016f, cfg);
    CHECK_NEAR(rig.desiredArmLength, cfg.armMaxLength, 1e-4f);
    CHECK_NEAR(rig.armLength, cfg.armMaxLength, 0.15f);
    std::printf("    缩放钳制：%.1f .. %.1f 米（最终 %.2f）\n", cfg.armMinLength,
                cfg.armMaxLength, rig.armLength);
}

TEST_CASE(相机_俯仰被限制在负80到70度) {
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

TEST_CASE(相机_轨道相机忽略肩偏移_自由相机才生效) {
    GameConfig cfg;
    ThirdPersonRig rig;
    CharacterState actor;
    rig.SnapTo(actor.position, 0.0f, cfg);
    CHECK(rig.Orbit());

    // 轨道相机：规格禁止肩部横移，肩偏移被强制归零
    rig.SetShoulderOffset(1.0f, cfg);
    for (int i = 0; i < 120; ++i) {
        InputState idle;
        rig.Update(actor, idle, 0.016f, cfg);
    }
    CHECK_NEAR(rig.shoulderOffset, 0.0f, 1e-4f);
    CHECK_NEAR(rig.camera.position.x, 0.0f, 1e-3f);
    CHECK_NEAR(rig.armLength, cfg.springArmLength, 0.05f);

    // 自由相机（V 调试视角）：肩偏移作用在注视点上，臂长不受污染
    rig.SetOrbit(false);
    rig.SetShoulderOffset(1.0f, cfg);
    for (int i = 0; i < 120; ++i) {
        InputState idle;
        rig.Update(actor, idle, 0.016f, cfg);
    }
    CHECK_NEAR(rig.shoulderOffset, 1.0f, 1e-4f);
    CHECK(rig.camera.position.x > 0.8f);
    CHECK_NEAR(rig.armLength, cfg.springArmLength, 0.05f);

    // 超出范围要被钳制
    rig.SetShoulderOffset(99.0f, cfg);
    CHECK_NEAR(rig.shoulderOffset, cfg.shoulderOffsetMax, 1e-4f);
    rig.SetArmLength(99.0f, cfg);
    CHECK_NEAR(rig.desiredArmLength, cfg.armMaxLength, 1e-4f);
    std::printf("    轨道相机肩偏移归零、x = 0.00；自由相机 x = %.2f，臂长仍为 %.2f 米\n",
                rig.camera.position.x, rig.armLength);
}

TEST_CASE(相机_走路时相对机位恒定不漂) {
    GameConfig cfg;
    ThirdPersonRig rig;
    CharacterState actor;
    rig.SnapTo(actor.position, 0.0f, cfg);
    InputState idle;

    for (int i = 0; i < 30; ++i) rig.Update(actor, idle, 0.016f, cfg);
    const Vec3 restOffset = rig.camera.position - actor.position;

    // 走 1 秒：机位 = 枢轴 + 偏移，不允许有速度前瞻/拖尾
    for (int i = 0; i < 60; ++i) {
        actor.position.z += cfg.walkSpeed * 0.016f;
        rig.Update(actor, idle, 0.016f, cfg);
    }
    const Vec3 walkOffset = rig.camera.position - actor.position;
    CHECK((walkOffset - restOffset).Length() < 1e-4f);  // 严格等于静止偏移
    CHECK_NEAR(walkOffset.y, cfg.orbitPivotHeight + cfg.springArmLength * std::sin(0.14f), 0.05f);

    // 枢轴必须仍在画面正中心
    const Mat4 vp = rig.camera.ViewMatrix() * rig.camera.ProjMatrix(16.0f / 9.0f,
                                                                   cfg.cameraNearPlane, cfg.cameraFarPlane);
    const Vec3 pivot = rig.PivotPoint(actor.position, cfg);
    const float x = pivot.x * vp.m[0] + pivot.y * vp.m[4] + pivot.z * vp.m[8] + vp.m[12];
    const float y = pivot.x * vp.m[1] + pivot.y * vp.m[5] + pivot.z * vp.m[9] + vp.m[13];
    const float w = pivot.x * vp.m[3] + pivot.y * vp.m[7] + pivot.z * vp.m[11] + vp.m[15];
    CHECK(std::fabs(x / w) < 1e-5f);
    CHECK(std::fabs(y / w) < 1e-5f);
    std::printf("    静止偏移 (%.2f, %.2f, %.2f)，走路偏移相同（拖尾 %.4f 米），枢轴 NDC = (%.6f, %.6f)\n",
                restOffset.x, restOffset.y, restOffset.z, (walkOffset - restOffset).Length(),
                x / w, y / w);
}

TEST_CASE(相机_机位与臂长跟帧率无关) {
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
    CHECK((at144 - at60).Length() < 1e-4f);
    CHECK((at144 - at30).Length() < 1e-4f);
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

TEST_CASE(相机_遮挡收短快_伸张慢) {
    GameConfig cfg;
    ThirdPersonRig rig;
    rig.SetOccluders({Aabb::FromCenterExtents(Vec3(0.0f, 1.4f, -1.5f), Vec3(0.6f, 0.6f, 0.6f))});
    CharacterState actor;
    rig.SnapTo(actor.position, 0.0f, cfg);
    InputState idle;

    // 收短：k = 30，0.2 秒内基本贴到允许臂长
    for (int i = 0; i < 12; ++i) rig.Update(actor, idle, 0.016f, cfg);
    const float blockedArm = rig.armLength;
    CHECK(blockedArm < 1.0f);

    // 伸张：k = 4，0.13 秒只伸一小段（远不到满臂长），1.4 秒后才接近 3.5 米
    rig.SetOccluders({});
    for (int i = 0; i < 8; ++i) rig.Update(actor, idle, 0.016f, cfg);
    const float afterShort = rig.armLength;
    CHECK(afterShort > blockedArm);
    CHECK(afterShort < cfg.springArmLength * 0.6f);   // 0.13 秒只伸约 40%
    for (int i = 0; i < 90; ++i) rig.Update(actor, idle, 0.016f, cfg);
    CHECK(rig.armLength > cfg.springArmLength - 0.15f);
    std::printf("    收短到 %.2f 米 → 解除后 0.13 秒 %.2f 米 → 1.4 秒 %.2f 米（k=%.0f/%.0f）\n",
                blockedArm, afterShort, rig.armLength, cfg.armSnapInFactor, cfg.springLag);
}
