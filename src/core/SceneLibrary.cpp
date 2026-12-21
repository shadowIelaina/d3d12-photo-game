// =============================================================================
// SceneLibrary.cpp —— 内置场景注册表
// 第一版只有一张灰盒场景「灯下空地」，四个场景作者按同一结构追加即可。
// =============================================================================
#include "SceneTypes.h"

namespace lantern {
namespace {

Landmark MakeLandmark(const char* name, const Vec3& center, const Vec3& halfExtents,
                      const Vec3& color, bool solid = true, bool occluder = true) {
    Landmark lm;
    lm.name = name;
    lm.bounds = Aabb::FromCenterExtents(center, halfExtents);
    lm.color = color;
    lm.solid = solid;
    lm.occluder = occluder;
    return lm;
}

std::vector<SceneDefinition> BuildAllScenes() {
    std::vector<SceneDefinition> scenes;

    // ---------------------------------------------------------------------
    // 灰盒场景：一块 30x30 的灰色地台，几根方柱做尺度参照和遮挡物，
    // 中央是「定点机位」光圈，玩家从南侧入场。
    // ---------------------------------------------------------------------
    SceneDefinition greybox;
    greybox.id = "greybox_01";
    greybox.displayName = "灰盒 · 灯下空地";
    greybox.author = "架构师";
    greybox.playerStart = Vec3(0.0f, 0.0f, -9.0f);
    greybox.playerYawDeg = 0.0f;
    greybox.spot.center = Vec3(0.0f, 0.0f, 0.0f);
    greybox.spot.radius = 2.0f;

    // 地台（不作为角色碰撞体，角色脚底直接贴 y=0 平面）
    greybox.landmarks.push_back(
        MakeLandmark("地台", Vec3(0.0f, -0.1f, 0.0f), Vec3(15.0f, 0.1f, 15.0f),
                     Vec3(0.34f, 0.35f, 0.37f), false, false));
    // 左侧方柱
    greybox.landmarks.push_back(
        MakeLandmark("左方柱", Vec3(-5.0f, 1.5f, 2.5f), Vec3(1.0f, 1.5f, 1.0f),
                     Vec3(0.55f, 0.55f, 0.58f)));
    // 右侧方柱
    greybox.landmarks.push_back(
        MakeLandmark("右方柱", Vec3(5.5f, 1.2f, 1.5f), Vec3(1.2f, 1.2f, 1.2f),
                     Vec3(0.50f, 0.52f, 0.56f)));
    // 背景矮墙（构图背景，不挡正面机位）
    greybox.landmarks.push_back(
        MakeLandmark("背景墙", Vec3(0.0f, 1.0f, 8.0f), Vec3(6.0f, 1.0f, 0.4f),
                     Vec3(0.42f, 0.44f, 0.48f)));
    // 南侧遮挡柱：绕到某些角度时会挡住主体，用来验证遮挡射线
    greybox.landmarks.push_back(
        MakeLandmark("南侧遮挡柱", Vec3(2.3f, 1.6f, -2.4f), Vec3(0.9f, 1.6f, 0.9f),
                     Vec3(0.48f, 0.48f, 0.50f)));
    // 西北高台
    greybox.landmarks.push_back(
        MakeLandmark("西北高台", Vec3(-7.0f, 2.4f, -5.0f), Vec3(0.8f, 2.4f, 0.8f),
                     Vec3(0.58f, 0.57f, 0.55f)));
    // 东北低台阶
    greybox.landmarks.push_back(
        MakeLandmark("东北台阶", Vec3(-2.8f, 0.25f, -3.5f), Vec3(1.5f, 0.25f, 1.2f),
                     Vec3(0.45f, 0.46f, 0.48f)));
    // 一点点暖色点缀，方便观察方向光
    greybox.landmarks.push_back(
        MakeLandmark("暖色石块", Vec3(3.2f, 0.35f, 3.4f), Vec3(0.7f, 0.35f, 0.7f),
                     Vec3(0.78f, 0.55f, 0.30f)));

    scenes.push_back(greybox);
    return scenes;
}

} // namespace

const std::vector<SceneDefinition>& BuiltinScenes() {
    static const std::vector<SceneDefinition> scenes = BuildAllScenes();
    return scenes;
}

const SceneDefinition* FindScene(const std::string& id) {
    for (const auto& scene : BuiltinScenes()) {
        if (scene.id == id) return &scene;
    }
    return nullptr;
}

std::vector<Aabb> BuildColliders(const SceneDefinition& scene) {
    std::vector<Aabb> boxes;
    for (const auto& lm : scene.landmarks) {
        if (lm.solid) boxes.push_back(lm.bounds);
    }
    return boxes;
}

std::vector<Aabb> BuildOccluders(const SceneDefinition& scene) {
    std::vector<Aabb> boxes;
    for (const auto& lm : scene.landmarks) {
        if (lm.occluder) boxes.push_back(lm.bounds);
    }
    return boxes;
}

} // namespace lantern
