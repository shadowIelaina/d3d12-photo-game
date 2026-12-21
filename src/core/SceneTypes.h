#pragma once
// =============================================================================
// SceneTypes.h —— 场景静态数据（渲染无关）
// 场景作者只需要填 SceneDefinition，逻辑与渲染两侧都会读取同一份数据。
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
};

// 定点机位：地面上一个光圈，玩家站进去才能进入拍照模式
struct ShootingSpot {
    Vec3 center{0.0f, 0.0f, 0.0f};  // 光圈中心（地面）
    float radius = 2.0f;            // 进入半径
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
};

// 已注册场景表（当前只有灰盒切片，后续场景作者追加）
const std::vector<SceneDefinition>& BuiltinScenes();
const SceneDefinition* FindScene(const std::string& id);

// 把场景里所有 solid 地标转成碰撞盒（不含地台下方）
std::vector<Aabb> BuildColliders(const SceneDefinition& scene);
// 把场景里所有 occluder 地标转成遮挡盒
std::vector<Aabb> BuildOccluders(const SceneDefinition& scene);

} // namespace lantern
