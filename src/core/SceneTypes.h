#pragma once
// =============================================================================
// SceneTypes.h —— 场景静态数据（渲染无关）
// 场景作者只需要填 SceneDefinition，逻辑与渲染两侧都会读取同一份数据。
// v0.3.0：追加 props / environmentMap / exposure 等纯数据字段（见
// render-spec/02-render-spec.md 第 12.1 节与 03-asset-pipeline.md 第 3 节），
// 不引入任何 D3D12 类型，Linux 逻辑测试照样能编译。
// =============================================================================
#include <string>
#include <vector>

#include "LanternMath.h"

namespace lantern {

// 灰盒地标：一个带颜色的方块，同时作为碰撞体和遮挡体
struct Landmark {
    std::string name;
    Aabb bounds;
    Vec3 color{0.62f, 0.62f, 0.62f};
    bool solid = true;      // 是否参与角色碰撞
    bool occluder = true;   // 是否参与拍照遮挡射线
    // v0.3.0：可见性 + PBR 材质名（材质由渲染层按名字查表，缺省走默认材质）
    // props 接管观感后把 visible 置 false，碰撞与遮挡仍然生效。
    bool visible = true;
    std::string material;
};

// 定点机位：地面上一个光圈，玩家站进去才能进入拍照模式
struct ShootingSpot {
    Vec3 center{0.0f, 0.0f, 0.0f};  // 光圈中心（地面）
    float radius = 2.0f;            // 进入半径
};

// 道具实例（纯数据）：渲染层按 model 去 assets/models/<model>/ 找 .lmesh/.lmat。
// 烘焙工具把节点世界矩阵烘进顶点，因此这里只需要实例级的平移/朝向/缩放。
struct PropPlacement {
    std::string model;              // 例如 "wooden_lantern_01"
    std::string part;               // 空 = 整个模型；否则只取该 part（按节点名匹配）
    Vec3 position{0.0f, 0.0f, 0.0f};
    float yawDeg = 0.0f;
    float scale = 1.0f;
    float emissive = 0.0f;          // >0 时覆盖材质自发光强度（火塘/灯笼）
};

// 海洋 / 岛屿环境（v0.4.0 新增，纯数据）
// 不是所有场景都需要海：ocean=false 时渲染层完全跳过海面与泡泡，行为与旧场景一致。
struct SceneEnvironment {
    bool ocean = false;
    float seaLevel = -0.8f;          // 海平面高度（岛面在 y=0）
    // 海面颜色：deep = 水体本色，shallow = 浅滩/浪尖的亮色（同时作为海面网格顶点色）
    Vec3 waterDeepColor{0.014f, 0.105f, 0.145f};
    Vec3 waterShallowColor{0.090f, 0.470f, 0.490f};
    float waveHeight = 0.40f;        // 主浪振幅（米）
    float waveScale = 0.55f;         // 波数（rad/米），越大浪越密
    float waveSpeed = 1.0f;          // 波速倍率
    float foamStrength = 0.85f;      // 岸边泡沫强度 0..1
    float islandRadius = 0.0f;       // >0 时渲染一座圆岛地板；0 = 不画岛
    float islandHeight = 1.6f;       // 岛体厚度（海面以下）
    std::string islandMaterial;      // 岛面材质名（materials.lmat），缺省走默认材质
    int bubbleCount = 18;            // 空中漂浮泡泡数量（0 = 不画）
    Vec3 bubbleTint{0.86f, 0.96f, 1.0f};
    float bubbleHeight = 7.0f;       // 泡泡上升循环的高度范围
};

// 一个完整场景的定义。四个场景作者各自新增一个 SceneDefinition 即可。
struct SceneDefinition {
    std::string id;             // 唯一 id，用于命令行/存档
    std::string displayName;    // HUD 显示名
    std::string author;         // 场景作者
    std::vector<Landmark> landmarks;

    Vec3 playerStart{0.0f, 0.0f, -9.0f};
    float playerYawDeg = 0.0f;  // 初始朝向（0 = +Z）
    ShootingSpot spot;

    Vec3 lightDirection{-0.45f, -0.8f, -0.35f};  // 方向光传播方向
    Vec3 lightColor{1.0f, 0.93f, 0.82f};
    Vec3 skyColor{0.055f, 0.065f, 0.085f};
    float ambient = 0.22f;

    // ---------------- v0.3.0 渲染相关（全部是可选的纯数据） ----------------
    std::vector<PropPlacement> props;   // 场景道具实例（离线烘焙产物）
    std::string environmentMap;         // "env/moonless_golf_1k.hdr"；空 = 程序化夜空
    float exposure = 0.0f;              // 曝光 EV（渲染层换算成 2^EV）
    float iblDiffuse = 1.0f;            // 漫反射环境光强度
    float iblSpecular = 1.0f;           // 高光环境反射强度
    float shadowStrength = 0.85f;       // 阴影强度 0..1
    float fogDensity = 0.022f;          // 距离雾密度
    float groundUvScale = 1.0f;         // 地台/方块 UV 平铺密度（次/米）
    Vec3 groundColor{0.34f, 0.35f, 0.37f};

    // ---------------- v0.4.0 海洋世界（香波地群岛） ----------------
    SceneEnvironment environment;       // ocean=false 时完全不影响旧场景
    // >0 时把角色限制在以原点为圆心、该半径的水平圆内（海岛场景防止走进海里）；
    // 0 = 不限制（灰盒场景保持原行为）。
    float walkableRadius = 0.0f;
};

// 已注册场景表（灰盒切片 + 香波地群岛，后续场景作者继续追加）
const std::vector<SceneDefinition>& BuiltinScenes();
const SceneDefinition* FindScene(const std::string& id);

// 把场景里所有 solid 地标转成碰撞盒（不含地台下方）
std::vector<Aabb> BuildColliders(const SceneDefinition& scene);
// 把场景里所有 occluder 地标转成遮挡盒
std::vector<Aabb> BuildOccluders(const SceneDefinition& scene);

} // namespace lantern
