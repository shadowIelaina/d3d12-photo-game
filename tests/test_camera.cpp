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

TEST_CASE(相机_遮挡时臂长与俯仰保持不变) {
    GameConfig cfg;
    ThirdPersonRig rig;
    // 矮方柱挡在身后 1.5 m：旧方案会抬高/收臂，新方案机位一点不动，只把柱子淡出
    rig.SetOccluders({Aabb::FromCenterExtents(Vec3(0.0f, 1.4f, -1.5f), Vec3(0.6f, 0.6f, 0.6f))});
    CharacterState actor;
    rig.SnapTo(actor.position, 0.0f, cfg);
    const float basePitch = rig.pitch;
    for (int i = 0; i < 90; ++i) {
        InputState idle;
        rig.Update(actor, idle, 0.016f, cfg);
    }
    CHECK_NEAR(rig.armLength, cfg.springArmLength, 1e-3f);   // 臂长仍是 3.5
    CHECK_NEAR(rig.pitch, basePitch, 1e-6f);                 // 俯仰不变
    CHECK_NEAR(rig.yaw, 0.0f, 1e-6f);                        // 方位不变
    CHECK(!rig.armBlocked);
    // 机位仍在球面上：枢轴 → 机位距离 = 臂长
    const Vec3 pivot = rig.PivotPoint(actor.position, cfg);
    CHECK_NEAR((rig.camera.position - pivot).Length(), cfg.springArmLength, 1e-3f);
    // 枢轴居中
    const Mat4 vp = rig.camera.ViewMatrix() *
                    rig.camera.ProjMatrix(16.0f / 9.0f, cfg.cameraNearPlane, cfg.cameraFarPlane);
    const float x = pivot.x * vp.m[0] + pivot.y * vp.m[4] + pivot.z * vp.m[8] + vp.m[12];
    const float y = pivot.x * vp.m[1] + pivot.y * vp.m[5] + pivot.z * vp.m[9] + vp.m[13];
    const float w = pivot.x * vp.m[3] + pivot.y * vp.m[7] + pivot.z * vp.m[11] + vp.m[15];
    CHECK(std::fabs(x / w) < 1e-5f);
    CHECK(std::fabs(y / w) < 1e-5f);
    std::printf("    遮挡：臂长 %.2f m、俯仰 %.1f°、方位 %.1f° 全部不变，NDC=(%.6f, %.6f)\n",
                rig.armLength, Rad2Deg(rig.pitch), Rad2Deg(rig.yaw), x / w, y / w);
}

TEST_CASE(相机_淡出目标只包含夹在中间的道具) {
    GameConfig cfg;
    ThirdPersonRig rig;
    // 0 号：正好挡在枢轴与机位之间；1 号：在侧面，不在视线上；2 号：在相机身后
    rig.SetOccluders({
        Aabb::FromCenterExtents(Vec3(0.0f, 1.4f, -1.5f), Vec3(0.6f, 0.6f, 0.6f)),
        Aabb::FromCenterExtents(Vec3(3.0f, 1.4f, -1.5f), Vec3(0.6f, 0.6f, 0.6f)),
        Aabb::FromCenterExtents(Vec3(0.0f, 1.4f, -6.0f), Vec3(0.6f, 0.6f, 0.6f)),
    });
    CharacterState actor;
    rig.SnapTo(actor.position, 0.0f, cfg);
    for (int i = 0; i < 120; ++i) {
        InputState idle;
        rig.Update(actor, idle, 0.016f, cfg);
    }
    const auto& alpha = rig.OccluderAlpha();
    CHECK(alpha.size() == 3);
    CHECK_NEAR(alpha[0], cfg.fadeMinAlpha, 1e-3f);   // 挡着的 → 淡出到最小透明度
    CHECK_NEAR(alpha[1], 1.0f, 1e-6f);               // 侧面的 → 保持不透明
    CHECK_NEAR(alpha[2], 1.0f, 1e-6f);               // 身后的 → 保持不透明
    std::printf("    淡出目标：挡住的 %.2f，侧面/身后 %.2f / %.2f\n", alpha[0], alpha[1],
                alpha[2]);
}

