// =============================================================================
// test_scene_data.cpp —— v0.3.0 场景渲染数据：道具布局、材质接管、曝光参数、
// 快照速度比例（渲染层不做玩法判断，数据必须由逻辑层提供）
// =============================================================================
#include <cmath>

#include "GameSession.h"
#include "SceneTypes.h"
#include "TestFramework.h"

using namespace lantern;

namespace {
const SceneDefinition& Greybox() { return *FindScene("greybox_01"); }
} // namespace

TEST_CASE(场景_v0_3_0渲染字段齐全) {
    const SceneDefinition& scene = Greybox();
    CHECK(!scene.environmentMap.empty());
    CHECK(scene.environmentMap == "env/moonless_golf_1k.hdr");
    CHECK(scene.exposure > -4.0f && scene.exposure < 4.0f);
    CHECK(scene.iblDiffuse > 0.0f);
    CHECK(scene.iblSpecular > 0.0f);
    CHECK(scene.shadowStrength > 0.0f && scene.shadowStrength <= 1.0f);
    CHECK(scene.fogDensity >= 0.0f && scene.fogDensity < 1.0f);
    CHECK(scene.groundUvScale > 0.0f);
    // 低角度月光：方向向量的 y 分量必须是负的（往下照）
    CHECK(scene.lightDirection.y < 0.0f);
    std::printf("    环境贴图 %s，曝光 %.2f EV，雾密度 %.3f\n", scene.environmentMap.c_str(),
                scene.exposure, scene.fogDensity);
}

TEST_CASE(场景_道具实例落在平台范围内且参数合法) {
    const SceneDefinition& scene = Greybox();
    CHECK(scene.props.size() >= 6);  // P1 要求先接 4-6 个道具
    int emissiveProps = 0;
    for (const PropPlacement& prop : scene.props) {
        CHECK(!prop.model.empty());
        CHECK(prop.scale > 0.0f && prop.scale <= 4.0f);
        CHECK(std::fabs(prop.position.x) <= 14.0f);
        CHECK(std::fabs(prop.position.z) <= 14.0f);
        CHECK(prop.position.y >= 0.0f && prop.position.y < 6.0f);
        CHECK(std::fabs(prop.yawDeg) <= 360.0f);
        if (prop.emissive > 0.0f) ++emissiveProps;
    }
    // 至少有一个暖色自发光道具（火塘/灯笼），否则夜景没有第二个光源
    CHECK(emissiveProps >= 1);
    std::printf("    道具 %zu 个，其中自发光 %d 个\n", scene.props.size(), emissiveProps);
}

TEST_CASE(场景_道具接管观感后碰撞与遮挡仍然生效) {
    const SceneDefinition& scene = Greybox();
    int invisibleButSolid = 0;
    for (const Landmark& landmark : scene.landmarks) {
        if (!landmark.visible) {
            ++invisibleButSolid;
            CHECK(landmark.solid || landmark.occluder);
        }
    }
    CHECK(invisibleButSolid >= 4);  // 地台/方柱/背景墙/遮挡柱交给道具呈现

    const std::vector<Aabb> colliders = BuildColliders(scene);
    const std::vector<Aabb> occluders = BuildOccluders(scene);
    CHECK(!colliders.empty());
    CHECK(occluders.size() >= colliders.size());
    // 中央定点机位不能有实心碰撞，否则玩家站不进去（用中心点 + 四角做包含测试）
    int overlaps = 0;
    const Vec3 probeCenter = scene.spot.center + Vec3(0.0f, 0.9f, 0.0f);
    for (const Aabb& box : colliders) {
        if (box.Contains(probeCenter)) ++overlaps;
        for (const Vec3& corner : {Vec3(probeCenter.x + 0.4f, probeCenter.y, probeCenter.z),
                                   Vec3(probeCenter.x - 0.4f, probeCenter.y, probeCenter.z),
                                   Vec3(probeCenter.x, probeCenter.y, probeCenter.z + 0.4f),
                                   Vec3(probeCenter.x, probeCenter.y, probeCenter.z - 0.4f)}) {
            if (box.Contains(corner)) ++overlaps;
        }
    }
    CHECK(overlaps == 0);
    std::printf("    可见性交给道具的地标 %d 个，碰撞盒 %zu 个，遮挡盒 %zu 个\n",
                invisibleButSolid, colliders.size(), occluders.size());
}

TEST_CASE(快照_速度比例静态为0移动为正) {
    GameSession session(Greybox());
    session.SetPlayerPosition(Vec3(0.0f, 0.0f, -9.0f), 0.0f);

    InputState idle;
    session.Update(0.02f, idle);
    const SessionSnapshot before = session.BuildSnapshot();
    CHECK_NEAR(before.actorSpeed01, 0.0f, 1e-4f);

    InputState forward;
    forward.moveForward = 1.0f;
    for (int i = 0; i < 60; ++i) session.Update(0.01f, forward);
    const SessionSnapshot moving = session.BuildSnapshot();
    CHECK(moving.actorSpeed01 > 0.2f);
    CHECK(moving.actorSpeed01 <= 1.0f);

    InputState sprint;
    sprint.moveForward = 1.0f;
    sprint.sprint = true;
    for (int i = 0; i < 120; ++i) session.Update(0.01f, sprint);
    const SessionSnapshot sprinting = session.BuildSnapshot();
    CHECK(sprinting.actorSpeed01 > moving.actorSpeed01);
    CHECK(sprinting.actorSpeed01 <= 1.0f);
    std::printf("    速度比例：静止 %.2f，步行 %.2f，冲刺 %.2f\n", before.actorSpeed01,
                moving.actorSpeed01, sprinting.actorSpeed01);
}

TEST_CASE(场景_八步判定所需地标都在画面里) {
    const SceneDefinition& scene = Greybox();
    // 主体（提灯者）从南侧入场，定点光圈在原点，背景墙在 +Z 方向
    CHECK(scene.playerStart.z < scene.spot.center.z);
    bool hasBackground = false;
    for (const Landmark& landmark : scene.landmarks) {
        if (landmark.bounds.max.z > 6.0f) hasBackground = true;
    }
    CHECK(hasBackground);
    CHECK(scene.landmarks.size() >= 8);
}
