// =============================================================================
// test_camera.cpp —— v0.2.0 相机：缩放边界、俯仰边界、遮挡收短、右肩偏移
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