TEST_CASE(相机_淡出过渡有上限且进出都渐变) {
    GameConfig cfg;
    ThirdPersonRig rig;
    rig.SetOccluders({Aabb::FromCenterExtents(Vec3(0.0f, 1.4f, -1.5f), Vec3(0.6f, 0.6f, 0.6f))});
    CharacterState actor;
    rig.SnapTo(actor.position, 0.0f, cfg);
    // SnapTo 后已经算过一次淡出目标；这里从"完全不透明"开始观察完整过程
    const float dt = 0.016f;
    const float cap = cfg.fadeMaxStepPerSec * dt;

    // 重新设置同一批遮挡物 → 透明度重置为 1，便于观察完整过渡
    rig.SetOccluders({Aabb::FromCenterExtents(Vec3(0.0f, 1.4f, -1.5f), Vec3(0.6f, 0.6f, 0.6f))});
    float prev = rig.OccluderAlpha()[0];
    float maxStep = 0.0f;
    int framesToMin = 0;
    for (int i = 0; i < 120; ++i) {
        InputState idle;
        rig.Update(actor, idle, dt, cfg);
        const float now = rig.OccluderAlpha()[0];
        maxStep = std::max(maxStep, std::fabs(now - prev));
        prev = now;
        if (framesToMin == 0 && now <= cfg.fadeMinAlpha + 1e-3f) framesToMin = i + 1;
    }
    CHECK(maxStep <= cap + 1e-4f);                        // 单帧变化有上限
    CHECK(rig.OccluderAlpha()[0] <= cfg.fadeMinAlpha + 1e-3f);
    CHECK(framesToMin > 3);                               // 不是一帧闪掉
    std::printf("    淡出：单帧最大 %.3f（上限 %.3f），%d 帧到达 %.2f（约 %.2f s）\n", maxStep,
                cap, framesToMin, cfg.fadeMinAlpha, framesToMin * dt);

    // 人物走开（遮挡物不动）：透明物体要平滑恢复，而不是立刻变实心
    actor.position.z = -12.0f;
    {
        InputState idle;
        rig.Update(actor, idle, dt, cfg);
    }
    const float afterOne = rig.OccluderAlpha()[0];
    CHECK(afterOne > cfg.fadeMinAlpha && afterOne < 1.0f);   // 渐变回升
    for (int i = 0; i < 300; ++i) {
        InputState idle;
        rig.Update(actor, idle, dt, cfg);
    }
    CHECK_NEAR(rig.OccluderAlpha()[0], 1.0f, 1e-3f);         // 最终恢复原状
    std::printf("    恢复：一帧后 %.2f，之后回到 %.2f\n", afterOne, rig.OccluderAlpha()[0]);
}

TEST_CASE(相机_无遮挡时行为不变且全不透明) {
    GameConfig cfg;
    ThirdPersonRig rig;   // 没有遮挡物
    CharacterState actor;
    rig.SnapTo(actor.position, 0.0f, cfg);
    for (int i = 0; i < 60; ++i) {
        InputState idle;
        rig.Update(actor, idle, 0.016f, cfg);
    }
    CHECK_NEAR(rig.armLength, cfg.springArmLength, 1e-4f);
    const Vec3 pivot = rig.PivotPoint(actor.position, cfg);
    const Vec3 expect = pivot - ForwardFromYawPitch(rig.yaw, rig.pitch) * rig.armLength;
    CHECK_NEAR((rig.camera.position - expect).Length(), 0.0f, 1e-4f);
    CHECK(rig.OccluderAlpha().empty());
    std::printf("    无遮挡：机位 = 枢轴 + 球面偏移（误差 %.5f m），无淡出对象\n",
                (rig.camera.position - expect).Length());
}

TEST_CASE(相机_只在实体内部时才兜底收臂) {
    GameConfig cfg;
    ThirdPersonRig rig;
    // 把相机想落的位置整个包住的盒子：这是"相机确实在实体里"的兜底分支
    rig.SetOccluders({Aabb::FromCenterExtents(Vec3(0.0f, 1.6f, -3.4f), Vec3(0.8f, 0.8f, 0.8f))});
    CharacterState actor;
    rig.SnapTo(actor.position, 0.0f, cfg);
    for (int i = 0; i < 240; ++i) {
        InputState idle;
        rig.Update(actor, idle, 0.016f, cfg);
    }
    CHECK(rig.armBlocked);
    CHECK(rig.armLength >= cfg.armMinLength - 1e-4f);    // 仍守住 0.8 m 下限
    std::printf("    相机落在实体内部：兜底收臂到 %.2f m（下限 %.2f）\n", rig.armLength,
                cfg.armMinLength);
}

TEST_CASE(相机_贴身方柱保持臂长并淡出) {
    GameConfig cfg;
    ThirdPersonRig rig;
    // 方柱近面在枢轴背后 0.15 米：旧方案会掉到 0.35 m，新方案机位不动、把柱子淡出
    rig.SetOccluders({Aabb::FromCenterExtents(Vec3(0.0f, 1.1f, -0.45f), Vec3(0.6f, 0.6f, 0.3f))});
    CharacterState actor;
    rig.SnapTo(actor.position, 0.0f, cfg);
    for (int i = 0; i < 120; ++i) {
        InputState idle;
        rig.Update(actor, idle, 0.016f, cfg);
    }
    const Vec3 pivot = rig.PivotPoint(actor.position, cfg);
    CHECK_NEAR(rig.armLength, cfg.springArmLength, 1e-3f);
    CHECK((rig.camera.position - pivot).Length() >= cfg.armMinLength);
    CHECK_NEAR(rig.OccluderAlpha()[0], cfg.fadeMinAlpha, 1e-3f);
    std::printf("    贴身方柱：臂长保持 %.2f m（不再 0.35），方柱淡出到 %.2f\n", rig.armLength,
                rig.OccluderAlpha()[0]);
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

