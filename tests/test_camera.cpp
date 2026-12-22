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
    for (int i = 0; i < frames; ++i) {
        // 缩放/肩偏移只在第一帧给一次，避免累积成整数倍
        InputState step = once;
        if (i > 0) {
            step.armZoom = 0.0f;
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

TEST_CASE(相机_遮挡时优先抬高保持臂长) {
    GameConfig cfg;
    ThirdPersonRig rig;
    // 矮方柱：顶面 2.0 m，挡住身后 1.5 m 的机位，但抬头能越过
    rig.SetOccluders({Aabb::FromCenterExtents(Vec3(0.0f, 1.4f, -1.5f), Vec3(0.6f, 0.6f, 0.6f))});
    CharacterState actor;
    rig.SnapTo(actor.position, 0.0f, cfg);

    const float restY = rig.camera.position.y;
    for (int i = 0; i < 90; ++i) {
        InputState idle;
        rig.Update(actor, idle, 0.016f, cfg);
    }
    // 臂长保持在 3.5 米量级：靠抬高机位越过遮挡，而不是拉近
    CHECK(rig.armLength > cfg.springArmLength - 0.1f);
    CHECK(!rig.armBlocked);
    CHECK(rig.avoidPitch < Deg2Rad(-1.0f));  // pitch 更负 = 机位抬高
    CHECK(rig.camera.position.y > restY + 0.3f);
    // 机位沿球面挪动，但离枢轴仍是臂长
    const Vec3 pivot = rig.PivotPoint(actor.position, cfg);
    CHECK_NEAR((rig.camera.position - pivot).Length(), rig.armLength, 1e-3f);
    std::printf("    矮柱遮挡：臂长 %.2f m（未收短），抬高 %.1f°，机位 y %.2f → %.2f\n",
                rig.armLength, Rad2Deg(rig.avoidPitch), restY, rig.camera.position.y);
}

TEST_CASE(相机_抬高不够时横向绕开) {
    GameConfig cfg;
    ThirdPersonRig rig;
    // 又高又窄的一堵墙（顶 6 m）：抬头没用，但左右绕得开
    rig.SetOccluders({Aabb::FromCenterExtents(Vec3(0.0f, 3.0f, -1.2f), Vec3(0.5f, 3.0f, 0.3f))});
    CharacterState actor;
    rig.SnapTo(actor.position, 0.0f, cfg);
    for (int i = 0; i < 120; ++i) {
        InputState idle;
        rig.Update(actor, idle, 0.016f, cfg);
    }
    CHECK(std::fabs(rig.avoidYaw) > Deg2Rad(5.0f));
    CHECK(rig.armLength > cfg.springArmLength - 0.1f);
    CHECK(!rig.armBlocked);
    std::printf("    高墙遮挡：横向绕开 %.1f°、抬高 %.1f°，臂长 %.2f m\n", Rad2Deg(rig.avoidYaw),
                Rad2Deg(rig.avoidPitch), rig.armLength);
}

TEST_CASE(相机_无遮挡时行为与纯球面机位一致) {
    GameConfig cfg;
    ThirdPersonRig rig;   // 没有遮挡物
    CharacterState actor;
    rig.SnapTo(actor.position, 0.0f, cfg);
    for (int i = 0; i < 60; ++i) {
        InputState idle;
        rig.Update(actor, idle, 0.016f, cfg);
    }
    CHECK_NEAR(rig.avoidPitch, 0.0f, 1e-6f);
    CHECK_NEAR(rig.avoidYaw, 0.0f, 1e-6f);
    CHECK_NEAR(rig.armLength, cfg.springArmLength, 1e-4f);
    const Vec3 pivot = rig.PivotPoint(actor.position, cfg);
    const Vec3 expect = pivot - ForwardFromYawPitch(rig.yaw, rig.pitch) * rig.armLength;
    CHECK_NEAR((rig.camera.position - expect).Length(), 0.0f, 1e-4f);
    std::printf("    无遮挡：规避偏移为 0，机位 = 枢轴 + 球面偏移（误差 %.5f m）\n",
                (rig.camera.position - expect).Length());
}

TEST_CASE(相机_规避过渡平滑且单帧有上限) {
    GameConfig cfg;
    ThirdPersonRig rig;
    rig.SetOccluders({Aabb::FromCenterExtents(Vec3(0.0f, 1.4f, -1.5f), Vec3(0.6f, 0.6f, 0.6f))});
    CharacterState actor;
    rig.SnapTo(actor.position, 0.0f, cfg);

    float prevPitch = rig.avoidPitch;
    float prevYaw = rig.avoidYaw;
    float maxPitchStep = 0.0f;
    float maxYawStep = 0.0f;
    for (int i = 0; i < 90; ++i) {
        InputState idle;
        rig.Update(actor, idle, 0.016f, cfg);
        maxPitchStep = std::max(maxPitchStep, std::fabs(rig.avoidPitch - prevPitch));
        maxYawStep = std::max(maxYawStep, std::fabs(rig.avoidYaw - prevYaw));
        prevPitch = rig.avoidPitch;
        prevYaw = rig.avoidYaw;
    }
    const float cap = Deg2Rad(cfg.avoidMaxSpeedDeg) * 0.016f + 1e-5f;
    CHECK(maxPitchStep <= cap);
    CHECK(maxYawStep <= cap);

    // 玩家一转视角：让位（输入优先），规避角快速回零且不超限速
    InputState turn;
    turn.lookYaw = 0.02f;
    rig.Update(actor, turn, 0.016f, cfg);
    CHECK(std::fabs(rig.avoidPitch) < Deg2Rad(cfg.avoidPitchMaxDeg));
    std::printf("    规避过渡：单帧最大 俯仰 %.2f°、横向 %.2f°（上限 %.2f°）\n",
                Rad2Deg(maxPitchStep), Rad2Deg(maxYawStep), Rad2Deg(cap));
}

TEST_CASE(相机_规避时机位始终LookAt枢轴) {
    GameConfig cfg;
    ThirdPersonRig rig;
    rig.SetOccluders({Aabb::FromCenterExtents(Vec3(0.0f, 1.8f, -1.4f), Vec3(1.2f, 1.8f, 0.3f))});
    CharacterState actor;
    rig.SnapTo(actor.position, 0.0f, cfg);

    float worst = 0.0f;
    for (int i = 0; i < 120; ++i) {
        InputState idle;
        if (i % 20 == 0) idle.lookYaw = 0.05f;   // 中途穿插玩家输入
        rig.Update(actor, idle, 0.016f, cfg);
        const Mat4 vp = rig.camera.ViewMatrix() *
                        rig.camera.ProjMatrix(16.0f / 9.0f, cfg.cameraNearPlane, cfg.cameraFarPlane);
        const Vec3 pivot = rig.PivotPoint(actor.position, cfg);
        const float x = pivot.x * vp.m[0] + pivot.y * vp.m[4] + pivot.z * vp.m[8] + vp.m[12];
        const float y = pivot.x * vp.m[1] + pivot.y * vp.m[5] + pivot.z * vp.m[9] + vp.m[13];
        const float w = pivot.x * vp.m[3] + pivot.y * vp.m[7] + pivot.z * vp.m[11] + vp.m[15];
        worst = std::max(worst, std::max(std::fabs(x / w), std::fabs(y / w)));
    }
    CHECK(worst < 1e-5f);
    std::printf("    规避+输入混合 120 帧：枢轴 NDC 最大 %.7f\n", worst);
}

TEST_CASE(相机_遮挡收短不突破最小臂长) {
    GameConfig cfg;
    ThirdPersonRig rig;
    // 方柱近面在枢轴背后 0.15 米（不包住枢轴）：命中距离 - 安全缝 = -0.05，
    // 必须被压到 0.8 米下限，而不是 0.35 米
    rig.SetOccluders({Aabb::FromCenterExtents(Vec3(0.0f, 1.1f, -0.45f), Vec3(0.6f, 0.6f, 0.3f))});
    CharacterState actor;
    rig.SnapTo(actor.position, 0.0f, cfg);
    CHECK_NEAR(rig.armLength, cfg.armMinLength, 1e-4f);  // 直接吸附也不低于 0.8

    for (int i = 0; i < 120; ++i) {
        InputState idle;
        rig.Update(actor, idle, 0.016f, cfg);
    }
    CHECK(rig.armBlocked);
    CHECK(rig.armLength >= cfg.armMinLength - 1e-4f);
    CHECK_NEAR(rig.armLength, cfg.armMinLength, 1e-3f);
    // 机位离枢轴必须 ≥ 0.8 米，不能挤到人物身上
    const Vec3 pivot = rig.PivotPoint(actor.position, cfg);
    CHECK((rig.camera.position - pivot).Length() >= cfg.armMinLength - 1e-3f);
    std::printf("    贴身方柱：臂长稳定在 %.2f 米（下限 %.2f），机位到枢轴 %.2f 米\n",
                rig.armLength, cfg.armMinLength, (rig.camera.position - pivot).Length());
}

TEST_CASE(相机_不把角色自身当遮挡) {
    GameConfig cfg;
    ThirdPersonRig rig;
    // 角色自身碰撞体（含枢轴）被塞进遮挡列表：必须忽略，臂长保持默认
    const Vec3 actorPos(0.0f, 0.0f, 0.0f);
    const Aabb self = Aabb::FromCenterExtents(actorPos + Vec3(0.0f, 0.9f, 0.0f),
                                              Vec3(0.55f, 0.9f, 0.55f));
    rig.SetOccluders({self});
    CharacterState actor;
    actor.position = actorPos;
    rig.SnapTo(actorPos, 0.0f, cfg);
    CHECK_NEAR(rig.armLength, cfg.springArmLength, 1e-4f);
    for (int i = 0; i < 60; ++i) {
        InputState idle;
        rig.Update(actor, idle, 0.016f, cfg);
    }
    CHECK(!rig.armBlocked);
    CHECK_NEAR(rig.armLength, cfg.springArmLength, 1e-3f);
    std::printf("    自身碰撞体被忽略：臂长 %.2f 米（默认 %.2f）\n", rig.armLength,
                cfg.springArmLength);
}

TEST_CASE(相机_旋转时臂长平滑且不低于下限) {
    GameConfig cfg;
    ThirdPersonRig rig;
    // 4 根方柱围在四周：转到任何方向都会被挡住，用来压测收短过程
    rig.SetOccluders({
        Aabb::FromCenterExtents(Vec3(0.0f, 1.2f, -1.0f), Vec3(0.5f, 1.2f, 0.3f)),
        Aabb::FromCenterExtents(Vec3(1.0f, 1.2f, 0.0f), Vec3(0.3f, 1.2f, 0.5f)),
        Aabb::FromCenterExtents(Vec3(0.0f, 1.2f, 1.0f), Vec3(0.5f, 1.2f, 0.3f)),
        Aabb::FromCenterExtents(Vec3(-1.0f, 1.2f, 0.0f), Vec3(0.3f, 1.2f, 0.5f)),
    });
    CharacterState actor;
    rig.SnapTo(actor.position, 0.0f, cfg);

    // 用 2 秒转满 360°（60 fps），逐帧检查：不突跳、不越界
    InputState spin;
    spin.lookYaw = Deg2Rad(360.0f) / 120.0f;
    float minArm = rig.armLength;
    float maxShrinkStep = 0.0f;
    float prev = rig.armLength;
    for (int i = 0; i < 120; ++i) {
        rig.Update(actor, spin, 1.0f / 60.0f, cfg);
        minArm = std::min(minArm, rig.armLength);
        maxShrinkStep = std::max(maxShrinkStep, prev - rig.armLength);  // 只管收短
        prev = rig.armLength;
    }
    CHECK(minArm >= cfg.armMinLength - 1e-4f);
    CHECK(minArm <= cfg.armMaxLength + 1e-4f);
    // 单帧收短量不超过 限速 * dt
    CHECK(maxShrinkStep <= cfg.armShrinkMaxSpeed / 60.0f + 1e-3f);
    std::printf("    旋转 360°：最小臂长 %.2f 米，单帧最大收短 %.3f 米（限速 %.1f m/s → %.3f）\n",
                minArm, maxShrinkStep, cfg.armShrinkMaxSpeed, cfg.armShrinkMaxSpeed / 60.0f);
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
                blockedArm, afterShort, rig.armLength, cfg.armShrinkK, cfg.armGrowK);
}
