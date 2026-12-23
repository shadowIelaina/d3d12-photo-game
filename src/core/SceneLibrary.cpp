// =============================================================================
// SceneLibrary.cpp —— 内置场景注册表
// 第一版只有一张灰盒场景「灯下空地」，四个场景作者按同一结构追加即可。
// v0.3.0：地标仍然是碰撞/遮挡的唯一真源，可见方块改由 PBR 材质 + 烘焙道具
// 呈现（render-spec/02-render-spec.md 第 13 节）。道具缺失时渲染层自动回退
// 到原来的灰盒方块，保证任何情况下场景都"跑得起来"。
// =============================================================================
#include "SceneTypes.h"

namespace lantern {
namespace {

Landmark MakeLandmark(const char* name, const Vec3& center, const Vec3& halfExtents,
                      const Vec3& color, bool solid = true, bool occluder = true,
                      const char* material = "", bool visible = true) {
    Landmark lm;
    lm.name = name;
    lm.bounds = Aabb::FromCenterExtents(center, halfExtents);
    lm.color = color;
    lm.solid = solid;
    lm.occluder = occluder;
    lm.material = material;
    lm.visible = visible;
    return lm;
}

PropPlacement MakeProp(const char* model, const Vec3& position, float yawDeg, float scale,
                       float emissive = 0.0f, const char* part = "") {
    PropPlacement prop;
    prop.model = model;
    prop.part = part;
    prop.position = position;
    prop.yawDeg = yawDeg;
    prop.scale = scale;
    prop.emissive = emissive;
    return prop;
}

std::vector<SceneDefinition> BuildAllScenes() {
    std::vector<SceneDefinition> scenes;

    // ---------------------------------------------------------------------
    // 灰盒场景：一块 30x30 的地台，几根方柱做尺度参照和遮挡物，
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

    // v0.3.0 光照：低角度月光 + 冷色天光，让提灯成为画面里唯一的暖色高光
    // （render-spec/02 第 13 节：lightDirection 更"低角度"，exposure ≈ -0.3 EV）
    greybox.lightDirection = Vec3(-0.35f, -0.55f, -0.75f);
    greybox.lightColor = Vec3(0.78f, 0.86f, 1.0f);
    greybox.skyColor = Vec3(0.020f, 0.026f, 0.040f);
    greybox.ambient = 0.35f;
    greybox.environmentMap = "env/moonless_golf_1k.hdr";
    greybox.exposure = -0.3f;
    greybox.iblDiffuse = 1.0f;
    greybox.iblSpecular = 1.0f;
    greybox.shadowStrength = 0.85f;
    greybox.fogDensity = 0.020f;
    greybox.groundUvScale = 1.0f;
    greybox.groundColor = Vec3(0.34f, 0.35f, 0.37f);

    // 地台（不作为角色碰撞体，角色脚底直接贴 y=0 平面）
    greybox.landmarks.push_back(
        MakeLandmark("地台", Vec3(0.0f, -0.1f, 0.0f), Vec3(15.0f, 0.1f, 15.0f),
                     Vec3(0.34f, 0.35f, 0.37f), false, false, "PavingStones070"));
    // 左侧方柱（可见方块交给 tree_stump，碰撞盒保留）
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
    // 东北低台阶（保留可见方块：rock_moss 63k 三角形，按 budget 不接）
    greybox.landmarks.push_back(
        MakeLandmark("东北台阶", Vec3(-2.8f, 0.25f, -3.5f), Vec3(1.5f, 0.25f, 1.2f),
                     Vec3(0.45f, 0.46f, 0.48f), true, true, "Rock030"));
    // 一点点暖色点缀，方便观察方向光
    greybox.landmarks.push_back(
        MakeLandmark("暖色石块", Vec3(3.2f, 0.35f, 3.4f), Vec3(0.7f, 0.35f, 0.7f),
                     Vec3(0.78f, 0.55f, 0.30f)));

    // ---------------- v0.3.0 道具实例（离线烘焙产物） ----------------
    // render-spec/02 第 13 节的对照表；模型名 = assets/models/<model>/<model>.lmesh
    for (Landmark& landmark : greybox.landmarks) {
        // 交给道具接管观感的方块：碰撞/遮挡保留，可见方块关闭
        if (landmark.name == "左方柱" || landmark.name == "右方柱" ||
            landmark.name == "背景墙" || landmark.name == "南侧遮挡柱" ||
            landmark.name == "西北高台" || landmark.name == "暖色石块") {
            landmark.visible = false;
        }
    }
    // 背景铁门（当取景框，夜景很出片）
    greybox.props.push_back(MakeProp("large_iron_gate", Vec3(0.0f, 0.0f, 8.0f), 0.0f, 2.0f));
    // 西北高台旁的路灯（远景光源锚点）
    greybox.props.push_back(MakeProp("street_lamp_01", Vec3(-7.0f, 2.5f, -5.0f), 15.0f, 1.0f));
    // 左右方柱：枯树桩当柱身皮肤
    greybox.props.push_back(MakeProp("tree_stump_01", Vec3(5.5f, 0.0f, 1.5f), 40.0f, 1.0f));
    greybox.props.push_back(MakeProp("tree_stump_01", Vec3(-5.0f, 0.0f, 2.5f), 200.0f, 1.2f));
    // 南侧遮挡柱：枯树剪影，贴近会挡镜头，正好复用遮挡判定
    greybox.props.push_back(MakeProp("dead_quiver_trunk", Vec3(2.3f, 0.0f, -2.4f), 120.0f, 1.0f));
    // 暖色石块：石火塘 + 木灯笼（第二个暖光源，自发光 0.6）
    greybox.props.push_back(MakeProp("stone_fire_pit", Vec3(3.2f, 0.0f, 3.4f), 10.0f, 1.0f));
    greybox.props.push_back(
        MakeProp("wooden_lantern_01", Vec3(3.2f, 0.55f, 3.4f), 30.0f, 1.4f, 0.6f));

    scenes.push_back(greybox);

    // ---------------------------------------------------------------------
    // 香波地群岛（v0.4.0）：海上世界 —— 四周全是海，中间一座圆岛。
    // 这一版刻意不放任何建筑/道具，只保留一块岛屿地板，把重点放在
    // 天空、海水、红树林色地面和漂浮泡泡的氛围上。
    // ---------------------------------------------------------------------
    SceneDefinition sabaody;
    sabaody.id = "sabaody_01";
    sabaody.displayName = "香波地 · 泡泡群岛";
    sabaody.author = "全栈工程师";
    sabaody.playerStart = Vec3(0.0f, 0.0f, -13.0f);
    sabaody.playerYawDeg = 0.0f;
    sabaody.spot.center = Vec3(0.0f, 0.0f, 0.0f);
    sabaody.spot.radius = 2.6f;

    // 热带正午偏下午的阳光：高度角约 46°，海面能同时反到天空和太阳。
    sabaody.lightDirection = Vec3(-0.38f, -0.72f, -0.58f);
    sabaody.lightColor = Vec3(1.0f, 0.955f, 0.88f);
    sabaody.skyColor = Vec3(0.62f, 0.82f, 0.95f);  // 远景雾色 = 通透的海天蓝
    sabaody.ambient = 0.55f;
    sabaody.environmentMap = "env/sabaody_day_1k.hdr";
    sabaody.exposure = 0.0f;
    sabaody.iblDiffuse = 1.0f;
    sabaody.iblSpecular = 1.0f;
    sabaody.shadowStrength = 0.68f;
    sabaody.fogDensity = 0.22f;  // 热带海雾：只压远景，近处保持通透
    sabaody.groundUvScale = 0.09f;
    sabaody.groundColor = Vec3(0.78f, 0.68f, 0.52f);

    sabaody.environment.ocean = true;
    sabaody.environment.seaLevel = -0.75f;
    sabaody.environment.waterDeepColor = Vec3(0.014f, 0.105f, 0.145f);
    sabaody.environment.waterShallowColor = Vec3(0.090f, 0.470f, 0.490f);
    sabaody.environment.waveHeight = 0.38f;
    sabaody.environment.waveScale = 0.55f;
    sabaody.environment.waveSpeed = 1.0f;
    sabaody.environment.foamStrength = 0.85f;
    sabaody.environment.islandRadius = 30.0f;
    sabaody.environment.islandHeight = 3.0f;
    sabaody.environment.islandMaterial = "SabaodyGround";
    sabaody.environment.bubbleCount = 22;
    sabaody.environment.bubbleTint = Vec3(0.86f, 0.96f, 1.0f);
    sabaody.environment.bubbleHeight = 9.0f;
    // 岛半径 30 m，角色最远走到 28 m，永远留出 2 m 的观景边缘。
    sabaody.walkableRadius = 28.0f;

    // 岛面本身由渲染层按 environment 生成圆岛网格；这里保留一条不可见的
    // 地标描述，方便后续碰撞/遮挡扩展，同时向测试表明"没有第二块可见地板"。
    sabaody.landmarks.push_back(
        MakeLandmark("岛面", Vec3(0.0f, -1.5f, 0.0f), Vec3(30.0f, 1.5f, 30.0f),
                     Vec3(0.78f, 0.68f, 0.52f), false, false, "SabaodyGround", false));
    // 明确不放任何道具：这一版只有一块地板。
    scenes.push_back(sabaody);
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
